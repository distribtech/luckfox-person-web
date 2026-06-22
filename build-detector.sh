#!/bin/bash
set -e

SDK=/home/mrbloom/luckfox-pico
RKNN_DIR=/home/mrbloom/rknn-toolkit2/rknpu2
TOOLCHAIN=$SDK/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf
CROSS=$TOOLCHAIN/bin/arm-rockchip830-linux-uclibcgnueabihf

DEMO_DIR=$RKNN_DIR/examples/RV1106_RV1103/rknn_yolov5_demo
RKNN_API_PATH=$RKNN_DIR/runtime/Linux/librknn_api
STB_DIR=$RKNN_DIR/examples/3rdparty

SRC_DIR="$(cd "$(dirname "$0")" && pwd)/src/detector"
BUILD_DIR="$(cd "$(dirname "$0")" && pwd)/build_detector"
INSTALL_DIR="$(cd "$(dirname "$0")" && pwd)/deploy"

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

pushd "$BUILD_DIR"
cmake "$SRC_DIR" \
    -DCMAKE_C_COMPILER="${CROSS}-gcc" \
    -DCMAKE_CXX_COMPILER="${CROSS}-g++" \
    -DCMAKE_SYSTEM_NAME=Linux \
    -DCMAKE_BUILD_TYPE=Release \
    -DRKNN_API_PATH="$RKNN_API_PATH" \
    -DSTB_DIR="$STB_DIR" \
    -DDEMO_INCLUDE_DIR="$DEMO_DIR/include" \
    -DDEMO_SRC_DIR="$DEMO_DIR/src" \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_DIR"
make -j$(nproc)
make install
popd

echo ""
echo "Built: $INSTALL_DIR/person_detector"
ls -lh "$INSTALL_DIR/person_detector"
