# EgoPay-Cpp

EgoPay 免签支付系统的 **C++20 重写版**，与 Java Spring Boot 原版（`EgoPay`）功能 1:1 对齐，Go 版（`EgoPay-Go`）同源对齐。

- 轻量单进程 HTTP 服务：cpp-httplib，无 Java 运行时依赖
- 数据存储：单个 JSON 文件（`egopay-data.json`），原子写入
- 二维码识别：ZXing-cpp + stb_image，后台可上传 PNG/JPG/JPEG/GIF/BMP/WebP 收款码自动识别金额
- 前端页面随编译嵌入二进制，单文件分发

## 功能清单（与 Java 原版一致）

| 模块 | 接口 |
| --- | --- |
| 二维码 | `/enQrcode`、`/deQrcode`、`/deQrcode2` |
| 原生下单 | `/createOrder`、`/closeOrder`、`/getOrder`、`/checkOrder` |
| 监控端 | `/appHeart`、`/appPush`、`/getState` |
| 易支付兼容 | `/submit.php`、`/mapi.php`、`/query.php` |
| 回调 | `/returnNotify`、`/pay/notify`、`/pay/return` |
| 管理后台 | `/login`、`/admin/getMenu`、`/admin/saveSetting`、`/admin/getSettings`、`/admin/getOrders`、`/admin/setBd`、`/admin/getPayQrcodes`、`/admin/addPayQrcode`、`/admin/delPayQrcode`、`/admin/getMain`、`/admin/delOrder`、`/admin/delGqOrder`、`/admin/delLastOrder` |
| 静态页面 | 收银台 `payPage/pay.html`、后台 `admin.html`、接口文档 `api.html`、调试页 `payTest.html` |

## 编译与运行

### Windows（MSVC + vcpkg）

前置：Visual Studio（含 C++ 工具集）、CMake、vcpkg（已装 `x64-windows-static-md` 三元组依赖）、Ninja。

- 一键编译：双击 `build.bat` → 产物 `build\egopay.exe`
- 一键启动：双击 `启动服务.bat`（默认端口 8081，参数可直接追加，如 `启动服务.bat -port 9090 -db my.json`）
- 后台默认账号 `admin/admin`，首次启动自动初始化配置

### Linux

```bash
# 前置（Ubuntu/Debian）
sudo apt install -y cmake ninja-build g++ curl zip unzip tar git
git clone https://github.com/microsoft/vcpkg ~/vcpkg

./build_linux.sh   # 一键编译（自动 bootstrap vcpkg 并编译依赖）
./start_linux.sh   # 一键启动（默认 8081）
```

### macOS

```bash
brew install cmake ninja
git clone https://github.com/microsoft/vcpkg ~/vcpkg

./build_macos.sh   # 一键编译（自动适配 Intel / Apple Silicon）
./start_macos.sh   # 一键启动
```

## 跨平台说明

- 源码为标准 C++20，无 Windows 专属依赖（控制台、IP 探测、静态资源嵌入均已做平台适配），同一份源码可在 Windows / Linux / macOS 直接编译
- 依赖全部来自 vcpkg，三个平台使用同一套 `find_package`（httplib、nlohmann_json、OpenSSL、ZXing、Stb），版本行为一致
- 如需交叉编译到其他平台，直接把源码放到目标平台执行对应脚本即可；目标平台需具备 C++20 编译器与 vcpkg

## 启动参数

```
-port 8081       监听端口（默认 8081）
-addr 0.0.0.0:8081  监听地址
-db egopay-data.json  数据文件路径
```

静态页面优先读取运行目录 `web/`（便于修改页面），不存在时回退到嵌入资源，单 exe/单文件即可分发。
