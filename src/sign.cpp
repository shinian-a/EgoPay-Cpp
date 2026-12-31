#include "sign.h"

#include "util.h"

namespace egopay {

std::string signContent(const Params &params) {
  std::string sb;
  bool first = true;
  for (const auto &[k, v] : params) {
    if (k == "sign" || k == "sign_type" || v.empty()) continue;
    if (!first) sb.push_back('&');
    first = false;
    sb += k;
    sb.push_back('=');
    sb += v;
  }
  return sb;
}

std::string epaySign(const Params &params, const std::string &key) {
  return md5Hex(signContent(params) + key);
}

bool epayVerify(const Params &params, const std::string &sign,
                const std::string &key) {
  if (sign.empty() || key.empty()) return false;
  return iequals(epaySign(params, key), sign);
}

std::string buildSignedQuery(const Params &params, const std::string &key) {
  std::string sign = epaySign(params, key);
  std::string sb;
  bool first = true;
  for (const auto &[k, v] : params) {
    if (v.empty()) continue;
    if (!first) sb.push_back('&');
    first = false;
    sb += urlEncode(k);
    sb.push_back('=');
    sb += urlEncode(v);
  }
  sb += "&sign=";
  sb += sign;
  return sb;
}

} // namespace egopay
