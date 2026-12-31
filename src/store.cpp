#include "store.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace egopay {

Store::Store(const std::string &path) : path_(path) { load(); }

void Store::load() {
  std::ifstream in(path_, std::ios::binary);
  if (!in) {
    // 全新库：直接落一个初始文件（ID 从 1 开始）。
    persistLocked();
    return;
  }

  std::string content((std::istreambuf_iterator<char>(in)),
                      std::istreambuf_iterator<char>());
  if (content.empty()) return;

  Json j;
  try {
    j = Json::parse(content);
  } catch (const std::exception &e) {
    throw std::runtime_error(std::string("数据文件解析失败: ") + e.what());
  }

  data_.nextOrderId = j.value("nextOrderId", (int64_t)1);
  data_.nextQrcodeId = j.value("nextQrcodeId", (int64_t)1);

  if (j.contains("settings") && j["settings"].is_object()) {
    for (auto it = j["settings"].begin(); it != j["settings"].end(); ++it) {
      if (it.value().is_string()) data_.settings[it.key()] = it.value().get<std::string>();
    }
  }
  if (j.contains("prices") && j["prices"].is_object()) {
    for (auto it = j["prices"].begin(); it != j["prices"].end(); ++it) {
      data_.prices[it.key()] = it.value().get<bool>();
    }
  }
  if (j.contains("orders") && j["orders"].is_array()) {
    for (const auto &jo : j["orders"]) {
      Order o;
      orderFromJson(jo, o);
      data_.orders.push_back(std::move(o));
    }
  }
  if (j.contains("qrcodes") && j["qrcodes"].is_array()) {
    for (const auto &jq : j["qrcodes"]) {
      Qrcode q;
      qrcodeFromJson(jq, q);
      data_.qrcodes.push_back(std::move(q));
    }
  }

  int64_t maxO = 0, maxQ = 0;
  for (const auto &o : data_.orders) maxO = std::max(maxO, o.id);
  for (const auto &q : data_.qrcodes) maxQ = std::max(maxQ, q.id);
  if (data_.nextOrderId <= maxO) data_.nextOrderId = maxO + 1;
  if (data_.nextQrcodeId <= maxQ) data_.nextQrcodeId = maxQ + 1;
}

bool Store::persist() {
  std::unique_lock<std::shared_mutex> lk(mu_);
  return persistLocked();
}

bool Store::persistLocked() {
  Json j = Json::object();
  j["nextOrderId"] = data_.nextOrderId;
  j["nextQrcodeId"] = data_.nextQrcodeId;

  Json settings = Json::object();
  for (const auto &[k, v] : data_.settings) settings[k] = v;
  j["settings"] = settings;

  Json orders = Json::array();
  for (const auto &o : data_.orders) orders.push_back(orderToJson(o));
  j["orders"] = orders;

  Json qrcodes = Json::array();
  for (const auto &q : data_.qrcodes) qrcodes.push_back(qrcodeToJson(q));
  j["qrcodes"] = qrcodes;

  Json prices = Json::object();
  for (const auto &[k, v] : data_.prices) prices[k] = v;
  j["prices"] = prices;

  std::string tmp = path_ + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    std::string body = j.dump(-1, ' ', false, Json::error_handler_t::strict);
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    if (!out) return false;
  }

  std::error_code ec;
  std::filesystem::rename(tmp, path_, ec);
  if (ec) {
    std::filesystem::remove(path_, ec);
    std::filesystem::rename(tmp, path_, ec);
    if (ec) return false;
  }
  return true;
}

// ---------- 查询 ----------

Order *findOrderByPayId(Data &d, const std::string &payId) {
  for (auto &o : d.orders)
    if (o.payId == payId) return &o;
  return nullptr;
}

Order *findOrderByOrderId(Data &d, const std::string &orderId) {
  for (auto &o : d.orders)
    if (o.orderId == orderId) return &o;
  return nullptr;
}

Order *findOrderByPayDate(Data &d, int64_t payDate) {
  for (auto &o : d.orders)
    if (o.payDate == payDate) return &o;
  return nullptr;
}

Order *findOrderById(Data &d, int64_t id) {
  for (auto &o : d.orders)
    if (o.id == id) return &o;
  return nullptr;
}

Order *findPendingByAmount(Data &d, double reallyPrice, int type) {
  for (auto &o : d.orders)
    if (o.state == 0 && o.type == type && o.reallyPrice == reallyPrice) return &o;
  return nullptr;
}

Qrcode *findQrcodeByPriceType(Data &d, double price, int type) {
  for (auto &q : d.qrcodes)
    if (q.type == type && q.price == price) return &q;
  return nullptr;
}

std::vector<Order> sortedOrdersDesc(const Data &d) {
  std::vector<Order> out = d.orders;
  std::stable_sort(out.begin(), out.end(),
                   [](const Order &a, const Order &b) { return a.id > b.id; });
  return out;
}

std::vector<Qrcode> sortedQrcodesDesc(const Data &d) {
  std::vector<Qrcode> out = d.qrcodes;
  std::stable_sort(out.begin(), out.end(),
                   [](const Qrcode &a, const Qrcode &b) { return a.id > b.id; });
  return out;
}

} // namespace egopay
