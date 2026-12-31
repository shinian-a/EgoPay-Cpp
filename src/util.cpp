#include "util.h"

#include "compat.h"
#include "decimal.h"

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace egopay {

int64_t nowMillis() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch())
      .count();
}

std::string md5Hex(const std::string &text) {
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int len = 0;
  EVP_MD_CTX *ctx = EVP_MD_CTX_new();
  if (!ctx) return "";
  EVP_DigestInit_ex(ctx, EVP_md5(), nullptr);
  EVP_DigestUpdate(ctx, text.data(), text.size());
  EVP_DigestFinal_ex(ctx, digest, &len);
  EVP_MD_CTX_free(ctx);

  static const char *kHex = "0123456789abcdef";
  std::string out;
  out.resize(len * 2);
  for (unsigned int i = 0; i < len; ++i) {
    out[i * 2] = kHex[digest[i] >> 4];
    out[i * 2 + 1] = kHex[digest[i] & 0xF];
  }
  return out;
}

std::string randomHex(int bytes) {
  std::string buf(static_cast<size_t>(bytes), '\0');
  if (RAND_bytes(reinterpret_cast<unsigned char *>(buf.data()), bytes) != 1) {
    int64_t seed = nowMillis();
    for (int i = 0; i < bytes; ++i)
      buf[i] = static_cast<char>((seed >> (i * 8)) & 0xFF);
  }
  static const char *kHex = "0123456789abcdef";
  std::string out;
  out.resize(static_cast<size_t>(bytes) * 2);
  for (int i = 0; i < bytes; ++i) {
    unsigned char c = static_cast<unsigned char>(buf[i]);
    out[i * 2] = kHex[c >> 4];
    out[i * 2 + 1] = kHex[c & 0xF];
  }
  return out;
}

std::string urlEncode(const std::string &v) {
  std::string out;
  char hex[4];
  for (unsigned char c : v) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else if (c == ' ') {
      out.push_back('+');
    } else {
      std::snprintf(hex, sizeof(hex), "%%%02X", c);
      out += hex;
    }
  }
  return out;
}

std::string localIP() {
#if defined(_WIN32)
  WSADATA wsa;
  bool wsaReady = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
  std::string result = "127.0.0.1";

  SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s != INVALID_SOCKET) {
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(80);
    inet_pton(AF_INET, "8.8.8.8", &dst.sin_addr);
    if (connect(s, reinterpret_cast<sockaddr *>(&dst), sizeof(dst)) == 0) {
      sockaddr_in local{};
      int len = sizeof(local);
      if (getsockname(s, reinterpret_cast<sockaddr *>(&local), &len) == 0) {
        char ip[INET_ADDRSTRLEN] = {};
        if (inet_ntop(AF_INET, &local.sin_addr, ip, sizeof(ip))) result = ip;
      }
    }
    closesocket(s);
  }

  if (result == "127.0.0.1") {
    char host[256] = {};
    if (gethostname(host, sizeof(host)) == 0) {
      addrinfo hints{};
      hints.ai_family = AF_INET;
      hints.ai_socktype = SOCK_DGRAM;
      addrinfo *res = nullptr;
      if (getaddrinfo(host, nullptr, &hints, &res) == 0) {
        for (addrinfo *p = res; p; p = p->ai_next) {
          sockaddr_in *sin = reinterpret_cast<sockaddr_in *>(p->ai_addr);
          char ip[INET_ADDRSTRLEN] = {};
          if (inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip))) {
            std::string cand = ip;
            if (cand.rfind("127.", 0) != 0) {
              result = cand;
              break;
            }
          }
        }
        freeaddrinfo(res);
      }
    }
  }

  if (wsaReady) WSACleanup();
  return result;
#else
  std::string result = "127.0.0.1";

  int s = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (s >= 0) {
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(80);
    inet_pton(AF_INET, "8.8.8.8", &dst.sin_addr);
    if (::connect(s, reinterpret_cast<sockaddr *>(&dst), sizeof(dst)) == 0) {
      sockaddr_in local{};
      socklen_t len = sizeof(local);
      if (::getsockname(s, reinterpret_cast<sockaddr *>(&local), &len) == 0) {
        char ip[INET_ADDRSTRLEN] = {};
        if (inet_ntop(AF_INET, &local.sin_addr, ip, sizeof(ip))) result = ip;
      }
    }
    ::close(s);
  }

  if (result == "127.0.0.1") {
    char host[256] = {};
    if (gethostname(host, sizeof(host)) == 0) {
      addrinfo hints{};
      hints.ai_family = AF_INET;
      hints.ai_socktype = SOCK_DGRAM;
      addrinfo *res = nullptr;
      if (getaddrinfo(host, nullptr, &hints, &res) == 0) {
        for (addrinfo *p = res; p; p = p->ai_next) {
          sockaddr_in *sin = reinterpret_cast<sockaddr_in *>(p->ai_addr);
          char ip[INET_ADDRSTRLEN] = {};
          if (inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip))) {
            std::string cand = ip;
            if (cand.rfind("127.", 0) != 0) {
              result = cand;
              break;
            }
          }
        }
        freeaddrinfo(res);
      }
    }
  }
  return result;
#endif
}

std::string genOrderID() {
  std::time_t t = std::time(nullptr);
  std::tm tmv{};
  EGOPAY_LOCALTIME(&tmv, &t);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y%m%d%H%M%S", &tmv);
  return std::string(buf) + randomHex(4);
}

static std::string shortestDouble(double v) {
  char buf[64];
  auto r = std::to_chars(buf, buf + sizeof(buf), v);
  if (r.ec != std::errc{}) return "0";
  return std::string(buf, r.ptr);
}

std::string fixedShortest(double v) {
  if (std::isnan(v) || std::isinf(v)) return shortestDouble(v);
  std::string sh = shortestDouble(v);
  bool ok = true;
  Decimal d = Decimal::parse(sh, &ok);
  if (!ok) return sh;
  return d.toFixedString();
}

std::string javaDoubleString(double v) {
  if (std::isnan(v)) return "NaN";
  if (std::isinf(v)) return v > 0 ? "Infinity" : "-Infinity";
  if (v == 0.0) return std::signbit(v) ? "-0.0" : "0.0";

  double abs = std::fabs(v);
  bool scientific = (abs >= 1e7) || (abs < 1e-3);

  std::string fixed = fixedShortest(v);
  if (!scientific) {
    if (fixed.find('.') == std::string::npos) fixed += ".0";
    return fixed;
  }

  bool neg = !fixed.empty() && fixed[0] == '-';
  if (neg) fixed.erase(fixed.begin());

  size_t dot = fixed.find('.');
  std::string intPart = (dot == std::string::npos) ? fixed : fixed.substr(0, dot);
  std::string frac = (dot == std::string::npos) ? "" : fixed.substr(dot + 1);

  int exp10 = 0;
  std::string significant;
  if (intPart.find_first_not_of('0') != std::string::npos) {
    exp10 = static_cast<int>(intPart.size()) - 1;
    significant = intPart + frac;
  } else {
    size_t k = frac.find_first_not_of('0');
    if (k == std::string::npos) return "0.0";
    exp10 = -static_cast<int>(k + 1);
    significant = frac.substr(k);
  }
  while (!significant.empty() && significant.back() == '0')
    significant.pop_back();

  std::string mantissa;
  if (significant.empty()) {
    mantissa = "0.0";
  } else if (significant.size() == 1) {
    mantissa = significant + ".0";
  } else {
    mantissa = significant.substr(0, 1) + "." + significant.substr(1);
  }

  std::string expStr = std::to_string(std::abs(exp10));
  return (neg ? "-" : "") + mantissa + "E" + (exp10 < 0 ? "-" : "") + expStr;
}

std::string trimDecimalZero(std::string s) {
  if (s.find('.') != std::string::npos) {
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
  }
  if (s.empty() || s == "-") s = "0";
  return s;
}

std::string priceKey(int type, double price) {
  return std::to_string(type) + "-" + trimDecimalZero(fixedShortest(price));
}

double arithAdd(double a, double b) {
  return Decimal::parse(fixedShortest(a))
      .add(Decimal::parse(fixedShortest(b)))
      .toDouble();
}

double arithSub(double a, double b) {
  return Decimal::parse(fixedShortest(a))
      .sub(Decimal::parse(fixedShortest(b)))
      .toDouble();
}

bool decimalEquals(const std::string &text, double expected) {
  std::string t = text;
  size_t b = t.find_first_not_of(" \t\r\n");
  size_t e = t.find_last_not_of(" \t\r\n");
  if (b == std::string::npos) return false;
  t = t.substr(b, e - b + 1);
  if (t.empty()) return false;

  bool ok1 = true, ok2 = true;
  Decimal a = Decimal::parse(t, &ok1);
  Decimal c = Decimal::parse(fixedShortest(expected), &ok2);
  if (!ok1 || !ok2) return false;
  return a.compare(c) == 0;
}

std::string money2(double price) {
  bool ok = true;
  Decimal d = Decimal::parse(javaDoubleString(price), &ok);
  if (!ok) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", price);
    return buf;
  }
  return d.round2HalfUp().toFixedString();
}

std::string formatStatMoney(double v) {
  bool neg = v < 0;
  if (neg) v = -v;
  long long cents = static_cast<long long>(std::floor(v * 100.0 + 0.5));
  std::string digits = std::to_string(cents);
  while (digits.size() <= 2) digits = "0" + digits;

  std::string intPart = digits.substr(0, digits.size() - 2);
  std::string frac = digits.substr(digits.size() - 2);
  while (!frac.empty() && frac.back() == '0') frac.pop_back();

  std::string grouped;
  int n = static_cast<int>(intPart.size());
  for (int i = 0; i < n; ++i) {
    if (i > 0 && (n - i) % 3 == 0) grouped.push_back(',');
    grouped.push_back(intPart[i]);
  }

  std::string out = grouped;
  if (!frac.empty()) out += "." + frac;
  if (neg && out != "0") out = "-" + out;
  return out;
}

std::string appendQuery(const std::string &url, const std::string &query) {
  if (url.empty()) return query;
  if (url.find('?') != std::string::npos) return url + "&" + query;
  return url + "?" + query;
}

std::string strOrEmpty(const std::optional<std::string> &p) {
  return p.value_or("");
}

bool iequals(const std::string &a, const std::string &b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  }
  return true;
}

} // namespace egopay
