// SPDX-License-Identifier: MIT
// SlimProto player adapter for the ZX300A.  It receives an encoded stream
// from LMS, writes it to a growing file on /contents, and hands that file to
// the stock Sony PlayerService bridge as a local HTTP URL.  It never decodes
// audio and does not own the bridge or PlayerService.
#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <thread>
#include <vector>

static const char *BRIDGE_SOCKET = "/tmp/zx300-walkman-player.sock";
static const char *STATUS_PATH = "/tmp/lms-player.status";
static const char *LOG_PATH = "/tmp/lms-player.log";
static const char *STREAM_DIR = "/contents/.zx300a/lms";
static const char *PLAYER_NAME = "ZX300A-LMS";

static const uint8_t kMac[6] = {0x02, 0x08, 0x22, 0x94, 0xc9, 0xfc};
static std::string g_lms_host = "192.168.1.186";
static int g_lms_port = 3483;
static struct in_addr g_lms_addr {};
static int g_lms_fd = -1;
static int g_http_fd = -1;
static int g_file_fd = -1;
static volatile sig_atomic_t g_stop = 0;

static char g_stream_file[700] = "";
static std::string g_prev_file;
static unsigned long long g_stream_total = 0;
static unsigned long long g_received = 0;
static unsigned long long g_need = 0;
static char g_stream_type[32] = "audio/flac";
static int g_http_port = 0;
static std::string g_http_headers;
static bool g_http_headers_done = false;
static bool g_eof = false;
static bool g_ready = false;
static bool g_bridge_active = false;
static bool g_paused = false;
static bool g_sent_stmd = false;
static uint64_t g_eof_ms = 0;
static uint64_t g_track_start_ms = 0;
static uint64_t g_last_heartbeat = 0;
static uint32_t g_server_ts_raw = 0;
static std::vector<uint8_t> g_lms_rx;

static std::string g_status_state = "waiting";
static std::string g_status_detail = "waiting for LMS";
static std::string g_status_title = "";

static void logf_(const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    FILE *f = fopen(LOG_PATH, "a");
    if (!f) return;
    time_t t = time(nullptr);
    struct tm tm {};
    localtime_r(&t, &tm);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", tm.tm_year + 1900,
            tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    fputs(msg, f);
    fputc('\n', f);
    fclose(f);
}

static void set_status(const std::string &state, const std::string &detail) {
    if (state == g_status_state && detail == g_status_detail) return;
    g_status_state = state;
    g_status_detail = detail;
    const char *tmp = "/tmp/lms-player.status.tmp";
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "state=%s\nplayer=%s\nserver=%s:%d\ndetail=%s\n",
            g_status_state.c_str(), PLAYER_NAME, g_lms_host.c_str(), g_lms_port,
            g_status_detail.c_str());
    fclose(f);
    chmod(tmp, 0644);
    rename(tmp, STATUS_PATH);
}

static uint64_t now_ms() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void nap_ms(int ms) { usleep((useconds_t)ms * 1000); }
static void on_signal(int) { g_stop = 1; }

static void put16(uint8_t *p, size_t off, uint16_t v) {
    p[off] = (uint8_t)(v >> 8);
    p[off + 1] = (uint8_t)v;
}
static void put32(uint8_t *p, size_t off, uint32_t v) {
    p[off] = (uint8_t)(v >> 24);
    p[off + 1] = (uint8_t)(v >> 16);
    p[off + 2] = (uint8_t)(v >> 8);
    p[off + 3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static bool send_all(int fd, const uint8_t *p, size_t n) {
    while (n) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return false;
        }
        p += (size_t)w;
        n -= (size_t)w;
    }
    return true;
}

static bool bridge_request(const char *cmd, char *reply, size_t cap, int retries,
                           int delay_ms) {
    for (int attempt = 0; attempt <= retries; attempt++) {
        if (attempt && delay_ms) nap_ms(delay_ms);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) continue;
        struct sockaddr_un a;
        memset(&a, 0, sizeof a);
        a.sun_family = AF_UNIX;
        strncpy(a.sun_path, BRIDGE_SOCKET, sizeof(a.sun_path) - 1);
        if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) {
            char line[1400];
            int n = snprintf(line, sizeof line, "%s\n", cmd);
            if (n > 0 && send(fd, line, (size_t)n, 0) == n) {
                size_t used = 0;
                while (used + 1 < cap) {
                    ssize_t r = recv(fd, reply + used, cap - 1 - used, 0);
                    if (r <= 0) break;
                    used += (size_t)r;
                    if (memchr(reply, '\n', used)) break;
                }
                reply[used] = 0;
                close(fd);
                if (used) {
                    while (used && (reply[used - 1] == '\n' || reply[used - 1] == '\r'))
                        reply[--used] = 0;
                    return true;
                }
            }
        }
        close(fd);
    }
    if (cap) reply[0] = 0;
    return false;
}

static bool bridge_command(const char *cmd) {
    char reply[512];
    return bridge_request(cmd, reply, sizeof reply, 1, 100) &&
           !strncmp(reply, "OK", 2);
}

static bool bridge_status(int *cur, int *dur, int *cloud, int *paused) {
    char reply[512];
    if (!bridge_request("STATUS", reply, sizeof reply, 0, 0)) return false;
    unsigned state = 0;
    void *target = nullptr;
    int have = 0, c = -1, t = -1, cl = 0, ps = 0;
    if (sscanf(reply, "OK cur=%d total=%d state=%u cloud=%d paused=%d target=%p have_stock=%d",
               &c, &t, &state, &cl, &ps, &target, &have) != 7)
        return false;
    if (cur) *cur = c;
    if (dur) *dur = t;
    if (cloud) *cloud = cl;
    if (paused) *paused = ps;
    return true;
}

static void stream_http_connection(int c) {
    struct timeval tv {2, 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[4096];
    size_t used = 0;
    while (used + 1 < sizeof req) {
        ssize_t n = recv(c, req + used, sizeof req - 1 - used, 0);
        if (n <= 0) break;
        used += (size_t)n;
        req[used] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    if (!used || !g_stream_file[0]) { close(c); return; }
    char first[256] = {0};
    sscanf(req, "%255[^\r\n]", first);
    int head = !strncmp(first, "HEAD ", 5);
    long long total = (long long)g_stream_total;
    long long start = 0, end = total - 1;
    const char *rp = strstr(req, "Range: bytes=");
    if (!rp) rp = strstr(req, "range: bytes=");
    if (rp) {
        rp += 13;
        char *dash = nullptr;
        long long a = strtoll(rp, &dash, 10);
        if (dash && *dash == '-') {
            start = a;
            if (dash[1] >= '0' && dash[1] <= '9') end = strtoll(dash + 1, nullptr, 10);
        }
    }
    if (start < 0) start = 0;
    if (end >= total) end = total - 1;
    if (total <= 0 || start > end || start >= total) {
        const char *b = "HTTP/1.0 416 Range Not Satisfiable\r\nConnection: close\r\n\r\n";
        send(c, b, strlen(b), MSG_NOSIGNAL);
        close(c);
        return;
    }
    bool partial = (start > 0 || end != total - 1);
    char hdr[512];
    int hn;
    if (partial)
        hn = snprintf(hdr, sizeof hdr,
                      "HTTP/1.0 206 Partial Content\r\nContent-Type: %s\r\nContent-Length: %lld\r\n"
                      "Content-Range: bytes %lld-%lld/%lld\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n",
                      g_stream_type, end - start + 1, start, end, total);
    else
        hn = snprintf(hdr, sizeof hdr,
                      "HTTP/1.0 200 OK\r\nContent-Type: %s\r\nContent-Length: %lld\r\n"
                      "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n",
                      g_stream_type, total);
    if (hn > 0) send(c, hdr, (size_t)hn, MSG_NOSIGNAL);
    if (head) { close(c); return; }
    int fd = open(g_stream_file, O_RDONLY);
    if (fd < 0) { close(c); return; }
    char buf[65536];
    long long off = start;
    while (off <= end && !g_stop) {
        struct stat st;
        if (fstat(fd, &st)) break;
        long long avail = (long long)st.st_size;
        if (avail <= off) { nap_ms(20); continue; }
        long long want = end + 1 - off;
        if (want > avail - off) want = avail - off;
        if (want > (long long)sizeof buf) want = (long long)sizeof buf;
        ssize_t n = pread(fd, buf, (size_t)want, (off_t)off);
        if (n <= 0) { nap_ms(20); continue; }
        ssize_t sent = 0;
        while (sent < n) {
            ssize_t w = send(c, buf + sent, (size_t)(n - sent), MSG_NOSIGNAL);
            if (w <= 0) { close(fd); close(c); return; }
            sent += w;
        }
        off += n;
    }
    close(fd);
    close(c);
}

static bool start_http_server() {
    if (g_http_port > 0) return true;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_port = 0;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8)) {
        close(fd);
        return false;
    }
    socklen_t alen = sizeof a;
    if (getsockname(fd, (struct sockaddr *)&a, &alen)) { close(fd); return false; }
    g_http_port = ntohs(a.sin_port);
    std::thread([fd]() {
        for (;;) {
            int c = accept(fd, nullptr, nullptr);
            if (c < 0) {
                if (errno == EINTR) continue;
                break;
            }
            std::thread(stream_http_connection, c).detach();
        }
    }).detach();
    logf_("streaming HTTP listening on 127.0.0.1:%d", g_http_port);
    return true;
}

static void send_stat(const char *event, uint32_t server_ts_raw) {
    if (g_lms_fd < 0) return;
    uint8_t p[61];
    memset(p, 0, sizeof p);
    memcpy(p, "STAT", 4);
    put32(p, 4, 53);
    memcpy(p + 8, event, 4);
    put32(p, 15, (uint32_t)std::min<unsigned long long>(g_stream_total, 0xffffffffu));
    put32(p, 19, (uint32_t)std::min<unsigned long long>(g_received, 0xffffffffu));
    put32(p, 23, (uint32_t)(g_received >> 32));
    put32(p, 27, (uint32_t)g_received);
    put16(p, 31, 0xffff);
    put32(p, 33, (uint32_t)now_ms());
    put32(p, 37, 0);
    put32(p, 41, 0);
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    if (bridge_status(&cur, &dur, &cloud, &paused)) {
        if (cur > 0) put32(p, 45, (uint32_t)(cur / 1000));
        put32(p, 51, (uint32_t)cur);
    }
    put32(p, 55, server_ts_raw);
    put16(p, 59, 0);
    send_all(g_lms_fd, p, sizeof p);
}

static void send_resp(const std::string &header) {
    if (g_lms_fd < 0) return;
    uint8_t h[8];
    memset(h, 0, sizeof h);
    memcpy(h, "RESP", 4);
    put32(h, 4, (uint32_t)header.size());
    send_all(g_lms_fd, h, sizeof h);
    if (!header.empty())
        send_all(g_lms_fd, (const uint8_t *)header.data(), header.size());
}

static void send_helo() {
    std::string caps = "flc,mp3,Model=squeezelite,ModelName=";
    caps += PLAYER_NAME;
    caps += ",AccuratePlayPoints=1,HasDigitalOut=1,MaxSampleRate=192000,Firmware=remix-lms-1";
    std::vector<uint8_t> p(44 + caps.size(), 0);
    memcpy(p.data(), "HELO", 4);
    put32(p.data(), 4, (uint32_t)(36 + caps.size()));
    p[8] = 12;
    p[9] = 0;
    memcpy(p.data() + 10, kMac, 6);
    // uuid 16 bytes zero; wlan channel list 0; bytes received 0; lang "en".
    p[42] = 'e';
    p[43] = 'n';
    memcpy(p.data() + 44, caps.data(), caps.size());
    send_all(g_lms_fd, p.data(), p.size());
    logf_("HELO %s", caps.c_str());

    std::string name = PLAYER_NAME;
    std::vector<uint8_t> s(9 + name.size() + 1, 0);
    memcpy(s.data(), "SETD", 4);
    put32(s.data(), 4, (uint32_t)(2 + name.size()));
    s[8] = 0;
    memcpy(s.data() + 9, name.data(), name.size());
    send_all(g_lms_fd, s.data(), s.size());
}

static void unlink_file(const std::string &path) {
    if (!path.empty()) unlink(path.c_str());
}

static void close_stream(bool restore) {
    if (g_http_fd >= 0) { close(g_http_fd); g_http_fd = -1; }
    if (g_file_fd >= 0) { close(g_file_fd); g_file_fd = -1; }
    if (restore) {
        if (g_bridge_active) {
            bridge_command("RESTORE");
            g_bridge_active = false;
        }
        if (g_stream_file[0]) unlink_file(g_stream_file);
        unlink_file(g_prev_file);
        g_prev_file.clear();
    } else if (g_bridge_active) {
        if (g_stream_file[0]) g_prev_file = g_stream_file;
    } else {
        if (g_stream_file[0]) unlink_file(g_stream_file);
    }
    g_stream_file[0] = 0;
    g_received = 0;
    g_stream_total = 0;
    g_need = 0;
    g_http_headers.clear();
    g_http_headers_done = false;
    g_eof = false;
    g_ready = false;
    g_paused = false;
    g_sent_stmd = false;
    g_server_ts_raw = 0;
}

static void cleanup_prev_file() {
    if (!g_prev_file.empty()) {
        unlink_file(g_prev_file);
        g_prev_file.clear();
    }
}

static bool connect_http(const std::string &header, uint32_t ip_be, uint16_t port_be) {
    struct sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_port = port_be;
    a.sin_addr.s_addr = ip_be ? ip_be : g_lms_addr.s_addr;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        close(fd);
        return false;
    }
    std::string req = header;
    if (req.size() < 4 || req.find("\r\n\r\n") == std::string::npos) req += "\r\n\r\n";
    if (!send_all(fd, (const uint8_t *)req.data(), req.size())) {
        close(fd);
        return false;
    }
    g_http_fd = fd;
    return true;
}

static bool start_stream(const std::string &header, uint32_t ip_be,
                         uint16_t port_be, char format) {
    close_stream(g_bridge_active ? false : true);
    if (g_bridge_active) {
        // The old URL remains current until the new TAKEOVER succeeds.
        if (g_stream_file[0]) g_prev_file = g_stream_file;
        g_stream_file[0] = 0;
    }
    if (format == 'f') {
        snprintf(g_stream_file, sizeof g_stream_file, "%s/stream-%d-%llu.flac",
                 STREAM_DIR, (int)getpid(), (unsigned long long)now_ms());
        snprintf(g_stream_type, sizeof g_stream_type, "audio/flac");
    } else if (format == 'm') {
        snprintf(g_stream_file, sizeof g_stream_file, "%s/stream-%d-%llu.mp3",
                 STREAM_DIR, (int)getpid(), (unsigned long long)now_ms());
        snprintf(g_stream_type, sizeof g_stream_type, "audio/mpeg");
    } else {
        logf_("unsupported SlimProto format %c", format);
        return false;
    }
    mkdir(STREAM_DIR, 0777);
    g_file_fd = open(g_stream_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (g_file_fd < 0) {
        logf_("open stream failed %s: %s", g_stream_file, strerror(errno));
        return false;
    }
    g_received = 0;
    g_stream_total = 0;
    g_need = 0;
    g_eof = false;
    g_ready = false;
    g_sent_stmd = false;
    g_server_ts_raw = 0;
    g_http_headers.clear();
    g_http_headers_done = false;
    g_track_start_ms = now_ms();
    send_stat("STMf", 0);
    if (!connect_http(header, ip_be, port_be)) {
        logf_("LMS stream HTTP connect failed");
        close(g_file_fd);
        g_file_fd = -1;
        unlink_file(g_stream_file);
        g_stream_file[0] = 0;
        send_stat("STMn", 0);
        return false;
    }
    send_stat("STMc", 0);
    logf_("stream start file=%s type=%s", g_stream_file, g_stream_type);
    return true;
}

static void parse_http_headers(const std::string &h) {
    std::string lower = h;
    for (char &c : lower) c = (char)tolower((unsigned char)c);
    const char *p = strstr(lower.c_str(), "content-length:");
    if (p) {
        p += 15;
        while (*p == ' ' || *p == '\t') p++;
        unsigned long long n = strtoull(p, nullptr, 10);
        if (n > 0) g_stream_total = n;
    }
    g_need = std::min<unsigned long long>(g_stream_total, 524288ULL);
    if (g_need == 0 && g_stream_total > 0) g_need = g_stream_total;
    logf_("LMS HTTP headers len=%zu total=%llu", h.size(), g_stream_total);
}

static void read_http() {
    if (g_http_fd < 0) return;
    if (!g_http_headers_done) {
        char c;
        ssize_t n = recv(g_http_fd, &c, 1, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) return;
            logf_("LMS HTTP header read failed");
            close(g_http_fd);
            g_http_fd = -1;
            g_eof = true;
            g_eof_ms = now_ms();
            send_stat("STMn", 0);
            return;
        }
        g_http_headers.push_back(c);
        if (g_http_headers.size() > 16384) {
            logf_("LMS HTTP headers too large");
            close(g_http_fd);
            g_http_fd = -1;
            g_eof = true;
            g_eof_ms = now_ms();
            return;
        }
        if (g_http_headers.size() >= 4 &&
            g_http_headers.compare(g_http_headers.size() - 4, 4, "\r\n\r\n") == 0) {
            g_http_headers_done = true;
            send_resp(g_http_headers);
            parse_http_headers(g_http_headers);
        }
        return;
    }

    uint8_t buf[65536];
    ssize_t n = recv(g_http_fd, buf, sizeof buf, 0);
    if (n < 0) {
        if (errno == EINTR) return;
        logf_("LMS HTTP body read failed: %s", strerror(errno));
        close(g_http_fd);
        g_http_fd = -1;
        g_eof = true;
        g_eof_ms = now_ms();
        return;
    }
    if (n == 0) {
        if (g_stream_total == 0) {
            g_stream_total = g_received;
            g_need = g_stream_total;
        }
        logf_("LMS HTTP EOF received=%llu total=%llu", g_received, g_stream_total);
        close(g_http_fd);
        g_http_fd = -1;
        g_eof = true;
        g_eof_ms = now_ms();
        return;
    }
    size_t off = 0;
    while (off < (size_t)n) {
        ssize_t w = write(g_file_fd, buf + off, (size_t)n - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            logf_("write stream failed: %s", strerror(errno));
            break;
        }
        off += (size_t)w;
    }
    g_received += (unsigned long long)n;
}

static bool bridge_is_playing() {
    if (!g_bridge_active) return false;
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    if (!bridge_status(&cur, &dur, &cloud, &paused)) return false;
    return cloud != 0;
}

static void finish_track() {
    if (!g_eof || g_sent_stmd) return;
    // Do not report track end just because the HTTP body has been fully
    // downloaded.  The stock engine may still be playing, and TAKEOVER may
    // not have completed yet.  Wait for the bridge's own end-of-track state.
    if (!g_ready) return;
    if (!g_bridge_active) {
        send_stat("STMd", 0);
        g_sent_stmd = true;
        set_status("stopped", "track finished");
        return;
    }
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    if (!bridge_status(&cur, &dur, &cloud, &paused)) return;
    if (cloud == 0 || (dur > 0 && cur >= dur - 500)) {
        send_stat("STMd", 0);
        g_sent_stmd = true;
        g_bridge_active = false;
        set_status("stopped", "track finished");
        cleanup_prev_file();
    }
}

static void maybe_takeover() {
    if (g_ready || !g_http_headers_done || !g_stream_file[0]) return;
    if (!g_eof && (g_stream_total == 0 || g_received < g_need)) return;
    if (g_stream_total == 0) {
        g_stream_total = g_received;
        g_need = g_stream_total;
    }
    if (g_stream_total == 0 || g_http_port <= 0) return;
    std::string url = "http://127.0.0.1:" + std::to_string(g_http_port) + "/stream";
    if (!strcmp(g_stream_type, "audio/flac")) url += ".flac";
    else url += ".mp3";
    if (!bridge_command(("TAKEOVER " + url).c_str())) {
        logf_("TAKEOVER failed %s", url.c_str());
        send_stat("STMn", 0);
        close_stream(false);
        return;
    }
    g_ready = true;
    g_bridge_active = true;
    cleanup_prev_file();
    set_status("playing", "playing through the stock Sony engine");
    send_stat("STMs", 0);
    logf_("TAKEOVER OK %s", url.c_str());
}

static void handle_lms_packet(std::vector<uint8_t> &body) {
    if (body.size() < 4) return;
    std::string opcode((const char *)body.data(), 4);
    if (opcode == "strm" && body.size() >= 28) {
        char command = (char)body[4];
        char format = (char)body[6];
        uint32_t ts = 0;
        if (body.size() >= 22) memcpy(&ts, body.data() + 18, 4);
        if (command == 's') {
            uint16_t port_be = 0;
            uint32_t ip_be = 0;
            memcpy(&port_be, body.data() + 22, 2);
            memcpy(&ip_be, body.data() + 24, 4);
            std::string header((const char *)body.data() + 28, body.size() - 28);
            start_stream(header, ip_be, port_be, format);
        } else if (command == 'p') {
            if (g_bridge_active) bridge_command("PAUSE 1");
            g_paused = true;
            send_stat("STMp", 0);
            set_status("paused", "paused");
        } else if (command == 'u') {
            if (g_bridge_active) bridge_command("PAUSE 0");
            g_paused = false;
            send_stat("STMr", 0);
            set_status("playing", "playing through the stock Sony engine");
        } else if (command == 'q' || command == 'f') {
            close_stream(true);
            send_stat("STMf", 0);
            set_status("connected", "LMS player registered");
        } else if (command == 't') {
            g_server_ts_raw = ts;
            send_stat("STMt", g_server_ts_raw);
        } else if (command == 'a') {
            logf_("strm skip-ahead ignored");
        }
    } else if (opcode == "vers" || opcode == "aude" || opcode == "audg" ||
               opcode == "setd" || opcode == "serv" || opcode == "cont" ||
               opcode == "codc") {
        logf_("LMS packet %s len=%zu", opcode.c_str(), body.size());
    }
}

static void read_lms() {
    uint8_t buf[8192];
    ssize_t n = recv(g_lms_fd, buf, sizeof buf, 0);
    if (n <= 0) {
        if (n < 0 && errno == EINTR) return;
        logf_("LMS disconnected");
        close_stream(true);
        close(g_lms_fd);
        g_lms_fd = -1;
        g_lms_rx.clear();
        set_status("waiting", "LMS disconnected; retrying");
        return;
    }
    g_lms_rx.insert(g_lms_rx.end(), buf, buf + n);
    while (g_lms_rx.size() >= 2) {
        size_t len = ((size_t)g_lms_rx[0] << 8) | g_lms_rx[1];
        if (!len || len > 262144) {
            logf_("invalid LMS packet length %zu", len);
            g_lms_rx.clear();
            break;
        }
        if (g_lms_rx.size() < 2 + len) break;
        std::vector<uint8_t> body(g_lms_rx.begin() + 2, g_lms_rx.begin() + 2 + len);
        g_lms_rx.erase(g_lms_rx.begin(), g_lms_rx.begin() + 2 + len);
        handle_lms_packet(body);
        if (g_lms_fd < 0) break;
    }
}

static int connect_lms() {
    struct addrinfo hints {}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char port[16];
    snprintf(port, sizeof port, "%d", g_lms_port);
    if (getaddrinfo(g_lms_host.c_str(), port, &hints, &res) != 0 || !res) {
        logf_("resolve LMS failed: %s", g_lms_host.c_str());
        return -1;
    }
    int fd = -1;
    for (auto *p = res; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        int rc = connect(fd, p->ai_addr, p->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) {
            struct pollfd pf {fd, POLLOUT, 0};
            rc = poll(&pf, 1, 3000);
            if (rc > 0) {
                int err = 0;
                socklen_t elen = sizeof err;
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen);
                rc = err ? -1 : 0;
            } else rc = -1;
        } else if (rc < 0) rc = -1;
        if (rc == 0) {
            if (fl >= 0) fcntl(fd, F_SETFL, fl);
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) return -1;
    struct sockaddr_in sa {};
    socklen_t sl = sizeof sa;
    if (getpeername(fd, (struct sockaddr *)&sa, &sl) == 0) g_lms_addr = sa.sin_addr;
    return fd;
}

static void handle_disconnect() {
    close_stream(true);
    if (g_lms_fd >= 0) close(g_lms_fd);
    g_lms_fd = -1;
    g_lms_rx.clear();
    set_status("waiting", "waiting for LMS");
}

int main(int argc, char **argv) {
    g_lms_host = argc > 1 ? argv[1] : "192.168.1.186";
    g_lms_port = argc > 2 ? atoi(argv[2]) : 3483;
    g_lms_addr.s_addr = inet_addr(g_lms_host.c_str());
    mkdir(STREAM_DIR, 0777);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    unlink(STATUS_PATH);
    set_status("waiting", "starting");
    if (!start_http_server()) {
        logf_("HTTP server startup failed");
        return 1;
    }
    logf_("starting host=%s port=%d player=%s", g_lms_host.c_str(), g_lms_port, PLAYER_NAME);

    while (!g_stop) {
        if (g_lms_fd < 0) {
            int fd = connect_lms();
            if (fd < 0) {
                set_status("waiting", "LMS unreachable");
                nap_ms(2000);
                continue;
            }
            g_lms_fd = fd;
            g_lms_rx.clear();
            send_helo();
            send_stat("STMt", 0);
            g_last_heartbeat = now_ms();
            set_status("connected", "LMS player registered");
            logf_("connected to LMS");
        }

        struct pollfd pf[2];
        int nf = 1;
        pf[0].fd = g_lms_fd;
        pf[0].events = POLLIN;
        pf[0].revents = 0;
        if (g_http_fd >= 0) {
            pf[1].fd = g_http_fd;
            pf[1].events = POLLIN;
            pf[1].revents = 0;
            nf = 2;
        }
        int pr = poll(pf, nf, 200);
        if (pr > 0) {
            if (pf[0].revents & (POLLIN | POLLHUP | POLLERR)) read_lms();
            if (nf == 2 && g_http_fd >= 0 &&
                (pf[1].revents & (POLLIN | POLLHUP | POLLERR)))
                read_http();
        }
        if (g_lms_fd < 0) continue;
        uint64_t now = now_ms();
        if (now - g_last_heartbeat >= 1000) {
            g_last_heartbeat = now;
            send_stat("STMt", 0);
        }
        maybe_takeover();
        finish_track();
    }

    close_stream(true);
    if (g_lms_fd >= 0) close(g_lms_fd);
    set_status("stopped", "adapter stopped");
    return 0;
}
