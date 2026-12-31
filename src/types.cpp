#include "types.h"

#include <cmath>
#include <cstdint>

namespace egopay {

// 对齐 Go encoding/json：整数值 float64 不带小数点（10 -> 10，而非 10.0）。
static Json moneyNum(double v) {
  if (std::isfinite(v) && std::abs(v) < 1e15 && v == std::floor(v))
    return Json(static_cast<int64_t>(v));
  return Json(v);
}

static std::optional<std::string> optStr(const Json &j, const char *key) {
  if (!j.contains(key) || j[key].is_null() || !j[key].is_string())
    return std::nullopt;
  return j[key].get<std::string>();
}

Json orderToJson(const Order &o) {
  Json j = Json::object();
  j["id"] = o.id;
  j["orderId"] = o.orderId;
  j["payId"] = o.payId;
  j["createDate"] = o.createDate;
  j["payDate"] = o.payDate;
  j["closeDate"] = o.closeDate;
  j["param"] = o.param;
  j["type"] = o.type;
  j["price"] = moneyNum(o.price);
  j["reallyPrice"] = moneyNum(o.reallyPrice);
  j["notifyUrl"] = o.notifyUrl ? Json(*o.notifyUrl) : Json(nullptr);
  j["returnUrl"] = o.returnUrl ? Json(*o.returnUrl) : Json(nullptr);
  j["epayName"] = o.epayName ? Json(*o.epayName) : Json(nullptr);
  j["epayOrder"] = o.epayOrder;
  j["state"] = o.state;
  j["isAuto"] = o.isAuto;
  j["payUrl"] = o.payUrl;
  return j;
}

void orderFromJson(const Json &j, Order &o) {
  o.id = j.value("id", (int64_t)0);
  o.orderId = j.value("orderId", "");
  o.payId = j.value("payId", "");
  o.createDate = j.value("createDate", (int64_t)0);
  o.payDate = j.value("payDate", (int64_t)0);
  o.closeDate = j.value("closeDate", (int64_t)0);
  o.param = j.value("param", "");
  o.type = j.value("type", 0);
  o.price = j.value("price", 0.0);
  o.reallyPrice = j.value("reallyPrice", 0.0);
  o.notifyUrl = optStr(j, "notifyUrl");
  o.returnUrl = optStr(j, "returnUrl");
  o.epayName = optStr(j, "epayName");
  o.epayOrder = j.value("epayOrder", false);
  o.state = j.value("state", 0);
  o.isAuto = j.value("isAuto", 0);
  o.payUrl = j.value("payUrl", "");
}

Json qrcodeToJson(const Qrcode &q) {
  Json j = Json::object();
  j["id"] = q.id;
  j["payUrl"] = q.payUrl;
  j["price"] = moneyNum(q.price);
  j["type"] = q.type;
  return j;
}

void qrcodeFromJson(const Json &j, Qrcode &q) {
  q.id = j.value("id", (int64_t)0);
  q.payUrl = j.value("payUrl", "");
  q.price = j.value("price", 0.0);
  q.type = j.value("type", 0);
}

Json createOrderJson(const CreateOrderRes &r) {
  Json j = Json::object();
  j["payId"] = r.payId;
  j["orderId"] = r.orderId;
  j["payType"] = r.payType;
  j["price"] = moneyNum(r.price);
  j["reallyPrice"] = moneyNum(r.reallyPrice);
  j["payUrl"] = r.payUrl;
  j["isAuto"] = r.isAuto;
  j["state"] = r.state;
  j["timeOut"] = r.timeOut;
  j["date"] = r.date;
  return j;
}

Json jSuccess(const Json &data) {
  return Json{{"code", 1}, {"msg", "成功"}, {"data", data}};
}

Json jSuccessMsg(const std::string &msg) {
  return Json{{"code", 1}, {"msg", msg.empty() ? "成功！" : msg}, {"data", nullptr}};
}

Json jError(const std::string &msg) {
  return Json{{"code", -1}, {"msg", msg}, {"data", nullptr}};
}

Json jErrorData(int code, const Json &data) {
  return Json{{"code", code}, {"msg", "失败"}, {"data", data}};
}

Json jPage(int64_t count, const Json &rows) {
  return Json{{"code", 0}, {"msg", "成功"}, {"count", count}, {"data", rows}};
}

Json jPageError(const std::string &msg) {
  return Json{{"code", -1}, {"msg", msg}, {"count", 0}, {"data", nullptr}};
}

} // namespace egopay
