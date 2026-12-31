#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace egopay {

int64_t nowMillis();

std::string md5Hex(const std::string &text);
std::string randomHex(int bytes);

// application/x-www-form-urlencoded 编码（空格 -> '+'），对齐 Go url.QueryEscape。
std::string urlEncode(const std::string &v);

std::string localIP();
std::string genOrderID(); // yyyyMMddHHmmss + 8 hex

// 对齐 Java Double.toString / Go javaDoubleString 的金额字符串。
std::string javaDoubleString(double v);

// Go strconv.FormatFloat(v, 'f', -1, 64)：定点最短表示。
std::string fixedShortest(double v);

std::string trimDecimalZero(std::string s);
std::string priceKey(int type, double price); // 例如 1-10.01、2-10

double arithAdd(double a, double b);
double arithSub(double a, double b);

// 表单金额文本与订单 double 的十进制数值比较（BigDecimal.compareTo==0）。
bool decimalEquals(const std::string &text, double expected);

// 两位小数 HALF_UP，恒返回两位小数字符串。
std::string money2(double price);

// 后台统计金额：最多两位小数 + 千分位。
std::string formatStatMoney(double v);

std::string appendQuery(const std::string &url, const std::string &query);

std::string strOrEmpty(const std::optional<std::string> &p);

bool iequals(const std::string &a, const std::string &b);

} // namespace egopay
