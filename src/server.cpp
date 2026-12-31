#include "server.hpp"

#include "embed.hpp"
#include "qr.hpp"
#include "util.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace egopay {

namespace fs = std::filesystem;

// ---------------- 参数解析 ----------------

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// application/x-www-form-urlencoded 解码：'+' -> 空格，%XX -> 字节。
static std::string formDecode(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if (c == '+') {
      out.push_back(' ');
    } else if (c == '%' && i + 2 < s.size()) {
      int hi = hexVal(s[i + 1]);
      int lo = hexVal(s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>(hi * 16 + lo));
        i += 2;
      } else {
        out.push_back(c);
      }
    } else {
      out.push_back(c);
    }
  }
  return out;
}

static void parseUrlEncoded(const std::string &body, Params &out) {
  size_t start = 0;
  while (start <= body.size()) {
    size_t amp = body.find('&', start);
    std::string pair =
        body.substr(start, amp == std::string::npos ? std::string::npos
                                                    : amp - start);
    if (!pair.empty()) {
      size_t eq = pair.find('=');
      std::string key, value;
      if (eq == std::string::npos) {
        key = formDecode(pair);
      } else {
        key = formDecode(pair.substr(0, eq));
        value = formDecode(pair.substr(eq + 1));
      }
      if (!key.empty() && out.find(key) == out.end()) out[key] = value;
    }
    if (amp == std::string::npos) break;
    start = amp + 1;
  }
}

// 对应 Go r.Form：URL query 与 form body 合并，同名取第一个；query 优先。
static Params collectParams(const httplib::Request &req) {
  Params p;
  for (const auto &[k, v] : req.params) {
    if (p.find(k) == p.end()) p[k] = v;
  }

  std::string ct = req.get_header_value("Content-Type");
  std::transform(ct.begin(), ct.end(), ct.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ct.find("application/x-www-form-urlencoded") != std::string::npos) {
    parseUrlEncoded(req.body, p);
  }
  return p;
}

static std::string param(const Params &p, const std::string &key,
                         const std::string &def = "") {
  auto it = p.find(key);
  return it == p.end() ? def : it->second;
}

static bool hasParam(const Params &p, const std::string &key) {
  return p.find(key) != p.end();
}

static std::string trimSpace(const std::string &s) {
  size_t b = 0, e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}

static bool parseIntStrict(const std::string &s, int64_t &out) {
  if (s.empty()) return false;
  const char *first = s.c_str();
  const char *last = first + s.size();
  auto [ptr, ec] = std::from_chars(first, last, out, 10);
  return ec == std::errc() && ptr == last;
}

static int intOrDefault(const Params &p, const std::string &key, int def) {
  std::string v = param(p, key);
  if (v.empty()) return def;
  int64_t n = 0;
  return parseIntStrict(v, n) ? static_cast<int>(n) : def;
}

static int64_t int64OrDefault(const Params &p, const std::string &key,
                              int64_t def) {
  std::string v = param(p, key);
  if (v.empty()) return def;
  int64_t n = 0;
  return parseIntStrict(v, n) ? n : def;
}

// 对应 optionalIntFilter：空白或解析失败均为 null。
static std::optional<int> optionalIntFilter(const Params &p,
                                            const std::string &key) {
  auto it = p.find(key);
  if (it == p.end() || trimSpace(it->second).empty()) return std::nullopt;
  int64_t n = 0;
  if (!parseIntStrict(trimSpace(it->second), n)) return std::nullopt;
  return static_cast<int>(n);
}

// ---------------- 响应输出 ----------------

static void writeJson(httplib::Response &res, const Json &j,
                       int status = 200) {
  res.status = status;
  res.set_content(j.dump(-1, ' ', false),
                  "application/json; charset=utf-8");
}

static void writePlain(httplib::Response &res, const std::string &s) {
  res.set_content(s, "text/plain; charset=utf-8");
}

// 标准 Base64 解码；兼容 data:<mime>;base64, 前缀。
static std::vector<unsigned char> base64Decode(std::string s) {
  auto comma = s.find(",");
  if (s.rfind("data:", 0) == 0 && comma != std::string::npos &&
      s.find(";base64") != std::string::npos && comma > s.find(";base64")) {
    s = s.substr(comma + 1);
  }

  static const std::array<int, 256> table = [] {
    std::array<int, 256> t{};
    t.fill(-1);
    const char *alpha =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i)
      t[static_cast<unsigned char>(alpha[i])] = i;
    return t;
  }();

  std::vector<unsigned char> out;
  int val = 0, bits = 0;
  for (char c : s) {
    if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
    int d = table[static_cast<unsigned char>(c)];
    if (d < 0) return {};
    val = (val << 6) | d;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<unsigned char>((val >> bits) & 0xFF));
    }
  }
  return out;
}

static std::string requestBaseUrl(const httplib::Request &req) {
  std::string scheme = "http";
  std::string xf = req.get_header_value("X-Forwarded-Proto");
  if (!xf.empty()) scheme = xf;
  std::string host = req.get_header_value("Host");
  return scheme + "://" + host;
}

// ---------------- HttpServer ----------------

HttpServer::HttpServer(Service &svc, std::string webRoot)
    : svc_(svc), webRoot_(std::move(webRoot)) {
  http_.set_payload_max_length(100LL << 20); // 二维码上传上限 100MB
}

bool HttpServer::listen(const std::string &host, int port) {
  registerRoutes();
  return http_.listen(host, port);
}

void HttpServer::stop() { http_.stop(); }

std::string HttpServer::createSession() {
  std::string token = randomHex(16);
  std::lock_guard<std::mutex> lk(sessionMu_);
  sessions_.insert(token);
  return token;
}

bool HttpServer::authed(const httplib::Request &req) {
  std::string cookie = req.get_header_value("Cookie");
  const std::string key = "ego_session=";
  size_t pos = cookie.find(key);
  if (pos == std::string::npos) return false;
  pos += key.size();
  size_t end = cookie.find(';', pos);
  std::string token =
      cookie.substr(pos, end == std::string::npos ? std::string::npos
                                                   : end - pos);
  if (token.empty()) return false;
  std::lock_guard<std::mutex> lk(sessionMu_);
  return sessions_.count(token) > 0;
}

void HttpServer::registerRoutes() {
  using Req = httplib::Request;
  using Res = httplib::Response;

  // Go 的 mux 不区分 HTTP 方法；GET/POST 都注册到同一处理函数。
  auto any = [this](const char *path, auto handler) {
    http_.Get(path, handler);
    http_.Post(path, handler);
  };

  http_.set_exception_handler([](const Req &, Res &res, std::exception_ptr ep) {
    try {
      if (ep) std::rethrow_exception(ep);
    } catch (...) {
    }
    writeJson(res, jError("系统繁忙，请稍后再试"));
  });

  // ---------- 二维码 ----------
  any("/enQrcode", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    std::string url = param(p, "url");
    if (url.empty()) {
      res.status = 200;
      return;
    }
    auto png = encodeQrPng(url);
    if (png.empty()) {
      res.status = 200;
      return;
    }
    res.set_content(reinterpret_cast<const char *>(png.data()), png.size(),
                    "image/png");
  });

  any("/deQrcode", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    if (!hasParam(p, "base64") || param(p, "base64").empty()) {
      writeJson(res, jError("失败"));
      return;
    }
    std::vector<unsigned char> raw = base64Decode(param(p, "base64"));
    if (raw.empty()) {
      writeJson(res, jError("二维码识别失败"));
      return;
    }
    std::string text = decodeQrImage(raw.data(), raw.size());
    if (text.empty()) {
      writeJson(res, jError("二维码识别失败"));
      return;
    }
    writeJson(res, jSuccess(Json(text)));
  });

  any("/deQrcode2", [this](const Req &req, Res &res) {
    if (!req.form.has_file("file")) {
      writeJson(res, jError("失败"));
      return;
    }
    httplib::FormData file = req.form.get_file("file");
    if (file.content.empty()) {
      writeJson(res, jError("失败"));
      return;
    }
    const auto &bytes =
        reinterpret_cast<const unsigned char *>(file.content.data());
    std::string text = decodeQrImage(bytes, file.content.size());
    if (text.empty()) {
      writeJson(res, jError("二维码识别失败"));
      return;
    }
    writeJson(res, jSuccess(Json(text)));
  });

  // ---------- 回调校验（只回显文本，不改订单状态） ----------
  auto notifyHandler = [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    writePlain(res, svc_.verifyReturnNotify(p));
  };
  any("/returnNotify", notifyHandler);
  any("/pay/notify", notifyHandler);
  any("/pay/return", notifyHandler);

  // ---------- 原生下单 / 监控 / 查询 ----------
  any("/createOrder", [this](const Req &req, Res &res) {
    Params p = collectParams(req);

    if (!hasParam(p, "payId") || param(p, "payId").empty()) {
      writeJson(res, jError("请传入商户订单号"));
      return;
    }
    std::string payId = param(p, "payId");

    if (!hasParam(p, "type")) {
      writeJson(res, jError("请传入支付方式=>1|微信 2|支付宝"));
      return;
    }
    int type = 0;
    {
      std::string raw = trimSpace(param(p, "type"));
      if (!raw.empty()) {
        int64_t n = 0;
        if (!parseIntStrict(raw, n)) {
          writeJson(res, jError("系统繁忙，请稍后再试"));
          return;
        }
        type = static_cast<int>(n);
      }
    }
    if (type != 1 && type != 2) {
      writeJson(res, jError("支付方式错误=>1|微信 2|支付宝"));
      return;
    }

    std::string priceRaw = param(p, "price");
    bool priceParseFail = priceRaw.empty();
    double priceD = 0.0;
    if (!priceParseFail) {
      char *end = nullptr;
      errno = 0;
      priceD = std::strtod(priceRaw.c_str(), &end);
      if (end != priceRaw.c_str() + priceRaw.size() || errno == ERANGE)
        priceParseFail = true;
    }
    if (priceParseFail) {
      writeJson(res, jError("请传入订单金额"));
      return;
    }
    if (std::isnan(priceD) || priceD <= 0 || priceD > 1e308) {
      writeJson(res, jError("订单金额必须大于0"));
      return;
    }

    if (!hasParam(p, "sign") || param(p, "sign").empty()) {
      writeJson(res, jError("请传入签名"));
      return;
    }
    std::string sign = param(p, "sign");

    std::string paramStr = param(p, "param");
    int isHtml = 0;
    if (hasParam(p, "isHtml") && !param(p, "isHtml").empty()) {
      int64_t n = 0;
      if (!parseIntStrict(param(p, "isHtml"), n)) {
        writeJson(res, jError("系统繁忙，请稍后再试"));
        return;
      }
      isHtml = static_cast<int>(n);
    }

    // 原版 V 免签统一使用后台回调地址，忽略请求传入值；指针始终非空。
    std::optional<std::string> notifyUrl = svc_.setting("notifyUrl");
    std::optional<std::string> returnUrl = svc_.setting("returnUrl");

    Json result = svc_.createOrder(payId, paramStr, type, priceRaw, notifyUrl,
                                  returnUrl, std::nullopt, sign, false);

    if (isHtml == 0) {
      writeJson(res, result);
      return;
    }
    if (result.value("code", -1) != 1 || !result.contains("data") ||
        !result["data"].is_object()) {
      writePlain(res, result.value("msg", std::string()));
      return;
    }
    std::string orderId = result["data"].value("orderId", std::string());
    res.set_content("<script>window.location.href = "
                    "'/payPage/pay.html?orderId=" +
                        orderId + "'</script>",
                    "text/html; charset=utf-8");
  });

  any("/closeOrder", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    if (!hasParam(p, "orderId")) {
      writeJson(res, jError("请传入云端订单号"));
      return;
    }
    if (!hasParam(p, "sign")) {
      writeJson(res, jError("请传入签名"));
      return;
    }
    writeJson(res, svc_.closeOrder(param(p, "orderId"), param(p, "sign")));
  });

  any("/appHeart", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    writeJson(res, svc_.appHeart(param(p, "t"), param(p, "sign")));
  });

  any("/appPush", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    std::optional<int> typePtr;
    if (hasParam(p, "type")) {
      std::string raw = trimSpace(param(p, "type"));
      if (raw.empty()) {
        typePtr = 0; // 对齐 Go：空串解析为 0 且视为已提供。
      } else {
        int64_t n = 0;
        if (!parseIntStrict(raw, n)) {
          writeJson(res, jError("系统繁忙，请稍后再试"));
          return;
        }
        typePtr = static_cast<int>(n);
      }
    }
    writeJson(res, svc_.appPush(typePtr, param(p, "price"), param(p, "t"),
                                param(p, "sign")));
  });

  any("/getOrder", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    if (!hasParam(p, "orderId")) {
      writeJson(res, jError("请传入订单编号"));
      return;
    }
    writeJson(res, svc_.getOrder(param(p, "orderId")));
  });

  any("/checkOrder", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    if (!hasParam(p, "orderId")) {
      writeJson(res, jError("请传入订单编号"));
      return;
    }
    writeJson(res, svc_.checkOrder(param(p, "orderId")));
  });

  any("/getState", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    if (!hasParam(p, "t")) {
      writeJson(res, jError("请传入t"));
      return;
    }
    if (!hasParam(p, "sign")) {
      writeJson(res, jError("请传入sign"));
      return;
    }
    writeJson(res, svc_.getState(param(p, "t"), param(p, "sign")));
  });

  // ---------- 易支付兼容 ----------
  auto processEpay = [this](const Req &req, Res &res, bool redirect) {
    Params p = collectParams(req);
    auto get = [&](const std::string &k) { return param(p, k); };

    auto fail = [&](const std::string &msg) {
      if (redirect) {
        res.set_content(msg, "text/html; charset=utf-8");
      } else {
        writeJson(res, Json{{"code", -1}, {"msg", msg}});
      }
    };

    std::string pid = get("pid");
    std::string typ = get("type");
    std::string outTradeNo = get("out_trade_no");
    std::string money = get("money");
    std::string paramValue = get("param");
    std::string sign = get("sign");
    std::string signType = get("sign_type");

    if (svc_.setting("pid") != pid || pid.empty()) {
      fail("商户ID不正确");
      return;
    }
    std::string key = svc_.setting("key");
    if (sign.empty() || key.empty()) {
      fail("签名验证失败");
      return;
    }
    if (!signType.empty() && !iequals(signType, "MD5")) {
      fail("签名验证失败");
      return;
    }
    if (!epayVerify(p, sign, key)) {
      fail("签名验证失败");
      return;
    }

    int payType = 0;
    if (typ == "wxpay") payType = 1;
    else if (typ == "alipay") payType = 2;
    else {
      fail("支付方式不支持");
      return;
    }

    std::string systemSign =
        md5Hex(outTradeNo + paramValue + std::to_string(payType) + money + key);

    // “未传(null)”与“传了空串”必须区分。
    auto optionalPtr = [&](const std::string &k) -> std::optional<std::string> {
      if (!hasParam(p, k)) return std::nullopt;
      return param(p, k);
    };

    Json result = svc_.createOrder(
        outTradeNo, paramValue, payType, money, optionalPtr("notify_url"),
        optionalPtr("return_url"), optionalPtr("name"), systemSign, true);

    bool ok = result.value("code", -1) == 1 && result.contains("data") &&
              result["data"].is_object();

    if (redirect) {
      if (ok) {
        std::string orderId = result["data"].value("orderId", std::string());
        res.status = 302;
        res.set_header("Location", "/payPage/pay.html?orderId=" + orderId);
        return;
      }
      res.set_content(result.value("msg", std::string()),
                      "text/html; charset=utf-8");
      return;
    }

    if (ok) {
      std::string orderId = result["data"].value("orderId", std::string());
      std::string payUrl = result["data"].value("payUrl", std::string());
      std::string url = requestBaseUrl(req) +
                        "/payPage/pay.html?orderId=" + urlEncode(orderId);
      Json data = Json::object();
      data["code"] = 1;
      data["msg"] = "success";
      data["out_trade_no"] = outTradeNo;
      data["orderId"] = orderId;
      data["qrcode"] = payUrl;
      data["url"] = url;
      writeJson(res, data);
      return;
    }
    writeJson(res, Json{{"code", -1}, {"msg", result.value("msg", "")}});
  };

  // 注意：必须按值捕获 processEpay；它是本函数内的局部 lambda，
  // 若用 [&] 会在 registerRoutes 返回后形成悬垂引用，请求到达即崩溃。
  any("/submit.php", [this, processEpay](const Req &req, Res &res) {
    processEpay(req, res, true);
  });
  any("/mapi.php", [this, processEpay](const Req &req, Res &res) {
    processEpay(req, res, false);
  });

  any("/query.php", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    std::string pid = param(p, "pid");
    std::string outTradeNo = param(p, "out_trade_no");
    std::string sign = param(p, "sign");
    std::string signType = param(p, "sign_type");
    std::string key = svc_.setting("key");

    if (svc_.setting("pid") != pid || pid.empty()) {
      writeJson(res, Json{{"code", -1}, {"msg", "商户ID不正确"}});
      return;
    }
    if (sign.empty() || key.empty() ||
        (!signType.empty() && !iequals(signType, "MD5")) ||
        !epayVerify(p, sign, key)) {
      writeJson(res, Json{{"code", -1}, {"msg", "签名验证失败"}});
      return;
    }

    Json result = svc_.getOrderByPayId(outTradeNo);
    if (result.value("code", -1) == 1 && result.contains("data")) {
      writeJson(res, Json{{"code", 1},
                          {"msg", "success"},
                          {"data", result["data"]}});
      return;
    }
    writeJson(res,
              Json{{"code", -1}, {"msg", result.value("msg", std::string())}});
  });

  // ---------- 管理端 ----------
  any("/login", [this](const Req &req, Res &res) {
    Params p = collectParams(req);
    if (!hasParam(p, "user")) {
      writeJson(res, jError("请输入账号"));
      return;
    }
    if (!hasParam(p, "pass")) {
      writeJson(res, jError("请输入密码"));
      return;
    }
    Json result = svc_.login(param(p, "user"), param(p, "pass"));
    if (result.value("code", -1) == 1) {
      std::string token = createSession();
      res.set_header("Set-Cookie",
                     "ego_session=" + token + "; Path=/; HttpOnly");
    }
    writeJson(res, result);
  });

  any("/admin/getMenu", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      res.status = 200; // 空响应体，前端据此跳登录。
      return;
    }
    std::string t = std::to_string(nowMillis());
    auto urlNode = [](const std::string &name, const std::string &url,
                      std::optional<int> qrType) {
      Json m = Json::object();
      m["name"] = name;
      if (qrType.has_value()) m["qrType"] = *qrType;
      m["type"] = "url";
      m["url"] = url;
      return m;
    };

    Json menu = Json::array();
    menu.push_back(urlNode("系统设置", "admin/setting.html?t=" + t, std::nullopt));
    menu.push_back(urlNode("监控端设置", "admin/jk.html?t=" + t, std::nullopt));

    Json wxParent = Json::object();
    wxParent["name"] = "微信二维码";
    wxParent["node"] = Json::array({
        urlNode("添加", "admin/addqrcode.html?t=" + t, 1),
        urlNode("管理", "admin/qrcodelist.html?t=" + t, 1),
    });
    wxParent["type"] = "menu";
    menu.push_back(wxParent);

    Json zfbParent = Json::object();
    zfbParent["name"] = "支付宝二维码";
    zfbParent["node"] = Json::array({
        urlNode("添加", "admin/addqrcode.html?t=" + t, 2),
        urlNode("管理", "admin/qrcodelist.html?t=" + t, 2),
    });
    zfbParent["type"] = "menu";
    menu.push_back(zfbParent);

    menu.push_back(urlNode("订单列表", "admin/orderlist.html?t=" + t, std::nullopt));
    menu.push_back(urlNode("Api说明", "../api.html?t=" + t, std::nullopt));

    writeJson(res, menu);
  });

  any("/admin/saveSetting", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    Params p = collectParams(req);
    writeJson(res,
              svc_.saveSetting(param(p, "user"), param(p, "pass"),
                               param(p, "pid"), param(p, "notifyUrl"),
                               param(p, "returnUrl"), param(p, "key"),
                               param(p, "wxpay"), param(p, "zfbpay"),
                               param(p, "close"), param(p, "payQf")));
  });

  any("/admin/getSettings", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    writeJson(res, svc_.getSettings());
  });

  any("/admin/getOrders", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jPageError("未登录"));
      return;
    }
    Params p = collectParams(req);
    int page = intOrDefault(p, "page", 1);
    int limit = intOrDefault(p, "limit", 10);
    writeJson(res, svc_.getOrders(page, limit, optionalIntFilter(p, "type"),
                                  optionalIntFilter(p, "state")));
  });

  any("/admin/setBd", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    Params p = collectParams(req);
    if (!hasParam(p, "id")) {
      writeJson(res, jError("失败"));
      return;
    }
    writeJson(res, svc_.setBd(int64OrDefault(p, "id", 0)));
  });

  any("/admin/getPayQrcodes", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jPageError("未登录"));
      return;
    }
    Params p = collectParams(req);
    int page = intOrDefault(p, "page", 1);
    int limit = intOrDefault(p, "limit", 10);
    writeJson(res, svc_.getPayQrcodes(page, limit,
                                      optionalIntFilter(p, "type")));
  });

  any("/admin/delPayQrcode", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    Params p = collectParams(req);
    writeJson(res, svc_.delPayQrcode(int64OrDefault(p, "id", 0)));
  });

  any("/admin/addPayQrcode", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    Params p = collectParams(req);
    std::string priceRaw = param(p, "price", "0");
    double price = 0.0;
    try {
      size_t used = 0;
      price = std::stod(priceRaw, &used);
    } catch (...) {
      price = 0.0;
    }
    int type = intOrDefault(p, "type", 0);
    writeJson(res, svc_.addPayQrcode(param(p, "payUrl"), price, type));
  });

  any("/admin/getMain", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    writeJson(res, svc_.getMain());
  });

  any("/admin/delOrder", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    Params p = collectParams(req);
    writeJson(res, svc_.delOrder(int64OrDefault(p, "id", 0)));
  });

  any("/admin/delGqOrder", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    writeJson(res, svc_.delGqOrder());
  });

  any("/admin/delLastOrder", [this](const Req &req, Res &res) {
    if (!authed(req)) {
      writeJson(res, jError("未登录"));
      return;
    }
    writeJson(res, svc_.delLastOrder());
  });

  // ---------- 静态资源兜底（必须最后注册） ----------
  http_.Get(R"(/(.*))", [this](const Req &req, Res &res) {
    if (!serveStatic(req, res)) {
      res.status = 404;
      res.set_content("404 page not found", "text/plain; charset=utf-8");
    }
  });
}

bool HttpServer::serveStatic(const httplib::Request &req,
                             httplib::Response &res) {
  std::string path = req.path;
  if (path.empty()) path = "/";

  // 与 Go 一致：/x/index.html 内部改写为目录路径，避免 301 行为差异。
  const std::string suffix = "/index.html";
  if (path.size() >= suffix.size() &&
      path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
    path.erase(path.size() - std::string("index.html").size());
  }
  if (path == "/") path = "/index.html";
  else if (!path.empty() && path.back() == '/') path += "index.html";

  // 1) 磁盘 web/ 优先（便于直接改页面）。
  if (!webRoot_.empty()) {
    fs::path root = fs::weakly_canonical(webRoot_);
    // Windows 下 fs::path 直接接受 '/' 作为分隔符，无需手工替换。
    fs::path rel(path.substr(1));
    fs::path full = fs::weakly_canonical(root / rel);

    bool inside = true;
    fs::path relative = fs::relative(full, root);
    std::string relStr = relative.string();
    if (relStr == ".." || relStr.rfind("..", 0) == 0) inside = false;

    if (inside && fs::exists(full) && fs::is_regular_file(full)) {
      std::ifstream f(full, std::ios::binary);
      if (f) {
        std::string content((std::istreambuf_iterator<char>(f)),
                            std::istreambuf_iterator<char>());
        res.set_content(content, mimeTypeFor(path));
        return true;
      }
    }
  }

  // 2) 嵌入资源兜底（单 exe 分发）。
  std::string embedded;
  if (loadEmbeddedWeb(path, embedded)) {
    res.set_content(embedded, mimeTypeFor(path));
    return true;
  }

  return false;
}

} // namespace egopay
