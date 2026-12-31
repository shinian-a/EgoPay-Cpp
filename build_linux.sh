#!/usr/bin/env bash
# EgoPay-Cpp Linux 一键编译脚本
# 依赖: cmake ninja g++(或 clang++) 与 vcpkg；vcpkg 不存在时请先:
#   git clone https://github.com/microsoft/vcpkg "$HOME/vcpkg"
# 脚本会自动 bootstrap 并编译全部依赖（openssl/zxing/httplib/nlohmann-json/stb）。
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

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET=x64-linux-release
cmake --build build -j"$(nproc)"

echo "BUILD_OK -> build/egopay"
