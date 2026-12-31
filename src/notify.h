#pragma once

#include <string>

namespace egopay {

struct NotifyResult {
  std::string body;
  bool responded = false; // 网络成功且状态码为 2xx
};

// 对应 SendNotify：先 GET，响应非 success 再以表单 POST 重试。
NotifyResult sendNotify(const std::string &rawUrl, const std::string &query);

bool isSuccessBody(const std::string &body);

} // namespace egopay
