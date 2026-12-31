#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace egopay {

using Json = nlohmann::ordered_json;

// 与 Java com.vone.mq.entity.PayOrder / Go Order 一一对应。
struct Order {
  int64_t id = 0;
  std::string orderId;
  std::string payId;
  int64_t createDate = 0;
  int64_t payDate = 0;
  int64_t closeDate = 0;
  std::string param;
  int type = 0;
  double price = 0.0;
  double reallyPrice = 0.0;
  std::optional<std::string> notifyUrl;
  std::optional<std::string> returnUrl;
  std::optional<std::string> epayName;
  bool epayOrder = false;
  int state = 0;
  int isAuto = 0;
  std::string payUrl;
};

struct Qrcode {
  int64_t id = 0;
  std::string payUrl;
  double price = 0.0;
  int type = 0;
};

struct CreateOrderRes {
  std::string payId;
  std::string orderId;
  int payType = 0;
  double price = 0.0;
  double reallyPrice = 0.0;
  std::string payUrl;
  int isAuto = 0;
  int state = 0;
  int timeOut = 0;
  int64_t date = 0;
};

Json orderToJson(const Order &o);
void orderFromJson(const Json &j, Order &o);

Json qrcodeToJson(const Qrcode &q);
void qrcodeFromJson(const Json &j, Qrcode &q);

Json createOrderJson(const CreateOrderRes &r);

// 通用返回：成功 code=1，失败 code=-1，补单失败 code=-2。
Json jSuccess(const Json &data = nullptr);
Json jSuccessMsg(const std::string &msg = ""); // 空消息 -> “成功！”
Json jError(const std::string &msg);
Json jErrorData(int code, const Json &data);

// layui table 分页：成功 code=0。
Json jPage(int64_t count, const Json &rows);
Json jPageError(const std::string &msg);

} // namespace egopay
