// Person detector daemon: watches input JPEG, runs YOLOv5 NPU inference,
// draws bounding boxes, writes output JPEG for the web server to serve.

#include "rknn_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <signal.h>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb/stb_image_resize.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

#include "postprocess.h"

#define MODEL_WIDTH  640
#define MODEL_HEIGHT 640

static volatile int g_running = 1;

static void sig_handler(int sig) { g_running = 0; }

static int64_t now_ms() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static void draw_rect(unsigned char *img, int img_w, int img_h, int channels,
                      int x1, int y1, int x2, int y2, int thickness,
                      unsigned char r, unsigned char g, unsigned char b) {
    x1 = x1 < 0 ? 0 : x1;
    y1 = y1 < 0 ? 0 : y1;
    x2 = x2 >= img_w ? img_w - 1 : x2;
    y2 = y2 >= img_h ? img_h - 1 : y2;

    for (int t = 0; t < thickness; t++) {
        // top & bottom
        for (int x = x1; x <= x2; x++) {
            int row_t = y1 + t, row_b = y2 - t;
            if (row_t < img_h && x < img_w) {
                unsigned char *p = img + (row_t * img_w + x) * channels;
                p[0] = r; p[1] = g; p[2] = b;
            }
            if (row_b >= 0 && x < img_w) {
                unsigned char *p = img + (row_b * img_w + x) * channels;
                p[0] = r; p[1] = g; p[2] = b;
            }
        }
        // left & right
        for (int y = y1; y <= y2; y++) {
            int col_l = x1 + t, col_r = x2 - t;
            if (col_l < img_w && y < img_h) {
                unsigned char *p = img + (y * img_w + col_l) * channels;
                p[0] = r; p[1] = g; p[2] = b;
            }
            if (col_r >= 0 && y < img_h) {
                unsigned char *p = img + (y * img_w + col_r) * channels;
                p[0] = r; p[1] = g; p[2] = b;
            }
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <model.rknn> <input.jpeg> <output.jpeg> [interval_ms]\n", argv[0]);
        return 1;
    }
    const char *model_path  = argv[1];
    const char *input_path  = argv[2];
    const char *output_path = argv[3];
    int interval_ms = (argc > 4) ? atoi(argv[4]) : 200;

    signal(SIGINT,  sig_handler);
    signal(SIGTERM, sig_handler);

    // Init RKNN context once
    rknn_context ctx = 0;
    int ret = rknn_init(&ctx, (void*)model_path, 0, 0, NULL);
    if (ret < 0) {
        fprintf(stderr, "rknn_init failed: %d\n", ret);
        return 1;
    }

    rknn_input_output_num io_num;
    ret = rknn_query(ctx, RKNN_QUERY_IN_OUT_NUM, &io_num, sizeof(io_num));
    if (ret != RKNN_SUCC || io_num.n_input < 1 || io_num.n_output < 3) {
        fprintf(stderr, "Unexpected model I/O: %u in, %u out\n", io_num.n_input, io_num.n_output);
        rknn_destroy(ctx);
        return 1;
    }

    rknn_tensor_attr input_attr;
    memset(&input_attr, 0, sizeof(input_attr));
    input_attr.index = 0;
    rknn_query(ctx, RKNN_QUERY_INPUT_ATTR, &input_attr, sizeof(input_attr));

    rknn_tensor_attr output_attrs[3];
    memset(output_attrs, 0, sizeof(output_attrs));
    for (int i = 0; i < 3; i++) {
        output_attrs[i].index = i;
        rknn_query(ctx, RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR, &output_attrs[i], sizeof(rknn_tensor_attr));
    }

    // Allocate zero-copy input/output buffers
    input_attr.type = RKNN_TENSOR_UINT8;
    input_attr.fmt  = RKNN_TENSOR_NHWC;
    rknn_tensor_mem *input_mem = rknn_create_mem(ctx, input_attr.size_with_stride);
    rknn_tensor_mem *output_mems[3];
    for (int i = 0; i < 3; i++)
        output_mems[i] = rknn_create_mem(ctx, output_attrs[i].size_with_stride);

    rknn_set_io_mem(ctx, input_mem, &input_attr);
    for (int i = 0; i < 3; i++)
        rknn_set_io_mem(ctx, output_mems[i], &output_attrs[i]);

    fprintf(stderr, "person_detector: model loaded, watching %s\n", input_path);

    struct stat last_stat;
    memset(&last_stat, 0, sizeof(last_stat));

    unsigned char *resized = (unsigned char*)malloc(MODEL_WIDTH * MODEL_HEIGHT * 3);
    if (!resized) { rknn_destroy(ctx); return 1; }

    while (g_running) {
        int64_t t0 = now_ms();

        struct stat st;
        if (stat(input_path, &st) != 0 || st.st_size < 100) {
            usleep(interval_ms * 1000);
            continue;
        }
        // Skip if file hasn't changed
        if (st.st_mtime == last_stat.st_mtime && st.st_size == last_stat.st_size) {
            usleep(interval_ms * 1000);
            continue;
        }
        last_stat = st;

        // Load JPEG
        int img_w = 0, img_h = 0, img_c = 0;
        unsigned char *img = stbi_load(input_path, &img_w, &img_h, &img_c, 3);
        if (!img) {
            usleep(interval_ms * 1000);
            continue;
        }

        // Resize to model input
        stbir_resize_uint8(img, img_w, img_h, 0, resized, MODEL_WIDTH, MODEL_HEIGHT, 0, 3);

        // Copy to RKNN input (handle stride)
        int in_w  = input_attr.dims[2];
        int stride = input_attr.w_stride;
        if (in_w == stride) {
            memcpy(input_mem->virt_addr, resized, MODEL_WIDTH * MODEL_HEIGHT * 3);
        } else {
            uint8_t *src = resized;
            uint8_t *dst = (uint8_t*)input_mem->virt_addr;
            for (int h = 0; h < MODEL_HEIGHT; h++) {
                memcpy(dst, src, MODEL_WIDTH * 3);
                src += MODEL_WIDTH * 3;
                dst += stride * 3;
            }
        }

        // Run inference
        ret = rknn_run(ctx, NULL);
        if (ret < 0) {
            stbi_image_free(img);
            usleep(interval_ms * 1000);
            continue;
        }

        // Post-process
        float scale_w = (float)MODEL_WIDTH  / img_w;
        float scale_h = (float)MODEL_HEIGHT / img_h;
        std::vector<float> out_scales;
        std::vector<int32_t> out_zps;
        for (int i = 0; i < 3; i++) {
            out_scales.push_back(output_attrs[i].scale);
            out_zps.push_back(output_attrs[i].zp);
        }
        detect_result_group_t dets;
        post_process((int8_t*)output_mems[0]->virt_addr,
                     (int8_t*)output_mems[1]->virt_addr,
                     (int8_t*)output_mems[2]->virt_addr,
                     MODEL_HEIGHT, MODEL_WIDTH,
                     BOX_THRESH, NMS_THRESH,
                     scale_w, scale_h,
                     out_zps, out_scales, &dets);

        // Draw bounding boxes (persons only, class 0)
        for (int i = 0; i < dets.count; i++) {
            detect_result_t *d = &dets.results[i];
            if (strcmp(d->name, "person") != 0) continue;
            draw_rect(img, img_w, img_h, 3,
                      d->box.left, d->box.top, d->box.right, d->box.bottom,
                      3, 255, 0, 0); // red, 3px thick
        }

        // Write output JPEG atomically
        char tmp_out[512];
        snprintf(tmp_out, sizeof(tmp_out), "%s.tmp", output_path);
        stbi_write_jpg(tmp_out, img_w, img_h, 3, img, 85);
        rename(tmp_out, output_path);

        stbi_image_free(img);

        int64_t elapsed = now_ms() - t0;
        if (elapsed < interval_ms)
            usleep((interval_ms - elapsed) * 1000);
    }

    free(resized);
    for (int i = 0; i < 3; i++) rknn_destroy_mem(ctx, output_mems[i]);
    rknn_destroy_mem(ctx, input_mem);
    rknn_destroy(ctx);
    return 0;
}
