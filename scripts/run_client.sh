#!/usr/bin/env bash
# Build (nếu cần) rồi chạy protocol client
# Dùng: ./scripts/run_client.sh [host] [port]
set -euo pipefail
cd "$(dirname "$0")/.."

[ -x build/protocol_client ] || ./scripts/build.sh
exec ./build/protocol_client "$@"
