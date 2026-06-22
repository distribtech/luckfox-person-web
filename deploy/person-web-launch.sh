#!/bin/sh
set -eu

BASE_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
APP_DIR="/userdata/person-web"
SNAPSHOT_PATH="/tmp/latest.jpeg"
DETECTED_PATH="/tmp/detected.jpeg"
CONFIG_PATH="$APP_DIR/rkipc-person.ini"
MODEL_PATH="/usr/share/rknn/yolov5s-640-640.rknn"

mkdir -p "$APP_DIR"

killall rkipc 2>/dev/null || true
killall rkipc-rv1103 2>/dev/null || true
killall person_detector 2>/dev/null || true
killall person-webd 2>/dev/null || true

sleep 3

# Start rkipc (RV1103 native build with latest_jpeg_path support)
nohup "$BASE_DIR/rkipc-rv1103" -c "$CONFIG_PATH" -a /oem/usr/share/iqfiles >/dev/null 2>&1 &
echo $! > "$APP_DIR/rkipc.pid"

sleep 3

# Start person detector daemon (YOLOv5 NPU inference + box drawing)
nohup "$BASE_DIR/person_detector" "$MODEL_PATH" "$SNAPSHOT_PATH" "$DETECTED_PATH" 300 >/dev/null 2>&1 &
echo $! > "$APP_DIR/detector.pid"

sleep 1

# Start web server serving the annotated frames
nohup "$BASE_DIR/person-webd" --port 8080 --root "$BASE_DIR/static" --snapshot "$DETECTED_PATH" --interval-ms 300 >/dev/null 2>&1 &
echo $! > "$APP_DIR/web.pid"

echo "Started. Web: http://172.32.0.93:8080"
