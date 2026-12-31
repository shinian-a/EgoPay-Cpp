#include "notify.h"
#include "service.h"
#include "util.h"

#include "compat.h"

#include <charconv>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace egopay {

static bool parseInt64(const std::string &s, int64_t &out) {
  if (s.empty()) return false;
  char *end = nullptr;
  out = std::strtoll(s.c_str(), &end, 10);
  return end == s.c_str() + s.size();
}

static bool typeMatches(const std::string &value, int expectedType) {
  if (value.empty()) return false;
  if (value == std::to_string(expectedType)) return true;
  if (expectedType == 1 && iequals(value, "wxpay")) return true;
  if (expectedType == 2 && iequals(value, "alipay")) return true;
  return false;
}

Json Service::login(const std::string &user, const std::string &pass) {
  std::string cu, cp;
  db_.read([&](const Data &d) {
    auto it1 = d.settings.find("user");
    if (it1 != d.settings.end()) cu = it1->second;
    auto it2 = d.settings.find("pass");
    if (it2 != d.settings.end()) cp = it2->second;
  });
  if (cu.empty() || cp.empty() || cu != user || cp != pass)
    return jError("账号或密码不正确");

  if (user == "admin" && pass == "admin")
    return jSuccess(Json{{"weakPassword", true}});
  return jSuccessMsg("");
}

Json Service::saveSetting(const std::string &user, const std::string &pass,
                          const std::string &pid,
                          const std::string &notifyUrl,
                          const std::string &returnUrl,
                          const std::string &key, const std::string &wxpay,
                          const std::string &zfbpay, const std::string &close,
                          const std::string &payQf) {
  db_.write([&](Data &d) {
    d.settings["user"] = user;
    d.settings["pass"] = pass;
    if (pid.find_first_not_of(" \t\r\n") != std::string::npos)
      d.settings["pid"] = pid;
    d.settings["notifyUrl"] = notifyUrl;
    d.settings["returnUrl"] = returnUrl;
    d.settings["key"] = key;
    d.settings["wxpay"] = wxpay;
    d.settings["zfbpay"] = zfbpay;
    d.settings["payQf"] = payQf;
    d.settings["close"] = close;
  });
  return jSuccessMsg("");
}

Json Service::getSettings() {
  Json m = Json::object();
  db_.read([&](const Data &d) {
    for (const auto &[k, v] : d.settings) m[k] = v;
  });
  return jSuccess(m);
}

Json Service::getOrders(int page, int limit,
                        const std::optional<int> &typeFilter,
                        const std::optional<int> &stateFilter) {
  if (page < 1) page = 1;
  if (limit < 1 || limit > 100) limit = 10;

  int64_t total = 0;
  Json rows = Json::array();

  db_.read([&](const Data &d) {
    std::vector<Order> filtered;
    for (const Order &o : sortedOrdersDesc(d)) {
      if (typeFilter.has_value() && o.type != *typeFilter) continue;
      if (stateFilter.has_value() && o.state != *stateFilter) continue;
      filtered.push_back(o);
    }
    total = static_cast<int64_t>(filtered.size());
    int64_t start = static_cast<int64_t>(page - 1) * limit;
    if (start >= static_cast<int64_t>(filtered.size())) return;
    int64_t end = std::min<int64_t>(start + limit, filtered.size());
    for (int64_t i = start; i < end; ++i)
      rows.push_back(orderToJson(filtered[static_cast<size_t>(i)]));
  });

  return jPage(total, rows);
}

Json Service::setBd(int64_t id) {
  Order o;
  bool found = false;
  db_.read([&](const Data &d) {
    if (const Order *p = findOrderById(const_cast<Data &>(d), id)) {
      o = *p;
      found = true;
    }
  });
  if (!found) return jError("订单不存在");

  std::string key = setting("key");
  if (key.empty()) return jError("系统通讯密钥未配置");

  std::string query;
  if (o.epayOrder) {
    std::string pid = setting("pid");
    if (pid.empty()) return jError("商户ID未配置");
    query = buildEpayNotifyQuery(o, key);
  } else {
    query = legacySignedQuery(o, key);
  }

  std::string url = strOrEmpty(o.notifyUrl);
  if (url.empty()) url = setting("notifyUrl");
  if (url.empty())
    return jError("您还未配置异步通知地址，请现在系统配置中配置");

  NotifyResult nr = sendNotify(url, query);
  if (nr.responded && isSuccessBody(nr.body)) {
    db_.write([&](Data &d) {
      Order *cur = findOrderById(d, id);
      if (cur) {
        if (cur->state == 0)
          d.prices.erase(priceKey(cur->type, cur->reallyPrice));
        cur->state = 1;
      }
    });
    return jSuccessMsg("");
  }

  if (!nr.responded) return jErrorData(-2, "通知地址无响应");
  return jErrorData(-2, nr.body);
}

Json Service::addPayQrcode(const std::string &payUrl, double price, int type) {
  if (payUrl.empty() || price == 0.0 || type == 0) return jError("失败");
  db_.write([&](Data &d) {
    Qrcode q;
    q.id = d.nextQrcodeId++;
    q.payUrl = payUrl;
    q.price = price;
    q.type = type;
    d.qrcodes.push_back(q);
  });
  return jSuccessMsg("");
}

Json Service::delPayQrcode(int64_t id) {
  bool exists = false;
  db_.write([&](Data &d) {
    for (auto it = d.qrcodes.begin(); it != d.qrcodes.end(); ++it) {
      if (it->id == id) {
        exists = true;
        d.qrcodes.erase(it);
        break;
      }
    }
  });
  if (!exists) return jError("二维码不存在");
  return jSuccessMsg("");
}

Json Service::getPayQrcodes(int page, int limit,
                            const std::optional<int> &typeFilter) {
  if (page < 1) page = 1;
  if (limit < 1 || limit > 100) limit = 10;

  int64_t total = 0;
  Json rows = Json::array();
  db_.read([&](const Data &d) {
    std::vector<Qrcode> filtered;
    for (const Qrcode &q : sortedQrcodesDesc(d)) {
      if (typeFilter.has_value() && q.type != *typeFilter) continue;
      filtered.push_back(q);
    }
    total = static_cast<int64_t>(filtered.size());
    int64_t start = static_cast<int64_t>(page - 1) * limit;
    if (start >= static_cast<int64_t>(filtered.size())) return;
    int64_t end = std::min<int64_t>(start + limit, filtered.size());
    for (int64_t i = start; i < end; ++i)
      rows.push_back(qrcodeToJson(filtered[static_cast<size_t>(i)]));
  });
  return jPage(total, rows);
}

Json Service::getMain() {
  std::time_t nowT = std::time(nullptr);
  std::tm local{};
  EGOPAY_LOCALTIME(&local, &nowT);
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  int64_t startOfDay =
      static_cast<int64_t>(std::mktime(&local)) * 1000;
  int64_t endOfDay = startOfDay + 86399999;

  int todayOrder = 0, todaySuccess = 0, todayClose = 0;
  double todayMoney = 0.0, countMoney = 0.0;
  int countOrder = 0;

  db_.read([&](const Data &d) {
    for (const Order &o : d.orders) {
      if (o.createDate >= startOfDay && o.createDate <= endOfDay) {
        ++todayOrder;
        if (o.state == 1 || o.state == 2) {
          ++todaySuccess;
          todayMoney += o.price;
        }
        if (o.state == -1) ++todayClose;
      }
      if (o.state == 1 || o.state == 2) {
        ++countOrder;
        countMoney += o.price;
      }
    }
  });

  return jSuccess(Json{
      {"todayOrder", std::to_string(todayOrder)},
      {"todaySuccessOrder", std::to_string(todaySuccess)},
      {"todayCloseOrder", std::to_string(todayClose)},
      {"todayMoney", formatStatMoney(todayMoney)},
      {"countOrder", std::to_string(countOrder)},
      {"countMoney", formatStatMoney(countMoney)},
  });
}

Json Service::delOrder(int64_t id) {
  bool found = false;
  db_.write([&](Data &d) {
    for (auto it = d.orders.begin(); it != d.orders.end(); ++it) {
      if (it->id == id) {
        found = true;
        if (it->state == 0)
          d.prices.erase(priceKey(it->type, it->reallyPrice));
        d.orders.erase(it);
        return;
      }
    }
  });
  if (!found) return jError("订单不存在");
  return jSuccessMsg("");
}

Json Service::delGqOrder() {
  db_.write([&](Data &d) {
    std::vector<Order> kept;
    kept.reserve(d.orders.size());
    for (const Order &o : d.orders) {
      if (o.state == -1) {
        d.prices.erase(priceKey(o.type, o.reallyPrice));
      } else {
        kept.push_back(o);
      }
    }
    d.orders.swap(kept);
  });
  return jSuccessMsg("");
}

Json Service::delLastOrder() {
  int64_t threshold = nowMillis() - 7LL * 86400 * 1000;
  db_.write([&](Data &d) {
    std::vector<Order> kept;
    kept.reserve(d.orders.size());
    for (const Order &o : d.orders) {
      if (o.createDate < threshold) {
        if (o.state == 0)
          d.prices.erase(priceKey(o.type, o.reallyPrice));
      } else {
        kept.push_back(o);
      }
    }
    d.orders.swap(kept);
  });
  return jSuccessMsg("");
}

std::string Service::verifyReturnNotify(const Params &values) {
  std::string key = setting("key");
  if (key.empty()) return "error";

  auto get = [&](const std::string &k) -> std::string {
    auto it = values.find(k);
    return it == values.end() ? "" : it->second;
  };

  std::string outTradeNo = get("out_trade_no");
  if (!outTradeNo.empty()) {
    bool pidOK = false;
    std::string configuredPid = setting("pid");
    if (!configuredPid.empty() && configuredPid == get("pid")) pidOK = true;

    if (!pidOK || !iequals(get("trade_status"), "TRADE_SUCCESS") ||
        !epayVerify(values, get("sign"), key)) {
      return "error";
    }

    Order o;
    bool found = false;
    db_.read([&](const Data &d) {
      if (const Order *p = findOrderByPayId(const_cast<Data &>(d), outTradeNo)) {
        o = *p;
        found = true;
      }
    });
    if (!found || !decimalEquals(get("money"), o.price) ||
        !typeMatches(get("type"), o.type)) {
      return "error";
    }
    return "success";
  }

  std::string payId = get("payId");
  std::string param = get("param");
  std::string type = get("type");
  std::string price = get("price");
  std::string reallyPrice = get("reallyPrice");

  Order o;
  bool found = false;
  db_.read([&](const Data &d) {
    if (const Order *p = findOrderByPayId(const_cast<Data &>(d), payId)) {
      o = *p;
      found = true;
    }
  });

  std::string expected =
      md5Hex(payId + param + type + price + reallyPrice + key);

  bool signOK = !get("sign").empty() && iequals(expected, get("sign"));
  if (!found || payId.empty() || payId != o.payId ||
      !decimalEquals(price, o.price) ||
      !decimalEquals(reallyPrice, o.reallyPrice) ||
      !typeMatches(type, o.type) || !signOK) {
    return "error_sign";
  }
  return "success";
}

} // namespace egopay
