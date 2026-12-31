#pragma once

#include "types.h"

#include <map>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

namespace egopay {

struct Data {
  int64_t nextOrderId = 1;
  int64_t nextQrcodeId = 1;
  std::map<std::string, std::string> settings;
  std::vector<Order> orders;
  std::vector<Qrcode> qrcodes;
  std::map<std::string, bool> prices;
};

// 线程安全的 JSON 文件存储：一把读写锁 + 临时文件原子替换。
class Store {
public:
  explicit Store(const std::string &path);

  template <class F> auto read(F &&fn) const -> decltype(fn(std::declval<Data &>())) {
    std::shared_lock<std::shared_mutex> lk(mu_);
    return fn(data_);
  }

  // 在写锁内修改并原子落盘；返回 false 表示落盘失败。
  template <class F> bool write(F &&fn) {
    std::unique_lock<std::shared_mutex> lk(mu_);
    fn(data_);
    return persistLocked();
  }

  bool persist();

private:
  void load();
  bool persistLocked();

  std::string path_;
  Data data_;
  mutable std::shared_mutex mu_;
};

// ---------- 持锁纯查询 ----------
Order *findOrderByPayId(Data &d, const std::string &payId);
Order *findOrderByOrderId(Data &d, const std::string &orderId);
Order *findOrderByPayDate(Data &d, int64_t payDate);
Order *findOrderById(Data &d, int64_t id);
Order *findPendingByAmount(Data &d, double reallyPrice, int type);
Qrcode *findQrcodeByPriceType(Data &d, double price, int type);

std::vector<Order> sortedOrdersDesc(const Data &d);
std::vector<Qrcode> sortedQrcodesDesc(const Data &d);

} // namespace egopay
