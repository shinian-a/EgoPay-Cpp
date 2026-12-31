#!/usr/bin/env bash
# EgoPay-Cpp macOS 一键编译脚本（自动适配 Intel / Apple Silicon）
# 依赖: cmake ninja clang 与 vcpkg；vcpkg 不存在时请先:
#   git clone https://github.com/microsoft/vcpkg "$HOME/vcpkg"
set -e
cd "$(dirname "$0")"

VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"
if [ ! -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" ]; then
  echo "[错误] 未找到 vcpkg，请先安装:"
  echo "  git clone https://github.com/microsoft/vcpkg \"$VCPKG_ROOT\""
  exit 1
fi
if [ ! -x "$VCPKG_ROOT/vcpkg" ]; then
  echo "[提示] vcpkg 未初始化，正在 bootstrap..."
  (cd "$VCPKG_ROOT" && ./bootstrap-vcpkg.sh)
fi

ARCH="$(uname -m)"
if [ "$ARCH" = "arm64" ]; then
  TRIPLET=arm64-osx-release
else
  TRIPLET=x64-osx-release
fi

echo "[1/3] 安装/更新依赖（首次需从源码编译，请耐心等待）..."
"$VCPKG_ROOT/vcpkg" install cpp-httplib[openssl] nlohmann-json openssl nu-book-zxing-cpp stb --triplet "$TRIPLET"

echo "[2/3] CMake 配置..."
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET="$TRIPLET"
echo "[3/3] 编译中..."
cmake --build build -j"$(sysctl -n hw.ncpu)"

echo "BUILD_OK -> build/egopay"
