#include "embed.hpp"

#include <algorithm>
#include <cctype>

namespace egopay {

bool loadEmbeddedWeb(const std::string &urlPath, std::string &content) {
  const auto &m = embeddedWeb();
  auto it = m.find(urlPath);
  if (it == m.end()) return false;
  content = it->second;
  return true;
}

static std::string extOf(const std::string &path) {
  size_t dot = path.find_last_of('.');
  size_t slash = path.find_last_of("/\\");
  if (dot == std::string::npos ||
      (slash != std::string::npos && dot < slash))
    return "";
  std::string ext = path.substr(dot);
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

std::string mimeTypeFor(const std::string &path) {
  std::string e = extOf(path);
  if (e == ".html" || e == ".htm") return "text/html; charset=utf-8";
  if (e == ".js") return "application/javascript; charset=utf-8";
  if (e == ".css") return "text/css; charset=utf-8";
  if (e == ".json") return "application/json; charset=utf-8";
  if (e == ".png") return "image/png";
  if (e == ".jpg" || e == ".jpeg") return "image/jpeg";
  if (e == ".gif") return "image/gif";
  if (e == ".svg") return "image/svg+xml";
  if (e == ".ico") return "image/x-icon";
  if (e == ".webp") return "image/webp";
  if (e == ".bmp") return "image/bmp";
  if (e == ".woff") return "font/woff";
  if (e == ".woff2") return "font/woff2";
  if (e == ".ttf") return "font/ttf";
  if (e == ".eot") return "application/vnd.ms-fontobject";
  if (e == ".mp4") return "video/mp4";
  if (e == ".map") return "application/json; charset=utf-8";
  return "application/octet-stream";
}

} // namespace egopay
