#!/bin/bash
set -e

SDK=/home/mrbloom/luckfox-pico
TOOLCHAIN=$SDK/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf
CROSS=$TOOLCHAIN/bin/arm-rockchip830-linux-uclibcgnueabihf
SYSROOT=$TOOLCHAIN/arm-rockchip830-linux-uclibcgnueabihf/sysroot

MEDIA_INC=$SDK/output/out/media_out/include
MEDIA_LIB=$SDK/output/out/media_out/lib
APP_OUT=$SDK/project/app/out

RKIPC_SRC=$SDK/project/app/rkipc/rkipc
BUILD_DIR=$SDK/project/app/rkipc/build_rv1103
INSTALL_DIR=$SDK/project/app/rkipc/out_rv1103

CFLAGS="\
 -I$MEDIA_INC \
 -I$MEDIA_INC/libdrm \
 -I$MEDIA_INC/rkaiq \
 -I$MEDIA_INC/rkaiq/uAPI \
 -I$MEDIA_INC/rkaiq/uAPI2 \
 -I$MEDIA_INC/rkaiq/algos \
 -I$MEDIA_INC/rkaiq/common \
 -I$MEDIA_INC/rkaiq/xcore \
 -I$MEDIA_INC/rkaiq/iq_parser \
 -I$MEDIA_INC/rkaiq/iq_parser_v2 \
 -I$APP_OUT/include \
 -I$APP_OUT/include/freetype2 \
 -L$MEDIA_LIB \
 -L$APP_OUT/lib \
 -D_LARGEFILE_SOURCE -D_LARGEFILE64_SOURCE -D_FILE_OFFSET_BITS=64 \
 -Wl,-rpath-link,$MEDIA_LIB:$SDK/output/out/media_out/root/usr/lib:$APP_OUT/lib"

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR" "$INSTALL_DIR"

pushd "$BUILD_DIR"
cmake "$RKIPC_SRC" \
    -DCMAKE_C_COMPILER="${CROSS}-gcc" \
    -DCMAKE_CXX_COMPILER="${CROSS}-g++" \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_DIR" \
    -DCMAKE_SYSTEM_NAME=Linux \
    -DCMAKE_BUILD_TYPE=Release \
    -DCOMPILE_FOR_RV1103_IPC=ON \
    -DRKIPC_CROSS_COMPILE="arm-rockchip830-linux-uclibcgnueabihf" \
    -DCMAKE_SYSROOT="$SYSROOT" \
    -DCMAKE_FIND_ROOT_PATH="$INSTALL_DIR;$APP_OUT;$SYSROOT" \
    -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
    -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
    -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
    -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
    -DCMAKE_NO_SYSTEM_FROM_IMPORTED=ON \
    -DCMAKE_C_FLAGS="$CFLAGS" \
    -DCMAKE_CXX_FLAGS="$CFLAGS"
make -j$(nproc)
make install
popd

echo ""
echo "Build complete. Binary at: $INSTALL_DIR/bin/rkipc"
ls -lh "$INSTALL_DIR/bin/rkipc"
