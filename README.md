# luckfox-person-web

Person detection pipeline for the **Luckfox Pico Mini** (RV1103 chip). Captures frames from the onboard camera, runs YOLOv5s inference on the NPU, draws bounding boxes around detected persons, and streams annotated frames over HTTP.

## Architecture

```
rkipc-rv1103          person_detector         person-webd
(camera capture)  →   (YOLOv5s / RKNN NPU) → (MJPEG HTTP server)
/tmp/latest.jpeg      /tmp/detected.jpeg      :8080
```

| Component | Source | Description |
|---|---|---|
| `rkipc-rv1103` | upstream rkipc | Camera ISP daemon, writes JPEG snapshots |
| `person_detector` | `src/detector/` | Watches input JPEG, runs NPU inference, draws boxes, writes output JPEG |
| `person-webd` | `src/person_webd.c` | Minimal HTTP server serving MJPEG stream and static UI |

## Web endpoints

| Path | Description |
|---|---|
| `/` | Live stream viewer (HTML page) |
| `/stream.mjpg` | MJPEG stream with person bounding boxes |
| `/latest.jpeg` | Current annotated snapshot |
| `/healthz` | Health check (`ok`) |

## Deploy (pre-built binaries)

The `deploy/` directory contains pre-built ARM binaries ready to copy to the board.

**Copy to board:**
```sh
scp -r deploy/ root@172.32.0.93:/userdata/person-web/
```

**Start:**
```sh
/userdata/person-web/person-web-launch.sh
```

**Stop:**
```sh
/userdata/person-web/person-web-stop.sh
```

The web UI is available at `http://172.32.0.93:8080` after launch.

The YOLOv5s model must be present at `/usr/share/rknn/yolov5s-640-640.rknn` on the board.

## Build from source

### Prerequisites

- [Luckfox Pico SDK](https://github.com/LuckfoxTECH/luckfox-pico) cloned to `~/luckfox-pico`
- [rknn-toolkit2](https://github.com/airockchip/rknn-toolkit2) cloned to `~/rknn-toolkit2`
- Toolchain: `arm-rockchip830-linux-uclibcgnueabihf` (included in the SDK)

### person-webd (web server)

```sh
# Native build (for testing)
make native

# Cross-compile for ARM
CROSS_COMPILE=arm-rockchip830-linux-uclibcgnueabihf- make cross
```

### person_detector (NPU inference daemon)

```sh
./build-detector.sh
# Output: deploy/person_detector
```

### rkipc-rv1103 (camera daemon)

```sh
./build-rkipc-rv1103.sh
# Output: in SDK build tree
```

## Test

Runs the web server natively and checks all HTTP endpoints:

```sh
make test
```

## How it works

1. `rkipc-rv1103` runs the camera ISP pipeline and writes JPEG snapshots to `/tmp/latest.jpeg` at ~10 fps.
2. `person_detector` polls the snapshot file for changes, resizes each frame to 640×640, runs YOLOv5s on the RV1103 NPU via RKNN, filters detections to class `person`, draws red bounding boxes on the original-resolution image, and writes the result atomically to `/tmp/detected.jpeg`.
3. `person-webd` polls the annotated JPEG for changes and pushes new frames to connected clients as a `multipart/x-mixed-replace` MJPEG stream.
