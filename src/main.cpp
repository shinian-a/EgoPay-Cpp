#include "server.hpp"
#include "store.h"
#include "util.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using namespace egopay;

static std::string exeDir() {
#if defined(_WIN32)
  wchar_t buf[MAX_PATH] = {0};
  DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (n == 0) return ".";
  std::wstring wpath(buf, n);
  size_t slash = wpath.find_last_of(L"\\/");
  std::wstring wdir = (slash == std::wstring::npos) ? L"." : wpath.substr(0, slash);

  int len = WideCharToMultiByte(CP_UTF8, 0, wdir.c_str(),
                                static_cast<int>(wdir.size()), nullptr, 0,
                                nullptr, nullptr);
  std::string dir(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, wdir.c_str(), static_cast<int>(wdir.size()),
                      dir.data(), len, nullptr, nullptr);
  return dir;
#else
  char buf[4096] = {0};
#if defined(__APPLE__)
  uint32_t size = sizeof(buf);
  if (_NSGetExecutablePath(buf, &size) != 0) return ".";
#else
  ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n <= 0) return ".";
  buf[n] = '\0';
#endif
  std::string p(buf);
  size_t slash = p.find_last_of("/\\");
  return (slash == std::string::npos) ? "." : p.substr(0, slash);
#endif
}

static std::string firstNonEmpty(std::initializer_list<std::string> values) {
  for (const std::string &v : values)
    if (!v.empty()) return v;
  return "";
}

int main(int argc, char **argv) {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
#endif

  std::string portFlag, serverPortFlag, addrFlag, dbPath = "egopay-data.json";

  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    while (!a.empty() && (a[0] == '-' || a[0] == '/')) a.erase(a.begin());
    if (a.empty()) continue;

    std::string key, value;
    size_t eq = a.find('=');
    if (eq != std::string::npos) {
      key = a.substr(0, eq);
      value = a.substr(eq + 1);
    } else {
      key = a;
      if (i + 1 < argc && argv[i + 1][0] != '-') value = argv[++i];
    }

    if (key == "port") portFlag = value;
    else if (key == "server.port") serverPortFlag = value;
    else if (key == "addr") addrFlag = value;
    else if (key == "db") dbPath = value;
  }

  std::string port =
      firstNonEmpty({portFlag, serverPortFlag,
                     std::getenv("PORT") ? std::getenv("PORT") : "", "8081"});
  std::string listenAddr = addrFlag.empty() ? (":" + port) : addrFlag;

  std::string host = "0.0.0.0";
  int listenPort = 8081;
  try {
    if (!listenAddr.empty() && listenAddr[0] == ':') {
      listenPort = std::stoi(listenAddr.substr(1));
    } else {
      size_t colon = listenAddr.rfind(':');
      if (colon == std::string::npos) {
        listenPort = std::stoi(listenAddr);
      } else {
        std::string h = listenAddr.substr(0, colon);
        if (!h.empty()) host = h;
        listenPort = std::stoi(listenAddr.substr(colon + 1));
      }
    }
  } catch (...) {
    std::cerr << "监听地址解析失败: " << listenAddr << "\n";
    return 1;
  }

  Store db(dbPath);
  Service svc(db);

  // 首次启动写入默认配置；已有库缺 pid 时补齐。
  size_t settingCount = 0;
  std::string pid;
  db.read([&](const Data &d) {
    settingCount = d.settings.size();
    auto it = d.settings.find("pid");
    if (it != d.settings.end()) pid = it->second;
  });

  if (settingCount == 0) {
    std::string baseUrl = "http://" + localIP(); // 与 Java 一致：默认不带端口
    std::string now = std::to_string(nowMillis());
    db.write([&](Data &d) {
      d.settings["user"] = "admin";
      d.settings["pass"] = "admin";
      d.settings["pid"] = "1000";
      d.settings["notifyUrl"] = baseUrl + "/returnNotify";
      d.settings["returnUrl"] = baseUrl + "/returnNotify";
      d.settings["key"] = md5Hex(now);
      d.settings["lastheart"] = "0";
      d.settings["lastpay"] = "0";
      d.settings["jkstate"] = "-1";
      d.settings["close"] = "5";
      d.settings["payQf"] = "1";
      d.settings["wxpay"] = "";
      d.settings["zfbpay"] = "";
    });
    std::cout << "首次启动：已初始化默认配置（admin/admin，商户 PID 1000）\n";
  } else if (pid.empty()) {
    db.write([&](Data &d) {
      if (d.settings.find("pid") == d.settings.end())
        d.settings["pid"] = "1000";
    });
    std::cout << "补齐缺失配置项：pid=1000\n";
  }

  // 定时任务：启动立即执行一次，之后每 30 秒。
  std::thread([&db] {
    while (true) {
      try {
        runCron(db);
      } catch (...) {
      }
      std::this_thread::sleep_for(std::chrono::seconds(30));
    }
  }).detach();

  // 静态资源：优先运行目录 web/，其次 exe 同级 web/，最后嵌入资源。
  std::string webRoot;
  if (fs::is_directory("web")) {
    webRoot = "web";
  } else {
    fs::path exeWeb = fs::path(exeDir()) / "web";
    if (fs::is_directory(exeWeb)) webRoot = exeWeb.string();
  }

  std::string ip = localIP();
  std::string suffix = (listenPort == 80) ? "" : (":" + std::to_string(listenPort));
  std::cout << "EgoPay(C++) 启动完成，监听 " << listenAddr << "\n";
  std::cout << "收银台测试页: http://" << ip << suffix << "/payTest.html\n";
  std::cout << "管理后台:     http://" << ip << suffix
            << "/admin.html （默认 admin/admin）\n";

  HttpServer server(svc, webRoot);
  if (!server.listen(host, listenPort)) {
    std::cerr << "服务启动失败：端口 " << listenPort
              << " 可能被占用，或网络初始化异常。\n";
    return 1;
  }
  return 0;
}
