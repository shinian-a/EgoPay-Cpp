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

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET="$TRIPLET"
cmake --build build -j"$(sysctl -n hw.ncpu)"

echo "BUILD_OK -> build/egopay"
