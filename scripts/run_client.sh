#!/usr/bin/env bash
# Build (nếu cần) rồi chạy echo client
# Dùng: ./scripts/run_client.sh [host] [port]
set -euo pipefail
cd "$(dirname "$0")/.."

[ -x build/echo_client ] || ./scripts/build.sh
exec ./build/echo_client "$@"
