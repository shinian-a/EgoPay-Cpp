#include "decimal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace egopay {

static std::string trimCopy(const std::string &s) {
  size_t b = 0, e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}

Decimal Decimal::parse(const std::string &raw, bool *ok) {
  Decimal d;
  if (ok) *ok = true;
  std::string s = trimCopy(raw);
  if (s.empty()) {
    if (ok) *ok = false;
    return d;
  }

  if (s[0] == '+' || s[0] == '-') {
    d.neg = (s[0] == '-');
    s.erase(s.begin());
  }

  long long exp10 = 0;
  size_t epos = s.find_first_of("eE");
  if (epos != std::string::npos) {
    std::string expStr = s.substr(epos + 1);
    s = s.substr(0, epos);
    try {
      exp10 = std::stoll(expStr);
    } catch (...) {
      if (ok) *ok = false;
      return d;
    }
  }

  size_t dot = s.find('.');
  std::string intPart = (dot == std::string::npos) ? s : s.substr(0, dot);
  std::string fracPart =
      (dot == std::string::npos) ? "" : s.substr(dot + 1);

  for (char c : intPart + fracPart) {
    if (!std::isdigit(static_cast<unsigned char>(c))) {
      if (ok) *ok = false;
      return Decimal{};
    }
  }

  d.digits = intPart + fracPart;
  d.scale = static_cast<int>(fracPart.size());

  // 应用科学计数法指数：scale -= exp10；指数为正时在末尾补零。
  long long scale = static_cast<long long>(d.scale) - exp10;
  if (scale < 0) {
    d.digits.append(static_cast<size_t>(-scale), '0');
    d.scale = 0;
  } else {
    d.scale = static_cast<int>(scale);
  }

  d.normalize();
  return d;
}

void Decimal::normalize() {
  size_t i = 0;
  while (i + 1 < digits.size() && digits[i] == '0') ++i;
  digits.erase(0, i);
  if (digits.empty()) digits = "0";
  if (digits == "0") neg = false;
}

std::string Decimal::toFixedString() const {
  std::string sign = neg ? "-" : "";
  if (scale <= 0) return sign + digits;

  std::string d = digits;
  if (static_cast<int>(d.size()) <= scale) {
    d = std::string(static_cast<size_t>(scale) - d.size() + 1, '0') + d;
  }
  size_t dotPos = d.size() - static_cast<size_t>(scale);
  d.insert(dotPos, ".");
  return sign + d;
}

double Decimal::toDouble() const {
  try {
    return std::stod(toFixedString());
  } catch (...) {
    return 0.0;
  }
}

static std::string scaledInt(const Decimal &a, int targetScale) {
  std::string s = a.digits;
  if (targetScale > a.scale) {
    s.append(static_cast<size_t>(targetScale - a.scale), '0');
  }
  return s;
}

static int cmpAbsInt(const std::string &a, const std::string &b) {
  if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
  if (a == b) return 0;
  return a < b ? -1 : 1;
}

static std::string addInt(const std::string &a, const std::string &b) {
  std::string res;
  int i = static_cast<int>(a.size()) - 1;
  int j = static_cast<int>(b.size()) - 1;
  int carry = 0;
  while (i >= 0 || j >= 0 || carry) {
    int sum = carry;
    if (i >= 0) sum += a[i--] - '0';
    if (j >= 0) sum += b[j--] - '0';
    res.push_back(char('0' + sum % 10));
    carry = sum / 10;
  }
  std::reverse(res.begin(), res.end());
  return res;
}

// 要求 a >= b（非负整数串）。
static std::string subInt(const std::string &a, const std::string &b) {
  std::string res;
  int i = static_cast<int>(a.size()) - 1;
  int j = static_cast<int>(b.size()) - 1;
  int borrow = 0;
  while (i >= 0) {
    int da = a[i--] - '0';
    int db = (j >= 0 ? b[j--] - '0' : 0);
    int cur = da - db - borrow;
    if (cur < 0) {
      cur += 10;
      borrow = 1;
    } else {
      borrow = 0;
    }
    res.push_back(char('0' + cur));
  }
  std::reverse(res.begin(), res.end());
  size_t k = 0;
  while (k + 1 < res.size() && res[k] == '0') ++k;
  res.erase(0, k);
  return res;
}

int Decimal::compare(const Decimal &other) const {
  if (neg != other.neg) return neg ? -1 : 1;
  int target = std::max(scale, other.scale);
  std::string a = scaledInt(*this, target);
  std::string b = scaledInt(other, target);
  int c = cmpAbsInt(a, b);
  return neg ? -c : c;
}

Decimal Decimal::add(const Decimal &other) const {
  int target = std::max(scale, other.scale);
  std::string a = scaledInt(*this, target);
  std::string b = scaledInt(other, target);

  Decimal r;
  r.scale = target;
  if (neg == other.neg) {
    r.neg = neg;
    r.digits = addInt(a, b);
  } else {
    int c = cmpAbsInt(a, b);
    if (c >= 0) {
      r.digits = subInt(a, b);
      r.neg = (c > 0) && neg;
    } else {
      r.digits = subInt(b, a);
      r.neg = other.neg;
    }
  }
  r.normalize();
  return r;
}

Decimal Decimal::sub(const Decimal &other) const {
  Decimal negOther = other;
  negOther.neg = !other.neg;
  if (other.digits == "0") negOther.neg = false;
  return add(negOther);
}

Decimal Decimal::round2HalfUp() const {
  // 先把小数点位置固定：padded 至少包含整数位。
  std::string padded = digits;
  if (static_cast<int>(padded.size()) <= scale) {
    padded = std::string(static_cast<size_t>(scale) - padded.size() + 1, '0') +
             padded;
  }
  size_t dotPos = padded.size() - static_cast<size_t>(scale);

  // 保留整数部分 + 前两位小数，共 keep 个数字。
  size_t intDigits = dotPos; // 小数点前的数字个数
  size_t keep = intDigits + 2;

  Decimal r;
  r.scale = 2;
  if (keep >= padded.size()) {
    // 不足两位小数，补零即可。
    r.digits = padded;
    r.digits.append(keep - padded.size(), '0');
    r.neg = neg;
    r.normalize();
    return r;
  }

  std::string q = padded.substr(0, keep);
  char nextDigit = padded[keep]; // 第 3 位小数
  if (nextDigit >= '5') {
    q = addInt(q, "1");
  }
  r.digits = q;
  r.neg = neg;
  r.normalize();
  // normalize 不改 scale；整数前导零已去除，但 scale=2 时 toFixed 会补回。
  return r;
}

} // namespace egopay
