#!/usr/bin/env bash
# Kiểm thử tích hợp cho Milestone 1 (blocking echo server).
# Dùng: ./tests/test_echo.sh [build_dir] [port]
set -uo pipefail
cd "$(dirname "$0")/.."

BUILD_DIR="${1:-build}"
PORT="${2:-9100}"
SERVER="$BUILD_DIR/reactor-net-raw-echo"
CLIENT="$BUILD_DIR/echo_client"
TMP="$(mktemp -d)"
PASS=0; FAIL=0; SERVER_PID=""

cleanup() {
    [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null
    jobs -p | xargs -r kill 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT

ok()   { echo "  PASS  $1"; PASS=$((PASS + 1)); }
fail() { echo "  FAIL  $1"; FAIL=$((FAIL + 1)); }

start_server() {
    "$SERVER" "$PORT" >"$TMP/server.log" 2>&1 &
    SERVER_PID=$!
    for _ in $(seq 50); do            # chờ tối đa 5 giây cho tới khi LISTEN
        nc -z 127.0.0.1 "$PORT" 2>/dev/null && return 0
        sleep 0.1
    done
    echo "Server did not start"; cat "$TMP/server.log"; exit 1
}

stop_server() {
    kill -INT "$SERVER_PID"; wait "$SERVER_PID"; local rc=$?
    SERVER_PID=""; return $rc
}

[ -x "$SERVER" ] && [ -x "$CLIENT" ] || { echo "Build first: ./scripts/build.sh"; exit 1; }
echo "Testing $SERVER on port $PORT"
start_server

# 1. Echo bằng netcat
out=$(printf 'hello reactor\n' | nc -N 127.0.0.1 "$PORT")
[ "$out" = "hello reactor" ] && ok "nc echo" || fail "nc echo (got '$out')"

# 2. Echo bằng client tự viết, nhiều dòng
out=$(printf 'line 1\nline 2\nline 3\n' | "$CLIENT" 127.0.0.1 "$PORT" 2>/dev/null)
[ "$out" = $'line 1\nline 2\nline 3' ] && ok "echo_client multi-line" || fail "echo_client multi-line"

# 3. Dữ liệu lớn (8 MiB): buộc send/recv xử lý từng phần (partial I/O)
head -c $((8 * 1024 * 1024)) /dev/urandom >"$TMP/big.in"
nc -N 127.0.0.1 "$PORT" <"$TMP/big.in" >"$TMP/big.out"
if cmp -s "$TMP/big.in" "$TMP/big.out"; then ok "8 MiB binary echo is byte-exact"
else fail "8 MiB echo ($(wc -c <"$TMP/big.out") bytes back)"; fi

# 4. Hạn chế của blocking server: client B phải chờ client A
mkfifo "$TMP/a.in"
nc -N 127.0.0.1 "$PORT" <"$TMP/a.in" >"$TMP/a.out" &   # A kết nối và giữ kết nối
A_PID=$!
exec 3>"$TMP/a.in"                                   # giữ fifo mở => A không gửi FIN
printf 'A\n' >&3
sleep 0.5
printf 'B\n' | nc -N 127.0.0.1 "$PORT" >"$TMP/b.out" 3>&- &
B_PID=$!
sleep 1.5
if [ ! -s "$TMP/b.out" ]; then ok "client B gets no reply while A is connected"
else fail "client B was served while A was connected"; fi
exec 3>&-                                            # đóng A => server accept B
wait "$A_PID" "$B_PID"
[ "$(cat "$TMP/b.out")" = "B" ] && ok "client B served after A disconnects" \
                                || fail "client B after A (got '$(cat "$TMP/b.out")')"
[ "$(cat "$TMP/a.out")" = "A" ] && ok "client A echo" || fail "client A echo"

# 5. Ctrl+C khi đang có client: server đóng kết nối TRƯỚC
#    => phía server rơi vào TIME_WAIT trên cổng $PORT
mkfifo "$TMP/c.in"
nc 127.0.0.1 "$PORT" <"$TMP/c.in" >/dev/null &
C_PID=$!
exec 4>"$TMP/c.in"
sleep 0.5
stop_server && ok "SIGINT with a connected client -> clean exit (status 0)" \
            || fail "SIGINT exit status"
exec 4>&-
wait "$C_PID" 2>/dev/null

# 6. SO_REUSEADDR: khởi động lại ngay, dù cổng còn kết nối TIME_WAIT
if command -v ss >/dev/null; then
    ss -tan state time-wait "( sport = :$PORT )" | grep -q ":$PORT" \
        && echo "        (server-side TIME_WAIT on :$PORT present)"
fi
start_server && ok "immediate restart on the same port (no EADDRINUSE)"
stop_server >/dev/null

echo "Result: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
