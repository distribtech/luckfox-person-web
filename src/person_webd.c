#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define BACKLOG 16
#define READ_BUF 4096
#define WRITE_BUF 8192

typedef struct {
    char snapshot_path[256];
    char root_dir[256];
    int port;
    int interval_ms;
} server_config_t;

typedef struct {
    int fd;
    server_config_t config;
} client_ctx_t;

static volatile sig_atomic_t g_running = 1;

static void on_signal(int signo) {
    (void)signo;
    g_running = 0;
}

static const char *guess_content_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) {
        return "application/octet-stream";
    }
    if (strcmp(ext, ".html") == 0) {
        return "text/html; charset=utf-8";
    }
    if (strcmp(ext, ".jpeg") == 0 || strcmp(ext, ".jpg") == 0) {
        return "image/jpeg";
    }
    if (strcmp(ext, ".css") == 0) {
        return "text/css; charset=utf-8";
    }
    if (strcmp(ext, ".js") == 0) {
        return "application/javascript; charset=utf-8";
    }
    return "application/octet-stream";
}

static int send_all(int fd, const void *buf, size_t len) {
    const char *ptr = (const char *)buf;
    while (len > 0) {
        ssize_t written = send(fd, ptr, len, 0);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        ptr += written;
        len -= (size_t)written;
    }
    return 0;
}

static int send_response_header(int fd, int status_code, const char *status_text,
                                const char *content_type, size_t content_length,
                                const char *extra_headers) {
    char header[WRITE_BUF];
    int count = snprintf(header, sizeof(header),
                         "HTTP/1.1 %d %s\r\n"
                         "Connection: close\r\n"
                         "Cache-Control: no-store\r\n"
                         "Content-Type: %s\r\n"
                         "Content-Length: %zu\r\n"
                         "%s"
                         "\r\n",
                         status_code, status_text, content_type, content_length,
                         extra_headers ? extra_headers : "");
    if (count < 0 || (size_t)count >= sizeof(header)) {
        return -1;
    }
    return send_all(fd, header, (size_t)count);
}

static int read_file(const char *path, unsigned char **data_out, size_t *size_out,
                     struct stat *st_out) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }
    unsigned char *data = (unsigned char *)malloc((size_t)st.st_size);
    if (!data) {
        fclose(fp);
        return -1;
    }
    if (fread(data, 1, (size_t)st.st_size, fp) != (size_t)st.st_size) {
        free(data);
        fclose(fp);
        return -1;
    }
    fclose(fp);
    *data_out = data;
    *size_out = (size_t)st.st_size;
    if (st_out) {
        *st_out = st;
    }
    return 0;
}

static void send_simple_text(int fd, int status_code, const char *status_text,
                             const char *body) {
    size_t len = strlen(body);
    if (send_response_header(fd, status_code, status_text, "text/plain; charset=utf-8", len,
                             NULL) == 0) {
        send_all(fd, body, len);
    }
}

static void serve_file(int fd, const char *path) {
    unsigned char *data = NULL;
    size_t size = 0;
    if (read_file(path, &data, &size, NULL) != 0) {
        send_simple_text(fd, 404, "Not Found", "not found\n");
        return;
    }
    if (send_response_header(fd, 200, "OK", guess_content_type(path), size, NULL) == 0) {
        send_all(fd, data, size);
    }
    free(data);
}

static void serve_stream(int fd, const server_config_t *config) {
    static const char *stream_header =
        "HTTP/1.1 200 OK\r\n"
        "Connection: close\r\n"
        "Cache-Control: no-store\r\n"
        "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
        "\r\n";
    if (send_all(fd, stream_header, strlen(stream_header)) != 0) {
        return;
    }

    time_t last_mtime = 0;
    off_t last_size = 0;
    while (g_running) {
        unsigned char *data = NULL;
        size_t size = 0;
        struct stat st;
        if (read_file(config->snapshot_path, &data, &size, &st) == 0) {
            if (st.st_mtime != last_mtime || st.st_size != last_size) {
                char part_header[256];
                int header_len = snprintf(part_header, sizeof(part_header),
                                          "--frame\r\n"
                                          "Content-Type: image/jpeg\r\n"
                                          "Content-Length: %zu\r\n"
                                          "\r\n",
                                          size);
                if (header_len < 0 || (size_t)header_len >= sizeof(part_header) ||
                    send_all(fd, part_header, (size_t)header_len) != 0 ||
                    send_all(fd, data, size) != 0 || send_all(fd, "\r\n", 2) != 0) {
                    free(data);
                    return;
                }
                last_mtime = st.st_mtime;
                last_size = st.st_size;
            }
            free(data);
        }

        struct timespec ts;
        ts.tv_sec = config->interval_ms / 1000;
        ts.tv_nsec = (long)(config->interval_ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
    }
}

static void parse_request_path(const char *request, char *path_out, size_t path_out_len) {
    const char *method_end = strchr(request, ' ');
    if (!method_end) {
        snprintf(path_out, path_out_len, "/");
        return;
    }
    const char *path_start = method_end + 1;
    const char *path_end = strchr(path_start, ' ');
    size_t len = path_end ? (size_t)(path_end - path_start) : strlen(path_start);
    if (len == 0 || len >= path_out_len) {
        snprintf(path_out, path_out_len, "/");
        return;
    }
    memcpy(path_out, path_start, len);
    path_out[len] = '\0';
}

static void *client_thread(void *arg) {
    client_ctx_t *ctx = (client_ctx_t *)arg;
    char request[READ_BUF];
    ssize_t got = recv(ctx->fd, request, sizeof(request) - 1, 0);
    if (got <= 0) {
        close(ctx->fd);
        free(ctx);
        return NULL;
    }
    request[got] = '\0';

    char path[256];
    parse_request_path(request, path, sizeof(path));

    if (strcmp(path, "/healthz") == 0) {
        send_simple_text(ctx->fd, 200, "OK", "ok\n");
    } else if (strcmp(path, "/stream.mjpg") == 0) {
        serve_stream(ctx->fd, &ctx->config);
    } else if (strcmp(path, "/latest.jpeg") == 0 || strcmp(path, "/snapshot/latest.jpeg") == 0) {
        serve_file(ctx->fd, ctx->config.snapshot_path);
    } else if (strcmp(path, "/") == 0) {
        char file_path[512];
        snprintf(file_path, sizeof(file_path), "%s/index.html", ctx->config.root_dir);
        serve_file(ctx->fd, file_path);
    } else {
        send_simple_text(ctx->fd, 404, "Not Found", "not found\n");
    }

    close(ctx->fd);
    free(ctx);
    return NULL;
}

static void usage(const char *argv0) {
    fprintf(stderr,
            "Usage: %s [--port PORT] [--root DIR] [--snapshot FILE] [--interval-ms MS]\n",
            argv0);
}

int main(int argc, char **argv) {
    server_config_t config;
    int server_fd;
    int opt;
    struct sockaddr_in addr;

    memset(&config, 0, sizeof(config));
    config.port = 8080;
    config.interval_ms = 250;
    snprintf(config.root_dir, sizeof(config.root_dir), "./static");
    snprintf(config.snapshot_path, sizeof(config.snapshot_path), "/userdata/person-web/latest.jpeg");

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            config.port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--root") == 0 && i + 1 < argc) {
            snprintf(config.root_dir, sizeof(config.root_dir), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--snapshot") == 0 && i + 1 < argc) {
            snprintf(config.snapshot_path, sizeof(config.snapshot_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--interval-ms") == 0 && i + 1 < argc) {
            config.interval_ms = atoi(argv[++i]);
        } else {
            usage(argv[0]);
            return 1;
        }
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return 1;
    }

    opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) != 0) {
        perror("setsockopt");
        close(server_fd);
        return 1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)config.port);
    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        perror("bind");
        close(server_fd);
        return 1;
    }
    if (listen(server_fd, BACKLOG) != 0) {
        perror("listen");
        close(server_fd);
        return 1;
    }

    while (g_running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            break;
        }

        client_ctx_t *ctx = (client_ctx_t *)calloc(1, sizeof(*ctx));
        pthread_t tid;
        if (!ctx) {
            close(client_fd);
            continue;
        }
        ctx->fd = client_fd;
        ctx->config = config;
        if (pthread_create(&tid, NULL, client_thread, ctx) != 0) {
            close(client_fd);
            free(ctx);
            continue;
        }
        pthread_detach(tid);
    }

    close(server_fd);
    return 0;
}
