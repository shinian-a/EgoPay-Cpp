#pragma once

#include "sign.h"
#include "store.h"
#include "types.h"

#include <optional>
#include <string>

namespace egopay {

class Service {
public:
  explicit Service(Store &db) : db_(db) {}

  std::string setting(const std::string &key);

  // 下单 / 关闭 / 监控端 / 查询
  Json createOrder(const std::string &payId, const std::string &param, int type,
                   const std::string &priceRaw,
                   const std::optional<std::string> &notifyUrl,
                   const std::optional<std::string> &returnUrl,
                   const std::optional<std::string> &epayName,
                   const std::string &sign, bool epayOrder);
  Json closeOrder(const std::string &orderId, const std::string &sign);
  Json appHeart(const std::string &t, const std::string &sign);
  Json appPush(const std::optional<int> &type, const std::string &price,
               const std::string &t, const std::string &sign);
  Json getState(const std::string &t, const std::string &sign);
  Json getOrder(const std::string &orderId);
  Json getOrderByPayId(const std::string &payId);
  Json checkOrder(const std::string &orderId);

  // 管理端
  Json login(const std::string &user, const std::string &pass);
  Json saveSetting(const std::string &user, const std::string &pass,
                   const std::string &pid, const std::string &notifyUrl,
                   const std::string &returnUrl, const std::string &key,
                   const std::string &wxpay, const std::string &zfbpay,
                   const std::string &close, const std::string &payQf);
  Json getSettings();
  Json getOrders(int page, int limit, const std::optional<int> &type,
                 const std::optional<int> &state);
  Json setBd(int64_t id);
  Json addPayQrcode(const std::string &payUrl, double price, int type);
  Json delPayQrcode(int64_t id);
  Json getPayQrcodes(int page, int limit, const std::optional<int> &type);
  Json getMain();
  Json delOrder(int64_t id);
  Json delGqOrder();
  Json delLastOrder();

  // 回调校验，返回 success / error / error_sign。
  std::string verifyReturnNotify(const Params &values);

  // 供手动补单复用。
  std::string buildEpayNotifyQuery(const Order &o, const std::string &key);

private:
  Json buildOrderResponse(const Order &o);
  std::string legacySignedQuery(const Order &o, const std::string &key);
  Params buildEpayNotifyParams(const Order &o);
  Json notifyPaidOrder(const Order &o);
  void setStateByOrderId(int64_t id, int state);

  Store &db_;
};

// 每 30 秒：关闭超时订单、刷新监控端心跳状态。
void runCron(Store &db);

} // namespace egopay
