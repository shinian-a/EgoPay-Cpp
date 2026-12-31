#pragma once

#include <cstdint>
#include <string>

namespace egopay {

// 精确十进制有限数（金额计算用），避免 double 反复 +/-0.01 产生二进制误差。
// 内部表示：neg + 去掉小数点的整数 digits + 小数位数 scale（scale>=0）。
// 仅覆盖支付金额所需的非负/加减/比较/两位四舍五入，不做乘除。
class Decimal {
public:
  bool neg = false;
  std::string digits = "0"; // 无符号整数数字，无前导零（"0" 除外）
  int scale = 0;            // 小数点后位数

  static Decimal parse(const std::string &raw, bool *ok = nullptr);

  // 按当前 scale 输出定点字符串（整数无小数时也不带小数点由调用方决定，
  // 这里 scale>0 会保留小数点与补零）。
  std::string toFixedString() const;

  double toDouble() const;

  // 数值比较：-1 / 0 / 1。
  int compare(const Decimal &other) const;

  Decimal add(const Decimal &other) const;
  Decimal sub(const Decimal &other) const; // 要求 *this >= other

  // HALF_UP 保留两位小数（对应 BigDecimal setScale(2, HALF_UP)）。
  Decimal round2HalfUp() const;

private:
  void normalize();
  static std::string alignInt(const Decimal &a, int targetScale);
};

} // namespace egopay
