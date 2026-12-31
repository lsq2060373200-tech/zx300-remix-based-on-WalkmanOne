// SPDX-License-Identifier: MIT
// SlimProto control adapter for the ZX300A.  It registers with LMS as
// ZX300A-LMS and hands the stock PlayerService, through the in-app bridge, a
// direct LMS track URL with Content-Length.  It never decodes audio, never
// serves a local HTTP proxy and does not own PlayerService.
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
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static const char *BRIDGE_SOCKET = "/tmp/zx300-walkman-player.sock";
static const char *STATUS_PATH = "/tmp/lms-player.status";
static const char *LOG_PATH = "/tmp/lms-player.log";
static const char *PLAYER_NAME = "ZX300A-LMS";

static const uint8_t kMac[6] = {0x02, 0x08, 0x22, 0x94, 0xc9, 0xfc};
static std::string g_lms_host = "192.168.1.186";
static int g_lms_port = 3483;
static struct in_addr g_lms_addr {};
static int g_lms_fd = -1;
static volatile sig_atomic_t g_stop = 0;

static std::atomic<int> g_generation{0};
static std::atomic<int> g_takeover_attempt_gen{0};
static std::mutex g_takeover_mu;
static int g_takeover_done_gen = 0;
static bool g_takeover_done_ok = false;
static bool g_takeover_done_valid = false;
static std::atomic<int> g_takeover_kind{0}; // 1 = /music/<id>/download, 2 = /stream

static bool g_ready = false;
static bool g_bridge_active = false;
static bool g_sent_stmc = false;
static bool g_paused = false;
static bool g_sent_stmd = false;
static std::string g_stream_ext = "flac";
static std::string g_fallback_url;
static std::string g_fallback_ext;
static int g_last_cur = -1;
static uint64_t g_last_cur_ms = 0;
static int g_lms_duration_ms = 0;
// LMS reports seek positions as song->startOffset() + player elapsed. Our
// native URL is the whole file, so when LMS restarts the stream at an offset
// the stock player must seek there too, and STAT elapsed must be relative to
// that base or LMS would double count it.
static int g_stream_offset_ms = 0;
static int g_elapsed_base_ms = 0;
static bool g_elapsed_valid = false;
static int g_seek_target_ms = 0;
static uint64_t g_seek_due_ms = 0;
static int g_seek_tries = 0;
static bool g_seek_done = true;
static bool g_watch_native = false;
static bool g_fell_back = false;
static uint64_t g_watch_start_ms = 0;
static uint64_t g_last_heartbeat = 0;
static uint32_t g_server_ts_raw = 0;
static std::vector<uint8_t> g_lms_rx;

static std::string g_status_state = "waiting";
static std::string g_status_detail = "waiting for LMS";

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

static void send_stat(const char *event, uint32_t server_ts_raw) {
    if (g_lms_fd < 0) return;
    uint8_t p[61];
    memset(p, 0, sizeof p);
    memcpy(p, "STAT", 4);
    put32(p, 4, 53);
    memcpy(p + 8, event, 4);
    put16(p, 31, 0xffff);
    put32(p, 33, (uint32_t)now_ms());
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    int elapsed = 0;
    if (bridge_status(&cur, &dur, &cloud, &paused) && g_elapsed_valid) {
        elapsed = cur - g_elapsed_base_ms;
        if (elapsed < 0) elapsed = 0;
    }
    if (elapsed > 0) put32(p, 45, (uint32_t)(elapsed / 1000));
    put32(p, 51, (uint32_t)elapsed);
    put32(p, 55, server_ts_raw);
    put16(p, 59, 0);
    send_all(g_lms_fd, p, sizeof p);
}

static void send_helo() {
    // Order matters: this LMS picks the first matching conversion profile in
    // the order codecs are declared, so native formats must come before
    // transcode targets. flc must precede aif because flc->aif exists;
    // advertising aif would make every FLAC track transcode to AIFF.
    // dsf/dff/wav/alc are LMS content-type names (not "dsd"/"pcm").
    std::string caps = "dsf,dff,wav,alc,flc,mp3,Model=squeezelite,ModelName=";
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

static void send_stmc_once() {
    if (!g_sent_stmc) {
        send_stat("STMc", 0);
        g_sent_stmc = true;
    }
}

static void close_stream(bool restore) {
    if (restore && g_bridge_active) {
        bridge_command("RESTORE");
        g_bridge_active = false;
    }
    g_generation++;
    g_ready = false;
    g_sent_stmc = false;
    g_paused = false;
    g_sent_stmd = false;
    g_server_ts_raw = 0;
    g_last_cur = -1;
    g_last_cur_ms = 0;
    g_lms_duration_ms = 0;
    g_stream_offset_ms = 0;
    g_elapsed_base_ms = 0;
    g_elapsed_valid = false;
    g_seek_target_ms = 0;
    g_seek_due_ms = 0;
    g_seek_tries = 0;
    g_seek_done = true;
    g_watch_native = false;
    g_fell_back = false;
    g_watch_start_ms = 0;
    g_fallback_url.clear();
    g_fallback_ext.clear();
    g_takeover_kind.store(0);
}

// ── LMS track metadata (JSON-RPC) ───────────────────────────────────────────
// LMS moves playlist_cur_index to the new streaming track only after it gets
// STMs, so the track lookup below is done after the adapter has sent STMs.
static std::string lms_web_post(int port, const std::string &body) {
    std::string out;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return out;
    struct timeval tv {2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    struct sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)(port > 0 ? port : 9000));
    a.sin_addr.s_addr = g_lms_addr.s_addr;
    if (!a.sin_addr.s_addr || connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        close(fd);
        return out;
    }
    int hp = port > 0 ? port : 9000;
    char hdr[512];
    int hn = snprintf(hdr, sizeof hdr,
                      "POST /jsonrpc.js HTTP/1.0\r\nHost: %s:%d\r\n"
                      "Content-Type: application/json\r\nContent-Length: %zu\r\n"
                      "Connection: close\r\n\r\n",
                      g_lms_host.c_str(), hp, body.size());
    if (hn <= 0 || !send_all(fd, (const uint8_t *)hdr, (size_t)hn) ||
        !send_all(fd, (const uint8_t *)body.data(), body.size())) {
        close(fd);
        return out;
    }
    char buf[4096];
    while (out.size() < 65536) {
        ssize_t r = recv(fd, buf, sizeof buf, 0);
        if (r <= 0) break;
        out.append(buf, (size_t)r);
    }
    close(fd);
    size_t p = out.find("\r\n\r\n");
    if (p == std::string::npos) return "";
    return out.substr(p + 4);
}

static unsigned long long lms_json_u64(const std::string &json, const char *key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = json.find(pat);
    if (p == std::string::npos) return 0;
    p = json.find(':', p + pat.size());
    if (p == std::string::npos) return 0;
    ++p;
    while (p < json.size() &&
           (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' ||
            json[p] == '\n' || json[p] == '"'))
        ++p;
    unsigned long long v = 0;
    bool any = false;
    while (p < json.size() && json[p] >= '0' && json[p] <= '9') {
        v = v * 10 + (unsigned long long)(json[p] - '0');
        any = true;
        ++p;
    }
    return any ? v : 0;
}

static std::string lms_json_string(const std::string &json, const char *key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = json.find(pat);
    if (p == std::string::npos) return "";
    p = json.find(':', p + pat.size());
    if (p == std::string::npos) return "";
    ++p;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' ||
                               json[p] == '\r' || json[p] == '\n'))
        ++p;
    if (p >= json.size() || json[p] != '"') return "";
    ++p;
    std::string out;
    while (p < json.size()) {
        char c = json[p++];
        if (c == '"') break;
        if (c == '\\' && p < json.size()) {
            char e = json[p++];
            switch (e) {
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u':
                out += "\\u";
                for (int i = 0; i < 4 && p < json.size(); ++i) out.push_back(json[p++]);
                break;
            default: out.push_back(e); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

static std::string url_extension(const std::string &url) {
    size_t q = url.find_first_of("?#");
    std::string path = q == std::string::npos ? url : url.substr(0, q);
    size_t slash = path.find_last_of('/');
    std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if (dot == std::string::npos) return "";
    std::string ext = base.substr(dot + 1);
    for (char &c : ext) c = (char)tolower((unsigned char)c);
    return ext;
}

static double lms_json_double(const std::string &json, const char *key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = json.find(pat);
    if (p == std::string::npos) return 0;
    p = json.find(':', p + pat.size());
    if (p == std::string::npos) return 0;
    ++p;
    while (p < json.size() &&
           (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' ||
            json[p] == '\n' || json[p] == '"'))
        ++p;
    char *end = nullptr;
    double v = strtod(json.c_str() + p, &end);
    return end && end != json.c_str() + p ? v : 0;
}

static void lms_current_track(int port, unsigned long long *id, std::string *ext,
                              int *duration_ms, int *time_ms) {
    if (id) *id = 0;
    if (ext) ext->clear();
    if (duration_ms) *duration_ms = 0;
    if (time_ms) *time_ms = 0;
    std::string mac;
    char part[8];
    for (int i = 0; i < 6; ++i) {
        snprintf(part, sizeof part, "%s%02x", i ? ":" : "", kMac[i]);
        mac += part;
    }
    std::string body = "{\"id\":1,\"method\":\"slim.request\",\"params\":[\"" +
                       mac + "\",[\"status\",\"-\",\"1\",\"tags:u\"]]}";
    std::string json = lms_web_post(port, body);
    if (json.empty()) return;
    if (duration_ms) {
        double dur = lms_json_double(json, "duration");
        if (dur > 0) *duration_ms = (int)(dur * 1000.0 + 0.5);
    }
    if (time_ms) {
        double t = lms_json_double(json, "time");
        if (t > 0) *time_ms = (int)(t * 1000.0 + 0.5);
    }
    // The top-level envelope also has an "id"; only look inside playlist_loop.
    size_t loop = json.find("\"playlist_loop\"");
    if (loop == std::string::npos) return;
    std::string loop_json = json.substr(loop);
    if (id) *id = lms_json_u64(loop_json, "id");
    if (ext) *ext = url_extension(lms_json_string(loop_json, "url"));
}

// Original-file extensions worth handing to the stock decoder.  The bridge
// asks Sony's own extension mapper; if it does not know an extension the
// TAKEOVER fails and the caller falls back to the LMS /stream URL.
static bool native_ext_supported(const std::string &ext) {
    return ext == "flac" || ext == "mp3" || ext == "m4a" || ext == "mp4" ||
           ext == "dsf" || ext == "dff" || ext == "wav" || ext == "aif" ||
           ext == "aiff" || ext == "ape" || ext == "ogg" || ext == "oga" ||
           ext == "opus" || ext == "aac" || ext == "wma" || ext == "asf" ||
           ext == "wmv" || ext == "oma" || ext == "aa3" || ext == "wv" ||
           ext == "wavpack" || ext == "mpc" || ext == "mp+";
}

static bool stream_format_for(char format, char psize, char endian,
                              std::string &ext) {
    switch (format) {
    case 'f':
        ext = "flac";
        return true;
    case 'm':
        ext = "mp3";
        return true;
    case 'd':
        ext = (psize == '1') ? "dff" : "dsf";
        return true;
    case 'p':
        if (endian == '0') {
            ext = "aif";
        } else if (endian == '1') {
            ext = "wav";
        } else {
            return false;
        }
        return true;
    case 'l':
        ext = "m4a";
        return true;
    case 'a':
        ext = "aac";
        return true;
    case 'o':
        ext = "ogg";
        return true;
    default:
        return false;
    }
}

static std::string build_stream_url(const std::string &header, uint32_t ip_be,
                                    uint16_t port_be) {
    size_t eol = header.find('\r');
    std::string first =
        header.substr(0, eol == std::string::npos ? header.size() : eol);
    size_t sp1 = first.find(' ');
    if (sp1 == std::string::npos) return "";
    size_t sp2 = first.find(' ', sp1 + 1);
    if (sp2 == std::string::npos) return "";
    std::string path = first.substr(sp1 + 1, sp2 - sp1 - 1);
    if (path.empty()) return "";
    if (path.compare(0, 7, "http://") == 0 || path.compare(0, 8, "https://") == 0)
        return path;
    if (path[0] != '/') return "";
    uint32_t ip = ip_be ? ip_be : g_lms_addr.s_addr;
    struct in_addr ia;
    ia.s_addr = ip;
    char ipstr[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, &ia, ipstr, sizeof ipstr) || !ip) return "";
    int port = port_be ? (int)ntohs(port_be) : 9000;
    return std::string("http://") + ipstr + ":" + std::to_string(port) + path;
}

static void record_takeover_result(int gen, bool ok) {
    std::lock_guard<std::mutex> lk(g_takeover_mu);
    if (gen >= g_takeover_done_gen) {
        g_takeover_done_gen = gen;
        g_takeover_done_ok = ok;
        g_takeover_done_valid = true;
    }
}

static void start_takeover(const std::string &url, const std::string &ext, int kind) {
    int gen = g_generation.load();
    g_takeover_attempt_gen.store(gen);
    g_takeover_kind.store(kind);
    g_stream_ext = ext;
    logf_("TAKEOVER request %s format=%s kind=%d", url.c_str(), ext.c_str(), kind);
    std::string cmd = "TAKEOVER " + url + " format=" + ext;
    std::thread([cmd, gen]() {
        bool ok = bridge_command(cmd.c_str());
        record_takeover_result(gen, ok);
    }).detach();
}

static void process_takeover_result() {
    int gen = 0;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lk(g_takeover_mu);
        if (!g_takeover_done_valid) return;
        gen = g_takeover_done_gen;
        ok = g_takeover_done_ok;
        g_takeover_done_valid = false;
    }
    if (g_takeover_attempt_gen.load() == gen) g_takeover_attempt_gen.store(0);
    if (gen != g_generation.load()) {
        logf_("stale TAKEOVER result %d generation %d/%d", ok ? 1 : 0, gen,
              g_generation.load());
        return;
    }
    int kind = g_takeover_kind.exchange(0);
    if (ok) {
        g_ready = true;
        g_bridge_active = true;
        g_elapsed_valid = true;
        g_last_cur = -1;
        if (kind == 1) {
            g_elapsed_base_ms = g_stream_offset_ms;
            if (g_stream_offset_ms > 0) {
                g_seek_target_ms = g_stream_offset_ms;
                g_seek_due_ms = now_ms() + 400;
                g_seek_tries = 0;
                g_seek_done = false;
            } else {
                g_seek_done = true;
            }
        } else {
            // The LMS stream already starts at the seek/resume offset.
            g_elapsed_base_ms = 0;
            g_seek_target_ms = 0;
            g_seek_done = true;
        }
        set_status("playing", "playing through the stock Sony engine");
        // Sony's extension mapper accepts some extensions its decoder cannot
        // play at all (e.g. Ogg Vorbis, Opus, WavPack on this firmware).
        // Watch the first seconds of a native (/music) takeover and fall back
        // to the LMS stream if the stock engine never reports any position.
        g_watch_native = (kind == 1);
        g_watch_start_ms = now_ms();
        logf_("TAKEOVER OK format=%s kind=%d", g_stream_ext.c_str(), kind);
        return;
    }
    if (kind == 1 && !g_fallback_url.empty()) {
        logf_("primary track URL failed; falling back to LMS stream");
        start_takeover(g_fallback_url, g_fallback_ext, 2);
        return;
    }
    logf_("TAKEOVER failed kind=%d format=%s", kind, g_stream_ext.c_str());
    send_stat("STMn", 0);
    close_stream(true);
}

static bool start_stream(const std::string &header, uint32_t ip_be,
                         uint16_t port_be, char format, char psize, char endian) {
    close_stream(g_bridge_active ? false : true);
    std::string ext;
    if (!stream_format_for(format, psize, endian, ext)) {
        logf_("unsupported SlimProto format %c psize=%c endian=%c", format, psize,
              endian);
        send_stat("STMn", 0);
        return false;
    }
    g_fallback_url = build_stream_url(header, ip_be, port_be);
    g_fallback_ext = ext;
    g_ready = false;
    g_sent_stmd = false;
    g_paused = false;
    g_server_ts_raw = 0;
    g_last_cur = -1;
    g_generation++;
    send_stmc_once();
    // LMS only advances playlist_cur_index after STMs, so report the track
    // as started before asking LMS which track is being streamed. Give LMS
    // a moment to process the STAT packet before querying JSON-RPC.
    send_stat("STMs", 0);
    nap_ms(120);

    int webport = port_be ? (int)ntohs(port_be) : 9000;
    unsigned long long id = 0;
    std::string track_ext;
    int lms_time_ms = 0;
    lms_current_track(webport, &id, &track_ext, &g_lms_duration_ms, &lms_time_ms);
    // A seek (or a resume after reconnect/reboot) restarts the stream at a
    // non-zero start offset: LMS reports startOffset + player elapsed, and
    // our STAT elapsed is 0 until this new stream is taken over. A new track
    // starts at offset 0, so a non-zero time here means "seek/resume".
    bool seek = (id > 0 && lms_time_ms >= 1000);
    g_stream_offset_ms = seek ? lms_time_ms : 0;
    logf_("track id=%llu ext=%s duration=%d time=%d seek=%d", id,
          track_ext.c_str(), g_lms_duration_ms, lms_time_ms, seek ? 1 : 0);
    if (id > 0 && !track_ext.empty() && native_ext_supported(track_ext)) {
        char ipstr[INET_ADDRSTRLEN];
        struct in_addr ia;
        ia.s_addr = g_lms_addr.s_addr;
        if (inet_ntop(AF_INET, &ia, ipstr, sizeof ipstr)) {
            std::string url = std::string("http://") + ipstr + ":" +
                              std::to_string(webport) + "/music/" +
                              std::to_string(id) + "/download";
            start_takeover(url, track_ext, 1);
            return true;
        }
    }
    if (g_fallback_url.empty()) {
        logf_("no playable LMS URL for track id=%llu ext=%s", id, track_ext.c_str());
        send_stat("STMn", 0);
        close_stream(true);
        return false;
    }
    logf_("track URL unavailable (id=%llu ext=%s); using LMS stream",
          id, track_ext.c_str());
    start_takeover(g_fallback_url, ext, 2);
    return true;
}

static void check_native_watch() {
    if (!g_watch_native || !g_ready || !g_bridge_active) return;
    if (now_ms() - g_watch_start_ms < 5000) return;
    g_watch_native = false;
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    if (!bridge_status(&cur, &dur, &cloud, &paused)) return;
    if (cur > 0 || dur > 0) return; // the stock decoder parsed and started
    if (g_fell_back || g_fallback_url.empty()) {
        logf_("native playback did not start; no stream fallback available");
        return;
    }
    g_fell_back = true;
    logf_("native playback did not start; falling back to LMS stream");
    g_ready = false;
    start_takeover(g_fallback_url, g_fallback_ext, 2);
}

static void check_pending_seek() {
    if (g_seek_done || !g_ready || !g_bridge_active) return;
    if (g_seek_target_ms <= 0) {
        g_seek_done = true;
        return;
    }
    uint64_t now = now_ms();
    if (now < g_seek_due_ms) return;
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    if (!bridge_status(&cur, &dur, &cloud, &paused)) return;
    if (g_seek_tries > 0 && cur >= g_seek_target_ms - 500) {
        g_seek_done = true;
        logf_("seek confirmed target=%d cur=%d tries=%d", g_seek_target_ms, cur,
              g_seek_tries);
        return;
    }
    if (g_seek_tries >= 6) {
        g_seek_done = true;
        logf_("seek not confirmed target=%d cur=%d tries=%d", g_seek_target_ms,
              cur, g_seek_tries);
        return;
    }
    char cmd[64];
    snprintf(cmd, sizeof cmd, "SEEK %d", g_seek_target_ms);
    bool ok = bridge_command(cmd);
    g_seek_tries++;
    logf_("seek try=%d target=%d ok=%d cur=%d", g_seek_tries, g_seek_target_ms,
          ok ? 1 : 0, cur);
    g_seek_due_ms = now + 400;
}

static void finish_track() {
    if (g_sent_stmd || !g_ready || g_paused) return;
    if (!g_bridge_active) {
        send_stat("STMd", 0);
        g_sent_stmd = true;
        set_status("stopped", "track finished");
        return;
    }
    int cur = 0, dur = 0, cloud = 0, paused = 0;
    if (!bridge_status(&cur, &dur, &cloud, &paused)) return;
    uint64_t now = now_ms();
    if (cur != g_last_cur) {
        g_last_cur = cur;
        g_last_cur_ms = now;
    }
    bool stalled = cur > 0 && g_last_cur_ms && now - g_last_cur_ms >= 2500;
    bool dur_ok = dur > 0 && dur != 2147483;
    int eff = dur_ok ? dur : g_lms_duration_ms;
    bool end = (dur_ok && cur >= dur - 500) ||
               (stalled && eff > 0 && cur >= eff - 15000);
    if (cloud == 0 || end) {
        send_stat("STMd", 0);
        g_sent_stmd = true;
        g_bridge_active = false;
        set_status("stopped", "track finished");
    }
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
            char psize = (char)body[7];
            char endian = (char)body[10];
            std::string header((const char *)body.data() + 28, body.size() - 28);
            start_stream(header, ip_be, port_be, format, psize, endian);
        } else if (command == 'p') {
            if (g_bridge_active) bridge_command("PAUSE 1");
            g_paused = true;
            send_stat("STMp", 0);
            set_status("paused", "paused");
        } else if (command == 'u') {
            if (g_bridge_active) bridge_command("PAUSE 0");
            g_paused = false;
            g_last_cur = -1;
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

int main(int argc, char **argv) {
    g_lms_host = argc > 1 ? argv[1] : "192.168.1.186";
    g_lms_port = argc > 2 ? atoi(argv[2]) : 3483;
    g_lms_addr.s_addr = inet_addr(g_lms_host.c_str());
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    unlink(STATUS_PATH);
    set_status("waiting", "starting");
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

        struct pollfd pf[1];
        pf[0].fd = g_lms_fd;
        pf[0].events = POLLIN;
        pf[0].revents = 0;
        int pr = poll(pf, 1, 200);
        if (pr > 0 && (pf[0].revents & (POLLIN | POLLHUP | POLLERR))) read_lms();
        if (g_lms_fd < 0) continue;
        uint64_t now = now_ms();
        if (now - g_last_heartbeat >= 1000) {
            g_last_heartbeat = now;
            send_stat("STMt", 0);
        }
        process_takeover_result();
        check_pending_seek();
        check_native_watch();
        finish_track();
    }

    close_stream(true);
    if (g_lms_fd >= 0) close(g_lms_fd);
    set_status("stopped", "adapter stopped");
    return 0;
}
