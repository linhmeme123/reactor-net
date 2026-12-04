#!/usr/bin/env bash
# Cấu hình và biên dịch dự án vào thư mục build/
# Dùng: ./scripts/build.sh [Debug|Release]
set -euo pipefail
cd "$(dirname "$0")/.."

BUILD_TYPE="${1:-Debug}"
cmake -S . -B build -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
cmake --build build -j"$(nproc 2>/dev/null || echo 2)"
