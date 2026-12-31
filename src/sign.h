#pragma once

#include <map>
#include <string>

namespace egopay {

// 参数表：std::map 按 key ASCII 字典序排列。
using Params = std::map<std::string, std::string>;

// 剔除 sign/sign_type 与空值，按字典序拼 k=v&k=v（值不做 URL 编码）。
std::string signContent(const Params &params);

// 32 位小写 MD5：signContent + key。
std::string epaySign(const Params &params, const std::string &key);

// 大小写不敏感验签。
bool epayVerify(const Params &params, const std::string &sign,
                const std::string &key);

// 非空参数（含 sign_type）按字典序 URL 编码输出，末尾追加未编码的 sign。
std::string buildSignedQuery(const Params &params, const std::string &key);

} // namespace egopay
