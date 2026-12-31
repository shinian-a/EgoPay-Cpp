#pragma once

#include "service.h"

#include <httplib.h>

#include <mutex>
#include <set>
#include <string>

namespace egopay {

class HttpServer {
public:
  HttpServer(Service &svc, std::string webRoot);

  // 阻塞运行；host 通常为 0.0.0.0。
  bool listen(const std::string &host, int port);
  void stop();

private:
  void registerRoutes();
  bool authed(const httplib::Request &req);
  std::string createSession();

  // 磁盘 web/ 优先，未命中回退到嵌入资源；返回 false 表示 404。
  bool serveStatic(const httplib::Request &req, httplib::Response &res);

  Service &svc_;
  std::string webRoot_;
  httplib::Server http_;

  std::mutex sessionMu_;
  std::set<std::string> sessions_;
};

} // namespace egopay
