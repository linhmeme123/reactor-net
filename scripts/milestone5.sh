#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"
MODE="${1:-standard}"
if (( $# )); then shift; fi
BUILD="$ROOT/build-release"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"
if [[ "$MODE" == compare ]]; then
    command -v python3 >/dev/null || { echo "python3 required" >&2; exit 1; }
    exec python3 benchmark/compare_results.py "$@"
fi
if [[ "$MODE" == report ]]; then
    command -v python3 >/dev/null || { echo "python3 required" >&2; exit 1; }
    if (( $# == 0 )); then
        echo "Usage: $0 report benchmark/results/<run-directory>" >&2
        exit 1
    fi
    exec python3 benchmark/plot_results.py "$@"
fi
[[ "$(uname -s)" == Linux ]] || {
    echo "Linux required. On macOS: docker compose up -d --build; docker compose exec dev bash" >&2
    exit 1
}
for tool in cmake ctest python3 c++ git; do
    command -v "$tool" >/dev/null || { echo "Missing prerequisite: $tool" >&2; exit 1; }
done
build_release() {
    cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DREACTORNET_SANITIZER=
    cmake --build "$BUILD" --parallel "$JOBS"
}
run_tests() {
    # CMake 3.16 compatible: run ctest in the build directory.
    (cd "$1"; ctest --output-on-failure "${@:2}")
}
case "$MODE" in
    build) build_release ;;
    test) build_release; run_tests "$BUILD" ;;
    reliability) build_release; run_tests "$BUILD" -R 'reactor_(integration|reliability)|connection_protocol|thread_pool|completion_queue|baseline|benchmark_client|benchmark_pipeline' ;;
    smoke|standard|extended)
        build_release
        if [[ "$MODE" == smoke ]]; then run_tests "$BUILD"; fi
        exec python3 benchmark/run_benchmarks.py "$MODE" --build "$BUILD" "$@"
        ;;
    sanitizers)
        status=0
        mkdir -p benchmark/validation
        for san in address undefined thread; do
            dir="$ROOT/build-$san"
            log="benchmark/validation/$san.log"
            echo "Running $san (log: $log)"
            if (set -e; cmake -S . -B "$dir" -DCMAKE_BUILD_TYPE=Debug -DREACTORNET_SANITIZER="$san" &&
                cmake --build "$dir" --parallel "$JOBS" &&
                run_tests "$dir") >"$log" 2>&1; then
                echo "$san PASS"
            else
                echo "$san FAILED/BLOCKED: inspect $log" >&2
                status=1
            fi
        done
        exit "$status"
        ;;
    *) echo "Usage: $0 build|test|smoke|standard|extended|reliability|sanitizers|report|compare [args]" >&2; exit 2 ;;
esac
