#include "notify.h"

#include "util.h"

#include <httplib.h>

#include <cctype>

namespace egopay {

static const char *kUA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0 Safari/537.36";

bool isSuccessBody(const std::string &body) {
  size_t b = 0, e = body.size();
  while (b < e && std::isspace(static_cast<unsigned char>(body[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(body[e - 1]))) --e;
  return iequals(body.substr(b, e - b), "success");
}

static std::string appendRawQuery(const std::string &url,
                                 const std::string &query) {
  if (query.empty()) return url;
  if (url.find('?') != std::string::npos) return url + "&" + query;
  return url + "?" + query;
}

// 把完整 URL 拆成 scheme://host[:port] 与 path?query。
static bool splitUrl(const std::string &full, std::string &origin,
                     std::string &path) {
  size_t schemePos = full.find("://");
  if (schemePos == std::string::npos) return false;
  size_t hostStart = schemePos + 3;
  size_t slash = full.find('/', hostStart);
  if (slash == std::string::npos) {
    origin = full;
    path = "/";
  } else {
    origin = full.substr(0, slash);
    path = full.substr(slash);
  }
  return true;
}

static const httplib::Headers kHeaders = {
    {"Accept", "*/*"},
    {"Connection", "Keep-Alive"},
    {"User-Agent", kUA},
};

static NotifyResult doGet(const std::string &fullUrl) {
  NotifyResult nr;
  std::string origin, path;
  if (!splitUrl(fullUrl, origin, path)) return nr;

  httplib::Client cli(origin);
  cli.set_connection_timeout(25);
  cli.set_read_timeout(25);
  cli.set_follow_location(true);
  cli.set_payload_max_length(4 << 20);

  auto res = cli.Get(path, kHeaders);
  if (!res) return nr;
  if (res->status < 200 || res->status >= 300) return nr;
  nr.responded = true;
  nr.body = res->body;
  return nr;
}

static NotifyResult doPost(const std::string &url, const std::string &query) {
  NotifyResult nr;
  std::string origin, path;
  if (!splitUrl(url, origin, path)) return nr;

  httplib::Client cli(origin);
  cli.set_connection_timeout(25);
  cli.set_read_timeout(25);
  cli.set_follow_location(true);
  cli.set_payload_max_length(4 << 20);

  httplib::Headers headers = kHeaders;
  headers.emplace("Content-Type",
                  "application/x-www-form-urlencoded; charset=UTF-8");
  auto res = cli.Post(path, headers, query,
                      "application/x-www-form-urlencoded; charset=UTF-8");
  if (!res) return nr;
  if (res->status < 200 || res->status >= 300) return nr;
  nr.responded = true;
  nr.body = res->body;
  return nr;
}

NotifyResult sendNotify(const std::string &rawUrl,
                        const std::string &query) {
  NotifyResult get = doGet(appendRawQuery(rawUrl, query));
  if (get.responded && isSuccessBody(get.body)) return get;
  return doPost(rawUrl, query);
}

} // namespace egopay
