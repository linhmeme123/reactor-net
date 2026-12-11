#!/usr/bin/env bash
# Build (nếu cần) rồi chạy server (đa luồng + non-blocking)
# Dùng: ./scripts/run_server.sh [port]
set -euo pipefail
cd "$(dirname "$0")/.."

[ -x build/reactor-net ] || ./scripts/build.sh
exec ./build/reactor-net "$@"
