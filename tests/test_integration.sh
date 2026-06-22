#!/bin/sh
set -eu

BIN="${1:?missing binary path}"
ROOT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
TMP_DIR="$(mktemp -d)"
PORT=$((18080 + ($$ % 1000)))
SERVER_PID=""

cleanup() {
  if [ -n "$SERVER_PID" ]; then
    kill "$SERVER_PID" 2>/dev/null || true
  fi
  rm -rf "$TMP_DIR"
}
trap cleanup EXIT INT TERM

base64 -d "$ROOT_DIR/tests/fixtures/latest.jpeg.base64" > "$TMP_DIR/latest.jpeg"

"$BIN" \
  --port "$PORT" \
  --root "$ROOT_DIR/static" \
  --snapshot "$TMP_DIR/latest.jpeg" \
  --interval-ms 100 \
  >"$TMP_DIR/server.log" 2>&1 &
SERVER_PID=$!
sleep 1

curl -fsS "http://127.0.0.1:$PORT/healthz" > "$TMP_DIR/healthz.txt"
grep -q '^ok$' "$TMP_DIR/healthz.txt"

curl -fsS "http://127.0.0.1:$PORT/" > "$TMP_DIR/index.html"
grep -q 'Luckfox Person Stream' "$TMP_DIR/index.html"

curl -fsS "http://127.0.0.1:$PORT/latest.jpeg" > "$TMP_DIR/out.jpeg"
cmp "$TMP_DIR/latest.jpeg" "$TMP_DIR/out.jpeg"

set +e
curl -fsS -D "$TMP_DIR/stream.headers" -o /dev/null --max-time 1 "http://127.0.0.1:$PORT/stream.mjpg"
STREAM_STATUS=$?
set -e
[ "$STREAM_STATUS" -eq 0 ] || [ "$STREAM_STATUS" -eq 28 ]
grep -q 'multipart/x-mixed-replace' "$TMP_DIR/stream.headers"
