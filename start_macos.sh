#!/usr/bin/env bash
# EgoPay-Cpp macOS 一键启动脚本（默认 8081 端口，数据文件 egopay-data.json）
cd "$(dirname "$0")"
if [ ! -x build/egopay ]; then
  echo "[错误] 未找到 build/egopay，请先运行 ./build_macos.sh"
  exit 1
fi
exec ./build/egopay "$@"
