#include "notify.h"
#include "service.h"
#include "util.h"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>

namespace egopay {

static bool parseDoubleStrict(const std::string &s, double &out) {
  if (s.empty()) return false;
  errno = 0;
  char *end = nullptr;
  out = std::strtod(s.c_str(), &end);
  if (end != s.c_str() + s.size()) return false;
  if (errno == ERANGE) return false;
  return true;
}

static bool parseInt64(const std::string &s, int64_t &out) {
  if (s.empty()) return false;
  char *end = nullptr;
  out = std::strtoll(s.c_str(), &end, 10);
  return end == s.c_str() + s.size();
}

static bool startsWith(const std::string &s, const std::string &prefix) {
  return s.size() >= prefix.size() &&
         s.compare(0, prefix.size(), prefix) == 0;
}

std::string Service::setting(const std::string &key) {
  std::string v;
  db_.read([&](const Data &d) {
    auto it = d.settings.find(key);
    if (it != d.settings.end()) v = it->second;
  });
  return v;
}

Json Service::createOrder(
    const std::string &payId, const std::string &param, int type,
    const std::string &priceRaw,
    const std::optional<std::string> &notifyUrl,
    const std::optional<std::string> &returnUrl,
    const std::optional<std::string> &epayName, const std::string &sign,
    bool epayOrder) {
  std::string trimmedPayId = payId;
  size_t b = trimmedPayId.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) trimmedPayId.clear();
  else trimmedPayId = trimmedPayId.substr(
          b, trimmedPayId.find_last_not_of(" \t\r\n") - b + 1);

  if (trimmedPayId.empty() || (type != 1 && type != 2) || priceRaw.empty() ||
      sign.find_first_not_of(" \t\r\n") == std::string::npos) {
    return jError("订单参数不完整");
  }

  std::string key = setting("key");
  if (key.empty()) return jError("系统通讯密钥未配置");

  std::string expect =
      md5Hex(payId + param + std::to_string(type) + priceRaw + key);
  if (sign != expect) return jError("签名校验不通过");

  double priceD = 0;
  if (!parseDoubleStrict(priceRaw, priceD))
    return jError("订单金额格式错误");
  if (std::isnan(priceD) || std::isinf(priceD) || priceD <= 0 ||
      priceD > 100000000.0) {
    return jError("订单金额必须大于0");
  }

  int payQf = 0;
  long long qf = 0;
  if (!parseInt64(setting("payQf"), qf) || (qf != 1 && qf != 2))
    return jError("价格区分方式未正确配置");
  payQf = static_cast<int>(qf);

  int timeOut = 0;
  {
    long long to = 0;
    if (!parseInt64(setting("close"), to) || to <= 0)
      return jError("订单有效期未正确配置");
    timeOut = static_cast<int>(to);
  }

  std::string bizErr;
  Order created;
  bool haveCreated = false;

  bool persisted = db_.write([&](Data &d) {
    if (findOrderByPayId(d, payId) != nullptr) {
      bizErr = "商户订单号已存在！";
      return;
    }

    double really = priceD;
    std::string pKey;
    bool allocated = false;
    int attempts = 0;
    while (!allocated && attempts < 10000) {
      ++attempts;
      pKey = priceKey(type, really);

      if (findPendingByAmount(d, really, type) == nullptr)
        d.prices.erase(pKey);

      auto occ = d.prices.find(pKey);
      if (occ != d.prices.end() && occ->second) {
        if (payQf == 1) really = arithAdd(really, 0.01);
        else really = arithSub(really, 0.01);
        if (really <= 0) {
          bizErr = "所有金额均被占用";
          return;
        }
        continue;
      }
      d.prices[pKey] = true;
      allocated = true;
    }
    if (!allocated) {
      bizErr = "当前金额区间已无可用金额";
      return;
    }

    std::string payUrl;
    auto wit = d.settings.find("wxpay");
    if (wit != d.settings.end()) payUrl = wit->second;
    if (type == 2) {
      payUrl.clear();
      auto zit = d.settings.find("zfbpay");
      if (zit != d.settings.end()) payUrl = zit->second;
    }
    if (payUrl.empty()) {
      d.prices.erase(pKey);
      bizErr = "请您先进入后台配置程序";
      return;
    }

    int isAuto = 1;
    if (Qrcode *qr = findQrcodeByPriceType(d, really, type)) {
      payUrl = qr->payUrl;
      isAuto = 0;
    }

    int64_t now = nowMillis();
    Order o;
    o.id = d.nextOrderId++;
    o.orderId = genOrderID();
    o.payId = payId;
    o.createDate = now;
    o.payDate = 0;
    o.closeDate = 0;
    o.param = param;
    o.type = type;
    o.price = priceD;
    o.reallyPrice = really;
    o.notifyUrl = notifyUrl;
    o.returnUrl = returnUrl;
    o.epayName = epayName;
    o.epayOrder = epayOrder;
    o.state = 0;
    o.isAuto = isAuto;
    o.payUrl = payUrl;
    d.orders.push_back(o);
    created = o;
    haveCreated = true;
  });

  if (!persisted) return jError("系统繁忙，请稍后再试");
  if (!bizErr.empty()) return jError(bizErr);
  if (!haveCreated) return jError("系统繁忙，请稍后再试");

  CreateOrderRes r;
  r.payId = created.payId;
  r.orderId = created.orderId;
  r.payType = created.type;
  r.price = created.price;
  r.reallyPrice = created.reallyPrice;
  r.payUrl = created.payUrl;
  r.isAuto = created.isAuto;
  r.state = 0;
  r.timeOut = timeOut;
  r.date = created.createDate;
  return jSuccess(createOrderJson(r));
}

Json Service::closeOrder(const std::string &orderId,
                         const std::string &sign) {
  std::string key = setting("key");
  if (key.empty()) return jError("系统通讯密钥未配置");
  if (sign != md5Hex(orderId + key)) return jError("签名校验不通过");

  std::string msg;
  bool ok = db_.write([&](Data &d) {
    Order *o = findOrderByOrderId(d, orderId);
    if (!o) {
      msg = "云端订单编号不存在";
      return;
    }
    if (o->state != 0) {
      msg = "订单状态不允许关闭";
      return;
    }
    d.prices.erase(priceKey(o->type, o->reallyPrice));
    o->closeDate = nowMillis();
    o->state = -1;
  });
  if (!ok) return jError("系统繁忙，请稍后再试");
  if (!msg.empty()) return jError(msg);
  return jSuccessMsg("");
}

Json Service::appHeart(const std::string &t, const std::string &sign) {
  std::string key = setting("key");
  if (key.empty() || t.empty() || sign.empty()) return jError("参数不完整");
  if (md5Hex(t + key) != sign) return jError("签名校验错误");

  int64_t clientTime = 0;
  if (!parseInt64(t, clientTime)) return jError("客户端时间格式错误");
  int64_t diff = clientTime - nowMillis();
  if (diff < 0) diff = -diff;
  if (diff > 50 * 1000) return jError("客户端时间错误");

  db_.write([&](Data &d) {
    d.settings["lastheart"] = t;
    d.settings["jkstate"] = "1";
  });
  return jSuccessMsg("");
}

Json Service::appPush(const std::optional<int> &type,
                     const std::string &priceRaw, const std::string &t,
                     const std::string &sign) {
  if (!type.has_value() || priceRaw.empty() || t.empty() || sign.empty())
    return jError("推送参数不完整");

  std::string key = setting("key");
  if (key.empty()) return jError("系统通讯密钥未配置");

  int64_t paymentTime = 0;
  double paymentPrice = 0;
  if (!parseInt64(t, paymentTime) ||
      !parseDoubleStrict(priceRaw, paymentPrice)) {
    return jError("推送参数模式错误");
  }
  if (std::isnan(paymentPrice) || std::isinf(paymentPrice) ||
      paymentPrice <= 0) {
    return jError("支付金额错误");
  }
  int64_t diff = paymentTime - nowMillis();
  if (diff < 0) diff = -diff;
  if (diff > 50 * 1000) return jError("客户端时间错误");

  if (md5Hex(std::to_string(*type) + priceRaw + t + key) != sign)
    return jError("签名校验错误");

  bool shouldNotify = false;
  Order notifyOrder;
  bool haveNotifyOrder = false;

  db_.write([&](Data &d) {
    d.settings["lastpay"] = t;

    if (Order *processed = findOrderByPayDate(d, paymentTime)) {
      if (startsWith(processed->payId, "无订单转账") || processed->state == 1) {
        return;
      }
      shouldNotify = true;
      notifyOrder = *processed;
      if (processed->notifyUrl) notifyOrder.notifyUrl = processed->notifyUrl;
      if (processed->returnUrl) notifyOrder.returnUrl = processed->returnUrl;
      if (processed->epayName) notifyOrder.epayName = processed->epayName;
      haveNotifyOrder = true;
      return;
    }

    Order *matched = findPendingByAmount(d, paymentPrice, *type);
    if (!matched) {
      std::string noKey = "无订单转账" + t;
      int64_t now = nowMillis();
      Order o;
      o.id = d.nextOrderId++;
      o.orderId = noKey;
      o.payId = noKey;
      o.createDate = now;
      o.payDate = paymentTime;
      o.closeDate = now;
      o.param = "无订单转账";
      o.type = *type;
      o.price = paymentPrice;
      o.reallyPrice = paymentPrice;
      o.state = 1;
      o.isAuto = 1;
      o.payUrl = "无订单转账";
      d.orders.push_back(o);
      return;
    }

    d.prices.erase(priceKey(matched->type, paymentPrice));
    matched->state = 1;
    matched->payDate = paymentTime;
    matched->closeDate = nowMillis();

    shouldNotify = true;
    notifyOrder = *matched;
    haveNotifyOrder = true;
  });

  if (shouldNotify && haveNotifyOrder) return notifyPaidOrder(notifyOrder);
  return jSuccessMsg("");
}

Json Service::getState(const std::string &t, const std::string &sign) {
  std::string key = setting("key");
  if (key.empty() || t.empty() || sign.empty()) return jError("参数不完整");
  if (md5Hex(t + key) != sign) return jError("签名校验不通过");

  std::string state, lastheart, lastpay;
  bool ok = false;
  db_.read([&](const Data &d) {
    auto g = [&](const std::string &k) {
      auto it = d.settings.find(k);
      return it == d.settings.end() ? "" : it->second;
    };
    state = g("jkstate");
    lastheart = g("lastheart");
    lastpay = g("lastpay");
    ok = !state.empty() && !lastheart.empty() && !lastpay.empty();
  });
  if (!ok) return jError("监控端状态未初始化");

  return jSuccess(Json{
      {"state", state},
      {"lastheart", lastheart},
      {"lastpay", lastpay},
  });
}

Json Service::buildOrderResponse(const Order &o) {
  std::string timeoutRaw = setting("close");
  long long timeOut = 0;
  if (!parseInt64(timeoutRaw, timeOut)) return jError("订单有效期未配置");

  CreateOrderRes r;
  r.payId = o.payId;
  r.orderId = o.orderId;
  r.payType = o.type;
  r.price = o.price;
  r.reallyPrice = o.reallyPrice;
  r.payUrl = o.payUrl;
  r.isAuto = o.isAuto;
  r.state = o.state;
  r.timeOut = static_cast<int>(timeOut);
  r.date = o.createDate;
  return jSuccess(createOrderJson(r));
}

Json Service::getOrder(const std::string &orderId) {
  Order o;
  bool found = false;
  db_.read([&](const Data &d) {
    if (Order *p = findOrderByOrderId(const_cast<Data &>(d), orderId)) {
      o = *p;
      found = true;
    }
  });
  if (!found) return jError("云端订单编号不存在");
  return buildOrderResponse(o);
}

Json Service::getOrderByPayId(const std::string &payId) {
  Order o;
  bool found = false;
  db_.read([&](const Data &d) {
    if (Order *p = findOrderByPayId(const_cast<Data &>(d), payId)) {
      o = *p;
      found = true;
    }
  });
  if (!found) return jError("云端订单编号不存在");
  return buildOrderResponse(o);
}

std::string Service::legacySignedQuery(const Order &o,
                                      const std::string &key) {
  std::string priceStr = javaDoubleString(o.price);
  std::string reallyStr = javaDoubleString(o.reallyPrice);
  std::string signRaw = o.payId + o.param + std::to_string(o.type) +
                        priceStr + reallyStr + key;
  std::string sign = md5Hex(signRaw);

  return "payId=" + urlEncode(o.payId) +
         "&param=" + urlEncode(o.param) +
         "&type=" + std::to_string(o.type) +
         "&price=" + urlEncode(priceStr) +
         "&reallyPrice=" + urlEncode(reallyStr) +
         "&sign=" + sign;
}

Params Service::buildEpayNotifyParams(const Order &o) {
  std::string name = strOrEmpty(o.epayName);
  if (name.empty()) name = "商品";

  Params m;
  m["pid"] = setting("pid");
  m["trade_no"] = o.orderId;
  m["out_trade_no"] = o.payId;
  m["type"] = (o.type == 2) ? "alipay" : "wxpay";
  m["name"] = name;
  m["money"] = money2(o.price);
  m["trade_status"] = "TRADE_SUCCESS";
  m["sign_type"] = "MD5";
  if (!o.param.empty()) m["param"] = o.param;
  return m;
}

std::string Service::buildEpayNotifyQuery(const Order &o,
                                         const std::string &key) {
  return buildSignedQuery(buildEpayNotifyParams(o), key);
}

Json Service::checkOrder(const std::string &orderId) {
  Order o;
  bool found = false;
  db_.read([&](const Data &d) {
    if (Order *p = findOrderByOrderId(const_cast<Data &>(d), orderId)) {
      o = *p;
      found = true;
    }
  });
  if (!found) return jError("云端订单编号不存在");
  if (o.state == 0) return jError("订单未支付");
  if (o.state == -1) return jError("订单已过期");

  std::string key = setting("key");
  if (key.empty()) return jError("系统通讯密钥未配置");

  std::string url = strOrEmpty(o.returnUrl);
  if (url.empty()) url = setting("returnUrl");
  if (url.find_first_not_of(" \t\r\n") == std::string::npos)
    return jError("订单未配置同步跳转地址");

  std::string query = o.epayOrder
                          ? buildSignedQuery(buildEpayNotifyParams(o), key)
                          : legacySignedQuery(o, key);
  return jSuccess(appendQuery(url, query));
}

void Service::setStateByOrderId(int64_t id, int state) {
  db_.write([&](Data &d) {
    for (auto &o : d.orders) {
      if (o.id == id) {
        o.state = state;
        return;
      }
    }
  });
}

Json Service::notifyPaidOrder(const Order &o) {
  std::string key = setting("key");
  std::string url;

  db_.write([&](Data &d) {
    Order *cur = findOrderByOrderId(d, o.orderId);
    if (!cur) return;
    url = strOrEmpty(cur->notifyUrl);
    if (url.find_first_not_of(" \t\r\n") == std::string::npos) {
      std::string global = [&] {
        auto it = d.settings.find("notifyUrl");
        return it == d.settings.end() ? "" : it->second;
      }();
      if (global.find_first_not_of(" \t\r\n") != std::string::npos) {
        url = global;
        cur->notifyUrl = global;
      }
    }
  });

  if (url.find_first_not_of(" \t\r\n") == std::string::npos) {
    setStateByOrderId(o.id, 2);
    return jError("订单未配置异步通知地址");
  }

  std::string query = o.epayOrder
                          ? buildSignedQuery(buildEpayNotifyParams(o), key)
                          : legacySignedQuery(o, key);

  NotifyResult nr = sendNotify(url, query);
  if (nr.responded && isSuccessBody(nr.body)) {
    setStateByOrderId(o.id, 1);
    return jSuccessMsg("");
  }
  setStateByOrderId(o.id, 2);
  return jError("通知异步地址失败或无响应");
}

void runCron(Store &db) {
  std::string closeRaw;
  db.read([&](const Data &d) {
    auto it = d.settings.find("close");
    if (it != d.settings.end()) closeRaw = it->second;
  });

  long long minutes = 0;
  if (!closeRaw.empty() &&
      std::from_chars(closeRaw.data(),
                      closeRaw.data() + closeRaw.size(), minutes)
              .ec == std::errc{} &&
      minutes > 0) {
    int64_t threshold = nowMillis() - minutes * 60 * 1000;
    db.write([&](Data &d) {
      int64_t now = nowMillis();
      for (auto &o : d.orders) {
        if (o.state == 0 && o.createDate < threshold) {
          o.closeDate = now;
          o.state = -1;
          d.prices.erase(priceKey(o.type, o.reallyPrice));
        }
      }
    });
  }

  std::string state, lastheart;
  db.read([&](const Data &d) {
    auto g = [&](const std::string &k) {
      auto it = d.settings.find(k);
      return it == d.settings.end() ? "" : it->second;
    };
    state = g("jkstate");
    lastheart = g("lastheart");
  });

  if (state == "1") {
    int64_t hb = 0;
    if (std::from_chars(lastheart.data(),
                        lastheart.data() + lastheart.size(), hb)
            .ec == std::errc{} &&
        nowMillis() - hb > 60 * 1000) {
      db.write([&](Data &d) {
        auto it = d.settings.find("jkstate");
        if (it != d.settings.end() && it->second == "1")
          d.settings["jkstate"] = "0";
      });
    }
  }
}

} // namespace egopay
