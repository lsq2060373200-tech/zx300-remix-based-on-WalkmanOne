// SPDX-License-Identifier: MIT
// In-process PlayerService bridge for HgrmMediaPlayerApp.
//
// It does not replace the stock PlayEventListener. It only observes the stock
// controller through its exported callbacks and, on request, temporarily sets
// another TrackSequence on the SAME controller. That reuses the stock app's
// already-owned SoundService "Music" track, so no second track is created.
#include "playerservice_abi.hpp"
#include "stock_effect_abi.hpp"

#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <functional>
#include <memory>
#include <new>
#include <mutex>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <cstdint>
#include <cstdio>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace pl = pst::playservice;
namespace ps = pst::services::playerservice;
namespace psu = pst::services::playerservice::util;
namespace sfx = pst::services::sound;

// libPlayerServiceClientUtil exports the base-object (D2) Node destructor,
// while unique_ptr/delete emit complete-object (D1) calls. Node has no virtual
// bases, so D1 forwards to the exported D2.
extern "C" void _ZN3pst8services13playerservice4util4NodeINS2_7UriInfoEED2Ev(void *);
extern "C" void _ZN3pst8services13playerservice4util4NodeINS2_7UriInfoEED1Ev(void *p) {
    _ZN3pst8services13playerservice4util4NodeINS2_7UriInfoEED2Ev(p);
}

static const char *SOCKET_PATH = "/tmp/zx300-walkman-player.sock";
static const char *LOG_PATH = "/data/player-bridge-guard/bridge.log";
static const char *BT_OBSERVED_PATH = "/data/player-bridge-guard/bt-volume-observed";

static std::mutex g_lock;
static std::mutex g_op;
static std::mutex g_log_lock;
static std::atomic<void *> g_target{nullptr};
static std::shared_ptr<pl::TrackSequence> g_stock_seq;
static std::shared_ptr<pl::TrackSequence> g_cloud_seq;
static std::shared_ptr<psu::NodeTrackSequence<psu::UriInfo>> g_cloud_nts;
static std::atomic<bool> g_cloud{false};
static std::atomic<bool> g_cloud_paused{false};
static std::atomic<bool> g_server_started{false};
static std::atomic<bool> g_server_ok{false};
static std::atomic<int> g_cur{-1};
static std::atomic<int> g_total{-1};
static std::atomic<unsigned> g_state{0};
static std::atomic<int> g_stock_cur{-1};
static std::atomic<int> g_stock_total{-1};
static std::atomic<unsigned int> g_stock_mark_id{0};
static std::atomic<unsigned int> g_stock_mark_entry{0};
static std::atomic<bool> g_stock_mark_valid{false};
static std::atomic<long> g_callbacks{0};
static thread_local bool g_bridge_call = false;
static std::atomic<bool> g_fx_http_started{false};
static std::mutex g_fx_mutex;
static sfx::EffectCtrlDmp *g_fx = nullptr;

extern "C" void handle_bridge_command(int fd, const char *cmd);
static void start_fx_http();

struct BridgeCallGuard {
    BridgeCallGuard() { g_bridge_call = true; }
    ~BridgeCallGuard() { g_bridge_call = false; }
};

static void logline(const char *fmt, ...) {
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    std::lock_guard<std::mutex> lk(g_log_lock);
    FILE *f = fopen(LOG_PATH, "ae");
    if (!f) return;
    fprintf(f, "pid=%d ", (int)getpid());
    fputs(b, f);
    fputc('\n', f);
    fclose(f);
}

static std::atomic<unsigned> g_cfg_logs{0};
static bool cfg_log_allowed() { return g_cfg_logs.fetch_add(1) < 4000; }

extern "C" int zx_cfg_get_int(void *, int, int, int *) __asm__("_ZN3pst8services13configuration13Configuration6GetIntENS1_7GroupIdENS1_5KeyIdERi");
extern "C" int zx_cfg_get_int(void *self, int group, int key, int *out) {
    using Fn = int (*)(void *, int, int, int *);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN3pst8services13configuration13Configuration6GetIntENS1_7GroupIdENS1_5KeyIdERi"));
    int rc = real ? real(self, group, key, out) : -1;
    if (cfg_log_allowed()) logline("cfg-int g=%d k=%d rc=%d v=%d", group, key, rc, (out && rc == 0) ? *out : -999999);
    return rc;
}

extern "C" int zx_cfg_get_bool(void *, int, int, bool *) __asm__("_ZN3pst8services13configuration13Configuration7GetBoolENS1_7GroupIdENS1_5KeyIdERb");
extern "C" int zx_cfg_get_bool(void *self, int group, int key, bool *out) {
    using Fn = int (*)(void *, int, int, bool *);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN3pst8services13configuration13Configuration7GetBoolENS1_7GroupIdENS1_5KeyIdERb"));
    int rc = real ? real(self, group, key, out) : -1;
    if (cfg_log_allowed()) logline("cfg-bool g=%d k=%d rc=%d v=%d", group, key, rc, (out && rc == 0) ? (int)*out : -1);
    return rc;
}

extern "C" int zx_cfg_get_string(void *, int, int, std::string *) __asm__("_ZN3pst8services13configuration13Configuration9GetStringENS1_7GroupIdENS1_5KeyIdERNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE");
extern "C" int zx_cfg_get_string(void *self, int group, int key, std::string *out) {
    using Fn = int (*)(void *, int, int, std::string *);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN3pst8services13configuration13Configuration9GetStringENS1_7GroupIdENS1_5KeyIdERNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE"));
    int rc = real ? real(self, group, key, out) : -1;
    if (cfg_log_allowed()) logline("cfg-str g=%d k=%d rc=%d v=%.120s", group, key, rc, (out && rc == 0) ? out->c_str() : "");
    return rc;
}

extern "C" int zx_cfg_get_binary(void *, int, int, unsigned int, unsigned char *) __asm__("_ZN3pst8services13configuration13Configuration9GetBinaryENS1_7GroupIdENS1_5KeyIdEjPh");
extern "C" int zx_cfg_get_binary(void *self, int group, int key, unsigned int len, unsigned char *out) {
    using Fn = int (*)(void *, int, int, unsigned int, unsigned char *);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN3pst8services13configuration13Configuration9GetBinaryENS1_7GroupIdENS1_5KeyIdEjPh"));
    int rc = real ? real(self, group, key, len, out) : -1;
    if (rc == 0 && group == 0 && key == 5 && out && len >= 4) {
        FILE *mf = fopen("/data/player-bridge-guard/appfeat", "r");
        if (mf) {
            unsigned int v = 0;
            if (fscanf(mf, "%x", &v) == 1) {
                out[0] = (unsigned char)(v & 0xff);
                out[1] = (unsigned char)((v >> 8) & 0xff);
                out[2] = (unsigned char)((v >> 16) & 0xff);
                out[3] = (unsigned char)((v >> 24) & 0xff);
                logline("cfg-bin APP_FEAT override %08x", v);
            }
            fclose(mf);
        }
    }
    if (cfg_log_allowed()) {
        char hex[3 * 16 + 1] = {0};
        size_t n = 0;
        if (out && rc == 0) {
            unsigned int lim = len < 16 ? len : 16;
            for (unsigned int i = 0; i < lim; i++) n += (size_t)snprintf(hex + n, sizeof hex - n, "%02x", out[i]);
        }
        logline("cfg-bin g=%d k=%d len=%u rc=%d v=%s", group, key, len, rc, hex);
    }
    return rc;
}

static uint64_t now_ms() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

using SetSeqFn = int (*)(void *, const std::shared_ptr<pl::TrackSequence> &);
using TimeFn = void (*)(void *, int, int);
using StatusFn = void (*)(void *, unsigned, const pl::PlayStatus &);
static SetSeqFn g_real_setseq = nullptr;
static TimeFn g_real_time = nullptr;
static StatusFn g_real_status = nullptr;

extern "C" int bridge_setseq(void *, const std::shared_ptr<pl::TrackSequence> &)
    __asm__("_ZN3pst8services13playerservice14PlayController16SetTrackSequenceERKNSt3__110shared_ptrINS_11playservice13TrackSequenceEEE");
extern "C" int bridge_setseq(void *self, const std::shared_ptr<pl::TrackSequence> &seq) {
    if (!g_real_setseq) {
        g_real_setseq = reinterpret_cast<SetSeqFn>(dlsym(
            RTLD_NEXT,
            "_ZN3pst8services13playerservice14PlayController16SetTrackSequenceERKNSt3__110shared_ptrINS_11playservice13TrackSequenceEEE"));
    }
    if (g_cloud.load()) {
        logline("block stock setseq while cloud active");
        return 0;
    }
    bool start_server = false;
    {
        std::lock_guard<std::mutex> lk(g_lock);
        void *target = g_target.load();
        if (!target) {
            g_target.store(self);
            target = self;
            start_server = true;
        }
        if (self == target && !g_cloud.load()) {
            g_stock_seq = seq;
        } else if (self != target) {
            logline("ignore setseq other ctrl=%p target=%p", self, target);
        }
    }
    int rc = g_real_setseq ? g_real_setseq(self, seq) : -1;
    logline("setseq self=%p rc=%d cloud=%d", self, rc, (int)g_cloud.load());
    if (start_server && !g_server_started.exchange(true)) {
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof addr);
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, SOCKET_PATH, sizeof(addr.sun_path) - 1);
        unlink(SOCKET_PATH);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0 ||
            bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof addr) < 0 ||
            chmod(SOCKET_PATH, 0666) < 0 ||
            listen(fd, 8) < 0) {
            if (fd >= 0) close(fd);
            logline("bridge socket failed errno=%d", errno);
            g_server_started.store(false);
        } else {
            g_server_ok.store(true);
            FILE *hf = fopen("/data/player-bridge-guard/healthy", "we");
            if (hf) { fputs("ok\n", hf); fclose(hf); }
            std::thread([fd]() {
                for (;;) {
                    int c = accept(fd, nullptr, nullptr);
                    if (c < 0) {
                        if (errno == EINTR) continue;
                        logline("accept failed errno=%d", errno);
                        break;
                    }
                    char buf[1024];
                    size_t used = 0;
                    while (used + 1 < sizeof buf) {
                        ssize_t n = recv(c, buf + used, sizeof buf - 1 - used, 0);
                        if (n <= 0) break;
                        used += (size_t)n;
                        if (memchr(buf, '\n', used)) break;
                    }
                    buf[used] = 0;
                    while (used && (buf[used - 1] == '\n' || buf[used - 1] == '\r')) buf[--used] = 0;
                    handle_bridge_command(c, buf);
                    close(c);
                }
            }).detach();
            logline("bridge socket ready path=%s", SOCKET_PATH);
        }
    }
    if (start_server && !g_fx_http_started.exchange(true)) start_fx_http();
    if (g_server_ok.load()) {
        FILE *hf = fopen("/data/player-bridge-guard/healthy", "we");
        if (hf) { fputs("ok\n", hf); fclose(hf); }
    }
    return rc;
}

extern "C" void bridge_time(void *, int, int)
    __asm__("_ZN3pst8services13playerservice14PlayController17OnPlayTimeUpdatedEii");
extern "C" void bridge_time(void *self, int cur, int total) {
    if (!g_real_time)
        g_real_time = reinterpret_cast<TimeFn>(
            dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController17OnPlayTimeUpdatedEii"));
    if (self == g_target.load()) {
        g_cur.store(cur);
        g_total.store(total);
        long n = g_callbacks.fetch_add(1);
        if (n < 4) logline("time self=%p cur=%d total=%d n=%ld", self, cur, total, n);
    }
    if (g_real_time) g_real_time(self, cur, total);
}

extern "C" void bridge_status(void *, unsigned, const pl::PlayStatus &)
    __asm__("_ZN3pst8services13playerservice14PlayController19OnPlayStatusUpdatedEjRKNS_11playservice10PlayStatusE");
extern "C" void bridge_status(void *self, unsigned state, const pl::PlayStatus &status) {
    if (!g_real_status)
        g_real_status = reinterpret_cast<StatusFn>(
            dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController19OnPlayStatusUpdatedEjRKNS_11playservice10PlayStatusE"));
    if (self == g_target.load()) {
        g_state.store(state);
        logline("status self=%p state=%u", self, state);
    }
    if (g_real_status) g_real_status(self, state, status);
}

static std::string json_escape(const std::string &in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        if (c == '\\' || c == '"') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

static std::string uri_extension(const std::string &uri) {
    size_t q = uri.find_first_of("?#");
    std::string base = q == std::string::npos ? uri : uri.substr(0, q);
    size_t slash = base.find_last_of('/');
    std::string name = slash == std::string::npos ? base : base.substr(slash + 1);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : name.substr(dot);
}

static void reply(int fd, const char *fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > 0) send(fd, b, (size_t)(n < (int)sizeof b ? n : (int)sizeof b - 1), MSG_NOSIGNAL);
}

using ChangeFn = int (*)(void *, pl::playstate_t);
static ChangeFn g_real_change = nullptr;

extern "C" int bridge_change(void *, pl::playstate_t)
    __asm__("_ZN3pst8services13playerservice14PlayController15ChangePlayStateENS_11playservice11playstate_tE");
extern "C" int bridge_change(void *self, pl::playstate_t state) {
    if (!g_real_change) {
        g_real_change = reinterpret_cast<ChangeFn>(dlsym(
            RTLD_NEXT,
            "_ZN3pst8services13playerservice14PlayController15ChangePlayStateENS_11playservice11playstate_tE"));
    }
    if (g_cloud.load() && !g_bridge_call) {
        logline("BLOCK stock ChangePlayState(%d)", (int)state);
        return 0;
    }
    int rc = g_real_change ? g_real_change(self, state) : -1;
    logline("ChangePlayState(%d) rc=%d bridge=%d cloud=%d", (int)state, rc,
            g_bridge_call ? 1 : 0, g_cloud.load() ? 1 : 0);
    return rc;
}

static void status_reply(int fd) {
    void *target = g_target.load();
    bool cloud = g_cloud.load();
    bool paused = g_cloud_paused.load();
    reply(fd, "OK cur=%d total=%d state=%u cloud=%d paused=%d target=%p have_stock=%d\n",
          g_cur.load(), g_total.load(), g_state.load(), cloud ? 1 : 0, paused ? 1 : 0,
          target, g_stock_seq ? 1 : 0);
}

struct FxState {
    int dsee_custom, dsee_generic, dsee_mode;
    int dn;
    int eq_on, eq_select;
    int eq[10];
    int dc_on, dc_type;
    int vinyl_on, vinyl_type;
    int tone_on, source_direct, clear_audio;
};

static FxState g_fx_stock{}, g_fx_cloud{};
static bool g_fx_profiles = false;
static std::recursive_mutex g_fx_profile_lock;
static const int FX_EQ10 = (int)sfx::EqType::Eq10Band;
static const char *FX_STOCK_PATH = "/data/player-bridge-guard/fx-stock";
static const char *FX_CLOUD_PATH = "/data/player-bridge-guard/fx-cloud";
static const char *FX_ACTIVE_PATH = "/data/player-bridge-guard/fx-cloud-active";

static sfx::EffectCtrlDmp *fx_get() {
    std::lock_guard<std::mutex> lk(g_fx_mutex);
    if (!g_fx) g_fx = new sfx::EffectCtrlDmp();
    return g_fx;
}

static int fx_clamp(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static int fx_qint(const char *line, const char *key, int defv) {
    char pat[32];
    snprintf(pat, sizeof pat, "%s=", key);
    const char *p = strstr(line, pat);
    if (!p) return defv;
    p += strlen(pat);
    char *end = nullptr;
    long v = strtol(p, &end, 10);
    return end == p ? defv : (int)v;
}

static void fx_capture_service(FxState *s) {
    sfx::EffectCtrlDmp *e = fx_get();
    FxState t{};
    if (e) {
        t.dsee_custom = e->IsDseeHxCustomOn() ? 1 : 0;
        t.dsee_generic = e->IsDseeHxOn() ? 1 : 0;
        t.dsee_mode = (int)e->GetDseeHxCustomMode();
        t.dn = e->IsDynamicNormalizerOn() ? 1 : 0;
        t.eq_on = e->IsEq10BandOn() ? 1 : 0;
        t.eq_select = e->GetSelectUsingEq();
        for (int i = 0; i < 10; i++) t.eq[i] = e->GetEq10BandValue((sfx::Eq10Band)i);
        t.dc_on = e->IsDcPhaseLinearizerOn() ? 1 : 0;
        t.dc_type = (int)e->GetDcPhaseFilterType();
        t.vinyl_on = e->IsVinylizerOn() ? 1 : 0;
        t.vinyl_type = (int)e->GetVinylizerType();
        t.tone_on = e->IsToneControlOn() ? 1 : 0;
        t.source_direct = e->IsSourceDirectOn() ? 1 : 0;
        t.clear_audio = e->IsClearAudioPlusOn() ? 1 : 0;
    }
    *s = t;
}

static void fx_apply_service(const FxState *s) {
    sfx::EffectCtrlDmp *e = fx_get();
    if (!e) return;
    int dsee_mode = fx_clamp(s->dsee_mode, 0, 4);
    int dc_type = fx_clamp(s->dc_type, 0, 5);
    int vinyl_type = fx_clamp(s->vinyl_type, 0, 3);
    int eq_select = fx_clamp(s->eq_select, 0, 3);
    e->SetSourceDirect(false);
    e->SetClearAudioPlus(false);
    e->SetToneControl(false);
    e->SetDseeHx(s->dsee_generic != 0);
    e->SetDseeHxCustom(s->dsee_custom != 0);
    e->SetDynamicNormalizer(s->dn != 0);
    e->SetSelectUsingEq((sfx::EqType)eq_select);
    e->SetEq10Band(s->eq_on != 0);
    for (int i = 0; i < 10; i++)
        e->SetEq10BandValue((sfx::Eq10Band)i, fx_clamp(s->eq[i], -20, 20));
    e->SetDcPhaseLinearizer(s->dc_on != 0);
    e->SetVinylizer(s->vinyl_on != 0);
    e->SetToneControl(s->tone_on != 0);
    e->SetSourceDirect(s->source_direct != 0);
    e->SetClearAudioPlus(s->clear_audio != 0);
    /* Write modes after the enable flags so the selected type survives. */
    e->SetDseeHxCustomMode((sfx::DseeHxCustomMode)dsee_mode);
    e->SetDcPhaseFilterType((sfx::DcPhaseFilterType)dc_type);
    e->SetVinylizerType((unsigned)vinyl_type);
}

static bool fx_read_profile(const char *path, FxState *s) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    int version = 0;
    FxState t{};
    bool ok = fread(&version, sizeof version, 1, f) == 1 &&
              fread(&t, sizeof t, 1, f) == 1 &&
              version == 2;
    fclose(f);
    if (!ok) return false;
    *s = t;
    return true;
}

static void fx_write_profile(const char *path, const FxState *s) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int version = 2;
    if (fwrite(&version, sizeof version, 1, f) != 1 || fwrite(s, sizeof *s, 1, f) != 1) {
        fclose(f);
        return;
    }
    fclose(f);
}

static void fx_ensure_profiles() {
    std::lock_guard<std::recursive_mutex> lk(g_fx_profile_lock);
    if (g_fx_profiles) return;
    FxState stock{}, cloud{};
    bool have_stock = fx_read_profile(FX_STOCK_PATH, &stock);
    if (!have_stock) {
        fx_capture_service(&stock);
        fx_write_profile(FX_STOCK_PATH, &stock);
    }
    bool have_cloud = fx_read_profile(FX_CLOUD_PATH, &cloud);
    if (!have_cloud) {
        cloud = stock;
        cloud.source_direct = 0;
        cloud.clear_audio = 0;
        cloud.tone_on = 0;
        cloud.eq_select = FX_EQ10;
        fx_write_profile(FX_CLOUD_PATH, &cloud);
    }
    g_fx_stock = stock;
    g_fx_cloud = cloud;
    g_fx_profiles = true;
}

static void fx_enter_cloud() {
    std::lock_guard<std::recursive_mutex> lk(g_fx_profile_lock);
    fx_ensure_profiles();
    bool marker = access(FX_ACTIVE_PATH, F_OK) == 0;
    if (!marker) {
        fx_capture_service(&g_fx_stock);
        fx_write_profile(FX_STOCK_PATH, &g_fx_stock);
    }
    FILE *mf = fopen(FX_ACTIVE_PATH, "wb");
    if (mf) { fputs("1\n", mf); fclose(mf); }
    fx_apply_service(&g_fx_cloud);
    logline("fx enter cloud dsee=%d/%d/%d dn=%d eq=%d/%d dc=%d/%d vinyl=%d/%d",
            g_fx_cloud.dsee_custom, g_fx_cloud.dsee_generic, g_fx_cloud.dsee_mode,
            g_fx_cloud.dn, g_fx_cloud.eq_on, g_fx_cloud.eq_select,
            g_fx_cloud.dc_on, g_fx_cloud.dc_type, g_fx_cloud.vinyl_on,
            g_fx_cloud.vinyl_type);
}

static void fx_leave_cloud() {
    std::lock_guard<std::recursive_mutex> lk(g_fx_profile_lock);
    fx_ensure_profiles();
    fx_capture_service(&g_fx_cloud);
    fx_write_profile(FX_CLOUD_PATH, &g_fx_cloud);
    fx_apply_service(&g_fx_stock);
    unlink(FX_ACTIVE_PATH);
    logline("fx leave cloud stock dsee=%d/%d dn=%d eq=%d/%d dc=%d/%d vinyl=%d/%d",
            g_fx_stock.dsee_custom, g_fx_stock.dsee_generic, g_fx_stock.dn,
            g_fx_stock.eq_on, g_fx_stock.eq_select, g_fx_stock.dc_on,
            g_fx_stock.dc_type, g_fx_stock.vinyl_on, g_fx_stock.vinyl_type);
}

static void fx_boot_recover() {
    if (access(FX_ACTIVE_PATH, F_OK) != 0) return;
    std::lock_guard<std::recursive_mutex> lk(g_fx_profile_lock);
    FxState stock{};
    if (fx_read_profile(FX_STOCK_PATH, &stock)) {
        fx_apply_service(&stock);
        logline("fx boot recovered stock profile");
    }
    unlink(FX_ACTIVE_PATH);
}

static void fx_render_state(const FxState *s, char *out, size_t cap) {
    char eqb[256];
    size_t used = 0;
    for (int i = 0; i < 10; i++) {
        int n = snprintf(eqb + used, sizeof eqb - used, "%s%d", i ? "," : "", s->eq[i] / 2);
        if (n > 0) used += (size_t)n;
        if (used >= sizeof eqb) break;
    }
    int enabled = (s->dsee_custom || s->dsee_generic) ? 1 : 0;
    int eq = (s->eq_on && s->eq_select == FX_EQ10) ? 1 : 0;
    snprintf(out, cap,
             "{\"mode\":0,\"sourceRate\":0,\"kbps\":0,\"outputRate\":0,\"enabled\":%d,"
             "\"dn\":%d,\"eq\":%d,\"dc\":%d,\"vinyl\":%d,"
             "\"dcFilter\":%d,\"vinylType\":%d,\"dseeMode\":%d,\"eqBands\":[%s],"
             "\"sourceDirect\":%d,\"walkman\":1,\"isolated\":1}\n",
             enabled, s->dn, eq, s->dc_on, s->vinyl_on,
             s->dc_type, s->vinyl_type, s->dsee_mode, eqb, s->source_direct);
}

static void fx_status_json(char *out, size_t cap) {
    std::lock_guard<std::recursive_mutex> lk(g_fx_profile_lock);
    fx_ensure_profiles();
    fx_render_state(&g_fx_cloud, out, cap);
}

static void fx_http_reply(int fd, const char *body) {
    char hdr[256];
    size_t n = strlen(body);
    int h = snprintf(hdr, sizeof hdr,
                     "HTTP/1.0 200 OK\r\nContent-Type: application/json\r\n"
                     "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: %zu\r\n\r\n",
                     n);
    if (h > 0) send(fd, hdr, (size_t)h, MSG_NOSIGNAL);
    send(fd, body, n, MSG_NOSIGNAL);
}

static void fx_handle(int fd, const char *req) {
    char line[1280];
    size_t i = 0;
    while (req[i] && req[i] != '\r' && req[i] != '\n' && i + 1 < sizeof line) {
        line[i] = req[i]; i++;
    }
    line[i] = 0;
    std::lock_guard<std::recursive_mutex> lk(g_fx_profile_lock);
    fx_ensure_profiles();
    const char *path = !strncmp(line, "GET ", 4) ? line + 4 : line;

    if (!strncmp(path, "/r256-raw", 9)) {
        FxState service{};
        fx_capture_service(&service);
        char body[1024];
        fx_render_state(&service, body, sizeof body);
        fx_http_reply(fd, body);
        return;
    }

    bool changed = false;
    FxState &c = g_fx_cloud;
    if (!strncmp(path, "/r256-dsee", 10)) {
        int on = fx_qint(line, "on", -1);
        if (on >= 0) {
            c.dsee_custom = on ? 1 : 0;
            c.dsee_generic = on ? 1 : 0;
            c.source_direct = 0;
            c.clear_audio = 0;
            c.tone_on = 0;
            changed = true;
        }
    } else if (!strncmp(path, "/r256-direct", 12)) {
        int on = fx_qint(line, "on", -1);
        if (on >= 0) {
            c.source_direct = on ? 1 : 0;
            changed = true;
        }
    } else if (!strncmp(path, "/r256-fx", 8)) {
        int v = fx_qint(line, "dn", -1);
        if (v >= 0) c.dn = v ? 1 : 0, changed = true;
        v = fx_qint(line, "eq", -1);
        if (v >= 0) {
            c.eq_on = v ? 1 : 0;
            if (v) c.eq_select = FX_EQ10;
            changed = true;
        }
        v = fx_qint(line, "dc", -1);
        if (v >= 0) c.dc_on = v ? 1 : 0, changed = true;
        v = fx_qint(line, "vinyl", -1);
        if (v >= 0) c.vinyl_on = v ? 1 : 0, changed = true;
        if (changed) {
            c.source_direct = 0;
            c.clear_audio = 0;
            c.tone_on = 0;
        }
    } else if (!strncmp(path, "/r256-type", 10)) {
        const char *kp = strstr(line, "kind=");
        int v = fx_qint(line, "value", -1);
        if (kp && v >= 0) {
            char kind[24] = {0};
            sscanf(kp + 5, "%23[^& \r\n]", kind);
            if (!strcmp(kind, "dsee")) {
                c.dsee_mode = fx_clamp(v, 0, 4);
                changed = true;
            } else if (!strcmp(kind, "dc")) {
                c.dc_type = fx_clamp(v, 0, 5);
                changed = true;
            } else if (!strcmp(kind, "vinyl")) {
                c.vinyl_type = fx_clamp(v, 0, 3);
                changed = true;
            }
        }
    } else if (!strncmp(path, "/r256-eq", 8)) {
        int band = fx_qint(line, "band", -1);
        int v = fx_qint(line, "value", -1000);
        if (band >= 0 && band < 10 && v != -1000) {
            c.eq[band] = fx_clamp(v, -10, 10) * 2;
            changed = true;
        }
    }
    if (changed) {
        if (g_cloud.load()) fx_apply_service(&c);
        fx_write_profile(FX_CLOUD_PATH, &c);
    }
    char body[1024];
    fx_render_state(&c, body, sizeof body);
    fx_http_reply(fd, body);
}

static void start_fx_http() {
    fx_boot_recover();
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { logline("fx http socket failed errno=%d", errno); return; }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(18756);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, reinterpret_cast<struct sockaddr *>(&a), sizeof a) < 0 ||
        listen(fd, 4) < 0) {
        logline("fx http bind failed errno=%d", errno);
        close(fd);
        return;
    }
    std::thread([fd]() {
        for (;;) {
            int c = accept(fd, nullptr, nullptr);
            if (c < 0) {
                if (errno == EINTR) continue;
                logline("fx http accept failed errno=%d", errno);
                break;
            }
            struct timeval tv{2, 0};
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
            char req[2048];
            size_t used = 0;
            while (used + 1 < sizeof req) {
                ssize_t n = recv(c, req + used, sizeof req - 1 - used, 0);
                if (n <= 0) break;
                used += (size_t)n;
                req[used] = 0;
                if (strstr(req, "\r\n\r\n")) break;
            }
            if (used) {
                req[used] = 0;
                fx_handle(c, req);
            }
            close(c);
        }
    }).detach();
    logline("fx http ready port=18756");
}

static int build_cloud_sequence(const char *path) {
    std::string uri(path);
    int fmt = psu::psk::FileUtil::GetFormatFromFilename(uri);
    if (fmt < 0) {
        std::string ext = uri_extension(uri);
        if (!ext.empty()) fmt = psu::psk::FileUtil::GetFormatFromFilename("/dummy" + ext);
    }
    if (fmt < 0) return -1;
    std::string json = "{\"uri\":\"/\",\"format\":-1,\"children\":[{\"uri\":\"";
    json += json_escape(uri);
    json += "\",\"format\":";
    json += std::to_string(fmt);
    json += "}]}";
    psu::NodeJsonUtil<psu::UriInfo, psu::UriInfoPolicy> util;
    auto node = util.ConvJsonStringToNode(json);
    if (!node) return -2;
    auto nts = std::make_shared<psu::NodeTrackSequence<psu::UriInfo>>(
        std::move(node), 0,
        std::function<void(psu::UpdateReason, int)>([](psu::UpdateReason, int) {}));
    std::shared_ptr<pl::TrackSequence> seq(
        nts, reinterpret_cast<pl::TrackSequence *>(nts.get()));
    g_cloud_nts = nts;
    g_cloud_seq = seq;
    return 0;
}

// The stock app's low-level queue is a NodeTrackSequence<UriInfo> (the same
// concrete sequence type used above). Keep the low-level queue in sync when
// the worker removes the just-deleted track; the high-level app model sees the
// sequence's callback update, not an All Songs rebuild.
struct OpaqueNode {
    unsigned char bytes[32];
};

static void *node_sequence_vtable() {
    static std::mutex m;
    static void *cached = nullptr;
    std::lock_guard<std::mutex> lk(m);
    if (cached) return cached;
    const std::string uri = "/contents/MUSIC/zx300-queue-probe.flac";
    const int fmt = psu::psk::FileUtil::GetFormatFromFilename(uri);
    std::string json = "{\"uri\":\"/\",\"format\":-1,\"children\":[{\"uri\":\"";
    json += json_escape(uri);
    json += "\",\"format\":";
    json += std::to_string(fmt);
    json += "}]}";
    psu::NodeJsonUtil<psu::UriInfo, psu::UriInfoPolicy> util;
    auto node = util.ConvJsonStringToNode(json);
    if (!node) return nullptr;
    auto nts = std::make_shared<psu::NodeTrackSequence<psu::UriInfo>>(
        std::move(node), 0,
        std::function<void(psu::UpdateReason, int)>([](psu::UpdateReason, int) {}));
    cached = *reinterpret_cast<void **>(nts.get());
    return cached;
}

static bool stock_is_node_sequence(void *seq) {
    if (!seq) return false;
    void *ref = node_sequence_vtable();
    if (!ref) return false;
    return *reinterpret_cast<void **>(seq) == ref;
}

static std::shared_ptr<pl::TrackSequence> stock_sequence_copy() {
    std::lock_guard<std::mutex> lk(g_lock);
    return g_stock_seq;
}

static bool remove_node_id(psu::Node<psu::UriInfo>& node, unsigned int target) {
    auto *vec = *reinterpret_cast<std::vector<OpaqueNode> **>(&node);
    if (!vec) return false;
    for (size_t i = 0; i < vec->size(); ++i) {
        OpaqueNode &child = (*vec)[i];
        unsigned int cid = 0;
        std::memcpy(&cid, child.bytes + 0xc, sizeof(cid));
        if (cid == target) {
            vec->erase(vec->begin() + static_cast<std::ptrdiff_t>(i));
            // A subtree may have shifted in the vector. Re-link its parent
            // pointers; the leaf case is a no-op for the tracks themselves.
            for (size_t j = i; j < vec->size(); ++j) {
                auto *cn = reinterpret_cast<psu::Node<psu::UriInfo> *>((*vec)[j].bytes);
                cn->ConnectToParent(&node);
            }
            return true;
        }
        auto *cn = reinterpret_cast<psu::Node<psu::UriInfo> *>(child.bytes);
        if (remove_node_id(*cn, target)) return true;
    }
    return false;
}

static int stock_mark_now(unsigned int *id_out) {
    if (g_cloud.load()) return -1;
    auto stock = stock_sequence_copy();
    if (!stock || !stock_is_node_sequence(stock.get())) return -2;
    psu::NodeTrackSequence<psu::UriInfo> *nts =
        reinterpret_cast<psu::NodeTrackSequence<psu::UriInfo> *>(stock.get());
    unsigned int id = 0;
    nts->GetCurrentIndexes(nullptr, nullptr, &id);
    if (!id) return -3;
    g_stock_mark_id.store(id);
    g_stock_mark_valid.store(true);
    *id_out = id;
    return 0;
}

static int stock_remove_marked(unsigned int *id_out, int *item_out) {
    if (g_cloud.load()) return -1;
    if (!g_stock_mark_valid.load()) return -2;
    unsigned int target = g_stock_mark_id.load();
    auto stock = stock_sequence_copy();
    if (!stock || !stock_is_node_sequence(stock.get())) return -3;
    psu::NodeTrackSequence<psu::UriInfo> *nts =
        reinterpret_cast<psu::NodeTrackSequence<psu::UriInfo> *>(stock.get());
    bool removed = false;
    int rc = nts->EditNode(std::function<int(psu::Node<psu::UriInfo>&, int)>(
        [target, &removed](psu::Node<psu::UriInfo>& root, int) {
            removed = remove_node_id(root, target);
            return removed ? 0 : 1;
        }));
    if (!removed) return rc ? -4 : -5;
    g_stock_mark_valid.store(false);
    int item = -1;
    unsigned int id = 0;
    nts->GetCurrentIndexes(&item, nullptr, &id);
    if (item_out) *item_out = item;
    if (id_out) *id_out = id;
    return 0;
}

static void stock_info_reply(int fd) {
    auto stock = stock_sequence_copy();
    void *seq = stock.get();
    bool match = stock_is_node_sequence(seq);
    int item = -1;
    unsigned int id = 0;
    if (match) {
        psu::NodeTrackSequence<psu::UriInfo> *nts =
            reinterpret_cast<psu::NodeTrackSequence<psu::UriInfo> *>(seq);
        nts->GetCurrentIndexes(&item, nullptr, &id);
    }
    reply(fd,
          "OK stock=%p vt=%p ref=%p match=%d cur=%d total=%d item=%d id=%u cloud=%d mark=%u valid=%d\n",
          seq, seq ? *reinterpret_cast<void **>(seq) : nullptr,
          node_sequence_vtable(), match ? 1 : 0, g_cur.load(), g_total.load(), item, id,
          g_cloud.load() ? 1 : 0, g_stock_mark_id.load(), g_stock_mark_valid.load() ? 1 : 0);
}

// Stock ZX300/Walkman One uses NodeTrackSequence<EntryId>, a different
// instantiation from the UriInfo sequence in libPlayerServiceClientUtil.
// Node<EntryId> is 20 bytes (+0 child container, +4 index, +8 parent,
// +0xc id, +0x10 ContentsDBEntryId). Containers hold a vector of these
// nodes plus a vector of 12-byte virtual-position entries whose first word
// is the node index. The stock EditNode callback is the object at +0x38,
// published at sequence+0x48.
struct StockNode20 {
    void *container;
    uint32_t index;
    void *parent;
    uint32_t id;
    uint32_t entry;
};
struct StockMap12 {
    uint32_t node_index;
    uint32_t node_index2;
    uint32_t position;
};
static_assert(sizeof(StockNode20) == 20, "stock Node<EntryId> must be 20 bytes");
static_assert(sizeof(StockMap12) == 12, "stock position map must be 12 bytes");

static std::vector<StockNode20> *stock_node_vec(void *container) {
    return container ? reinterpret_cast<std::vector<StockNode20> *>(container) : nullptr;
}

static std::vector<StockMap12> *stock_map_vec(void *container) {
    return container ? reinterpret_cast<std::vector<StockMap12> *>(
                           reinterpret_cast<char *>(container) + 0xc)
                     : nullptr;
}

static StockNode20 *stock_root_node(pl::TrackSequence *stock) {
    if (!stock) return nullptr;
    return *reinterpret_cast<StockNode20 **>(reinterpret_cast<char *>(stock) + 8);
}

static StockNode20 *stock_find_node_in_container(void *container, uint32_t target) {
    std::vector<StockNode20> *nodes = stock_node_vec(container);
    if (!nodes) return nullptr;
    for (StockNode20 &n : *nodes) {
        if (n.id == target) return &n;
        if (n.container) {
            StockNode20 *found = stock_find_node_in_container(n.container, target);
            if (found) return found;
        }
    }
    return nullptr;
}

static StockNode20 *stock_find_node(pl::TrackSequence *stock, uint32_t target) {
    StockNode20 *root = stock_root_node(stock);
    if (!root) return nullptr;
    if (root->id == target) return root;
    return root->container ? stock_find_node_in_container(root->container, target) : nullptr;
}

static StockNode20 *stock_find_entry_in_container(void *container, uint32_t entry) {
    std::vector<StockNode20> *nodes = stock_node_vec(container);
    if (!nodes) return nullptr;
    for (StockNode20 &n : *nodes) {
        if (!n.container && n.entry == entry) return &n;
        if (n.container) {
            StockNode20 *found = stock_find_entry_in_container(n.container, entry);
            if (found) return found;
        }
    }
    return nullptr;
}

static StockNode20 *stock_find_entry(pl::TrackSequence *stock, uint32_t entry) {
    StockNode20 *root = stock_root_node(stock);
    if (!root) return nullptr;
    if (!root->container && root->entry == entry) return root;
    return root->container ? stock_find_entry_in_container(root->container, entry) : nullptr;
}

static bool stock_build_path(void *container, uint32_t target, std::vector<int> &path) {
    std::vector<StockNode20> *nodes = stock_node_vec(container);
    if (!nodes) return false;
    std::vector<StockMap12> *map = stock_map_vec(container);
    if (map && !map->empty()) {
        for (size_t i = 0; i < map->size(); ++i) {
            uint32_t physical = (*map)[i].node_index;
            if (physical >= nodes->size()) continue;
            StockNode20 &n = (*nodes)[physical];
            path.push_back(static_cast<int>(i));
            if (n.id == target) return true;
            if (n.container && stock_build_path(n.container, target, path)) return true;
            path.pop_back();
        }
    } else {
        for (size_t i = 0; i < nodes->size(); ++i) {
            StockNode20 &n = (*nodes)[i];
            path.push_back(static_cast<int>(i));
            if (n.id == target) return true;
            if (n.container && stock_build_path(n.container, target, path)) return true;
            path.pop_back();
        }
    }
    return false;
}

static void stock_collect_entries(void *container, std::vector<uint32_t> &out) {
    std::vector<StockNode20> *nodes = stock_node_vec(container);
    if (!nodes) return;
    std::vector<StockMap12> *map = stock_map_vec(container);
    if (map && !map->empty()) {
        for (size_t i = 0; i < map->size(); ++i) {
            uint32_t physical = (*map)[i].node_index;
            if (physical >= nodes->size()) continue;
            StockNode20 &n = (*nodes)[physical];
            if (n.container) stock_collect_entries(n.container, out);
            else out.push_back(n.entry);
        }
    } else {
        for (StockNode20 &n : *nodes) {
            if (n.container) stock_collect_entries(n.container, out);
            else out.push_back(n.entry);
        }
    }
}

static int stock_write_cache() {
    std::shared_ptr<pl::TrackSequence> stock = stock_sequence_copy();
    if (!stock) return -1;
    std::recursive_mutex *mutex =
        reinterpret_cast<std::recursive_mutex *>(reinterpret_cast<char *>(stock.get()) + 0x1c);
    std::lock_guard<std::recursive_mutex> lk(*mutex);
    StockNode20 *root = stock_root_node(stock.get());
    if (!root || !root->container) return -2;
    std::vector<uint32_t> entries;
    stock_collect_entries(root->container, entries);
    const char *final_path = "/cache/MusicPlayerNode.json";
    const char *tmp_path = "/cache/MusicPlayerNode.json.remix.tmp";
    FILE *f = fopen(tmp_path, "w");
    if (!f) return -4;
    fprintf(f, "{\n \"children\": [\n  {\n   \"children\": [\n");
    for (size_t i = 0; i < entries.size(); ++i) {
        fprintf(f, "%s    {\n     \"id\": %u\n    }", i ? ",\n" : "", entries[i]);
    }
    fprintf(f, "\n   ],\n   \"id\": 0\n  }\n ],\n \"id\": 0\n}\n");
    fflush(f);
    fsync(fileno(f));
    if (fclose(f) != 0) {
        remove(tmp_path);
        return -5;
    }
    chown(tmp_path, 100, 100);
    chmod(tmp_path, 0600);
    if (rename(tmp_path, final_path) != 0) {
        remove(tmp_path);
        return -6;
    }
    return 0;
}

static int stock_tree_mark(uint32_t *id_out) {
    if (g_cloud.load()) return -1;
    std::shared_ptr<pl::TrackSequence> stock = stock_sequence_copy();
    if (!stock) return -2;
    std::recursive_mutex *mutex =
        reinterpret_cast<std::recursive_mutex *>(reinterpret_cast<char *>(stock.get()) + 0x1c);
    std::lock_guard<std::recursive_mutex> lk(*mutex);
    uint32_t id = *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(stock.get()) + 0x18);
    if (!id) return -3;
    StockNode20 *node = stock_find_node(stock.get(), id);
    g_stock_mark_id.store(id);
    g_stock_mark_entry.store(node ? node->entry : 0);
    g_stock_mark_valid.store(true);
    *id_out = id;
    return 0;
}

static int stock_tree_remove(uint32_t *id_out) {
    if (g_cloud.load()) return -1;
    if (!g_stock_mark_valid.load()) return -2;
    uint32_t target = g_stock_mark_id.load();
    uint32_t target_entry = g_stock_mark_entry.load();
    std::shared_ptr<pl::TrackSequence> stock = stock_sequence_copy();
    if (!stock) return -3;
    std::recursive_mutex *mutex =
        reinterpret_cast<std::recursive_mutex *>(reinterpret_cast<char *>(stock.get()) + 0x1c);
    std::lock_guard<std::recursive_mutex> lk(*mutex);
    StockNode20 *node = stock_find_node(stock.get(), target);
    if (!node && target_entry) node = stock_find_entry(stock.get(), target_entry);
    if (!node) {
        // Reaching the end of a folder/album queue makes the stock app build
        // the next playback queue.  The old node is then simply gone; keep
        // the new queue's cache in sync and treat the removal as complete.
        logline("stock target absent id=%u entry=%u; queue changed", target, target_entry);
        int cache_rc = stock_write_cache();
        if (cache_rc != 0) logline("stock cache write rc=%d", cache_rc);
        g_stock_mark_valid.store(false);
        uint32_t current =
            *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(stock.get()) + 0x18);
        if (id_out) *id_out = current;
        return 0;
    }
    if (!node->parent) return -5;
    StockNode20 *parent = reinterpret_cast<StockNode20 *>(node->parent);
    void *container = parent->container;
    std::vector<StockNode20> *nodes = stock_node_vec(container);
    std::vector<StockMap12> *map = stock_map_vec(container);
    if (!nodes || !map) return -6;
    int physical = -1;
    for (size_t i = 0; i < nodes->size(); ++i) {
        if (&(*nodes)[i] == node) {
            physical = static_cast<int>(i);
            break;
        }
    }
    if (physical < 0) return -7;

    // Remove every virtual-position entry that pointed at this physical node.
    for (size_t i = map->size(); i-- > 0;) {
        if ((*map)[i].node_index == static_cast<uint32_t>(physical)) {
            map->erase(map->begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    for (size_t i = 0; i < map->size(); ++i) {
        StockMap12 &e = (*map)[i];
        if (e.node_index > static_cast<uint32_t>(physical)) --e.node_index;
        if (e.node_index2 > static_cast<uint32_t>(physical)) --e.node_index2;
        e.position = static_cast<uint32_t>(i);
    }
    nodes->erase(nodes->begin() + physical);
    for (size_t i = 0; i < nodes->size(); ++i) {
        (*nodes)[i].index = static_cast<uint32_t>(i);
    }

    uint32_t current =
        *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(stock.get()) + 0x18);
    std::vector<int> path;
    StockNode20 *root = stock_root_node(stock.get());
    if (!root) return -8;
    std::vector<uint32_t> remaining;
    if (root->container) stock_collect_entries(root->container, remaining);
    if (remaining.empty()) {
        current = 0;
        *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(stock.get()) + 0x18) = 0;
        path.clear();
    } else if (root->id != current) {
        path.clear();
        if (!root->container || !stock_build_path(root->container, current, path)) return -9;
    }
    std::vector<int> *pathvec =
        reinterpret_cast<std::vector<int> *>(reinterpret_cast<char *>(stock.get()) + 0xc);
    pathvec->assign(path.begin(), path.end());

    int cache_rc = stock_write_cache();
    if (cache_rc != 0) logline("stock cache write rc=%d", cache_rc);

    // This is the TrackSequence constructor's UpdateReason callback. The
    // reference EditNode calls vtable slot +0x18 on the callback at +0x48.
    void *callback = *reinterpret_cast<void **>(reinterpret_cast<char *>(stock.get()) + 0x48);
    if (callback) {
        void **vt = *reinterpret_cast<void ***>(callback);
        if (vt && vt[6]) {
            using CallbackFn = void (*)(void *, int *, int *);
            CallbackFn fn = reinterpret_cast<CallbackFn>(vt[6]);
            int reason = 0;
            int value = 0;
            fn(callback, &reason, &value);
        }
    }
    g_stock_mark_valid.store(false);
    if (id_out) *id_out = current;
    return 0;
}

static int stock_notify_reason(int reason, int value) {
    if (g_cloud.load()) return -1;
    std::shared_ptr<pl::TrackSequence> stock = stock_sequence_copy();
    if (!stock) return -2;
    std::recursive_mutex *mutex =
        reinterpret_cast<std::recursive_mutex *>(reinterpret_cast<char *>(stock.get()) + 0x1c);
    std::lock_guard<std::recursive_mutex> lk(*mutex);
    void *callback = *reinterpret_cast<void **>(reinterpret_cast<char *>(stock.get()) + 0x48);
    if (!callback) return -3;
    void **vt = *reinterpret_cast<void ***>(callback);
    if (!vt || !vt[6]) return -4;
    using CallbackFn = void (*)(void *, int *, int *);
    int r = reason;
    int v = value;
    reinterpret_cast<CallbackFn>(vt[6])(callback, &r, &v);
    return 0;
}

static void stock_tree_info_reply(int fd) {
    std::shared_ptr<pl::TrackSequence> stock = stock_sequence_copy();
    if (!stock) {
        reply(fd, "ERR no_stock\n");
        return;
    }
    std::recursive_mutex *mutex =
        reinterpret_cast<std::recursive_mutex *>(reinterpret_cast<char *>(stock.get()) + 0x1c);
    std::lock_guard<std::recursive_mutex> lk(*mutex);
    StockNode20 *root = stock_root_node(stock.get());
    uint32_t id = *reinterpret_cast<uint32_t *>(reinterpret_cast<char *>(stock.get()) + 0x18);
    std::vector<int> *path =
        reinterpret_cast<std::vector<int> *>(reinterpret_cast<char *>(stock.get()) + 0xc);
    void *cb = *reinterpret_cast<void **>(reinterpret_cast<char *>(stock.get()) + 0x48);
    reply(fd, "OK stock=%p vt=%p root=%p id=%u path=%d path0=%d path1=%d cb=%p mark=%u valid=%d\n",
          stock.get(), *reinterpret_cast<void **>(stock.get()), root, id,
          path ? static_cast<int>(path->size()) : -1,
          path && path->size() > 0 ? (*path)[0] : -1,
          path && path->size() > 1 ? (*path)[1] : -1, cb, g_stock_mark_id.load(),
          g_stock_mark_valid.load() ? 1 : 0);
}

static int take_over(const char *path) {
    std::lock_guard<std::mutex> op(g_op);
    void *target = g_target.load();
    if (!target) return -10;
    if (!g_real_setseq) return -11;
    std::shared_ptr<pl::TrackSequence> stock;
    bool was_cloud = g_cloud.load();
    {
        std::lock_guard<std::mutex> lk(g_lock);
        if (!was_cloud) {
            stock = g_stock_seq;
            g_stock_cur.store(g_cur.load());
            g_stock_total.store(g_total.load());
        }
    }
    if (!stock && !was_cloud) return -12;
    int rc = build_cloud_sequence(path);
    if (rc != 0) return rc;
    auto cloud = g_cloud_seq;
    bool had_cloud = was_cloud;
    if (!had_cloud) fx_enter_cloud();
    g_cloud.store(true);
    int src = g_real_setseq(target, cloud);
    logline("takeover path=%s setseq=%d", path, src);
    if (src != 0) {
        if (!had_cloud) { fx_leave_cloud(); g_cloud.store(false); }
        return -20;
    }
    ps::PlayController *ctrl = reinterpret_cast<ps::PlayController *>(target);
    int pause_rc, play_rc;
    {
        BridgeCallGuard guard;
        pause_rc = ctrl->ChangePlayState(pl::playstate_t::Pause);
        play_rc = pause_rc == 0 ? ctrl->ChangePlayState(pl::playstate_t::Play) : -1;
    }
    logline("takeover pause=%d play=%d", pause_rc, play_rc);
    if (pause_rc != 0 || play_rc != 0) {
        if (!had_cloud) { fx_leave_cloud(); g_cloud.store(false); }
        return -21;
    }
    g_cloud_paused.store(false);
    return 0;
}

static int restore_stock() {
    std::lock_guard<std::mutex> op(g_op);
    void *target = g_target.load();
    std::shared_ptr<pl::TrackSequence> stock;
    {
        std::lock_guard<std::mutex> lk(g_lock);
        stock = g_stock_seq;
    }
    if (!target || !stock || !g_real_setseq) return -10;
    if (!g_cloud.load()) return 0;
    int src = g_real_setseq(target, stock);
    ps::PlayController *ctrl = reinterpret_cast<ps::PlayController *>(target);
    int pause_rc;
    {
        BridgeCallGuard guard;
        pause_rc = src == 0 ? ctrl->ChangePlayState(pl::playstate_t::Pause) : -1;
    }
    int cur = g_stock_cur.load();
    if (pause_rc == 0 && cur >= 0) ctrl->SeekTime(pl::media_origin_t::Begin, cur);
    logline("restore setseq=%d pause=%d seek=%d", src, pause_rc, cur);
    if (src != 0 || pause_rc != 0) return -21;
    fx_leave_cloud();
    {
        std::lock_guard<std::mutex> lk(g_lock);
        g_cloud.store(false);
        g_cloud_paused.store(true);
    }
    return 0;
}

static int cloud_pause(bool paused) {
    std::lock_guard<std::mutex> op(g_op);
    void *target = g_target.load();
    if (!target) return -10;
    ps::PlayController *ctrl = reinterpret_cast<ps::PlayController *>(target);
    int rc;
    {
        BridgeCallGuard guard;
        rc = ctrl->ChangePlayState(paused ? pl::playstate_t::Pause : pl::playstate_t::Play);
    }
    if (rc == 0) g_cloud_paused.store(paused);
    logline("pause=%d rc=%d", paused ? 1 : 0, rc);
    return rc;
}

static int cloud_seek(int ms) {
    std::lock_guard<std::mutex> op(g_op);
    void *target = g_target.load();
    if (!target) return -10;
    ps::PlayController *ctrl = reinterpret_cast<ps::PlayController *>(target);
    bool resume = !g_cloud_paused.load();
    int rc = 0;
    BridgeCallGuard guard;
    if (resume) {
        rc = ctrl->ChangePlayState(pl::playstate_t::Pause);
        if (rc == 0) g_cloud_paused.store(true);
    }
    if (rc == 0) {
        ctrl->SeekTime(pl::media_origin_t::Begin, ms);
        if (resume) {
            rc = ctrl->ChangePlayState(pl::playstate_t::Play);
            if (rc == 0) g_cloud_paused.store(false);
        }
    }
    logline("seek=%d rc=%d", ms, rc);
    return rc;
}

// The headphones own the Bluetooth volume.  The 3.5 mm level is the codec
// master, but the A2DP encoder is upstream of that attenuator, so the jack
// control cannot change Bluetooth playback.  The sink is driven over AVRCP
// instead.  SetCurrentVolume is inert on this hardware; the step methods work
// and the sink reports its real level through OnNotifyChangeVolume.  Walk the
// sink toward the requested level, waiting for each report so the result is
// closed-loop.  This is deliberately separate from the wired ALSA path.
static std::atomic<int> g_bt_sink{-1};
struct BtVolumeListener {
    virtual ~BtVolumeListener() {}
    virtual void OnNotifyAvSrcConnectionStatus(const void *, const void *, const void *) {}
    virtual void OnNotifyAvrcpConnectionStatus(const void *, const void *, const void *) {}
    virtual void OnNotifyConnectInformation(const void *, const void *, const void *) {}
    virtual void OnNotifyAvrcpGetPlayStatus(const void *, const void *, const void *) {}
    virtual void OnNotifyAvrcpGetMediaAttribute(const void *, const void *, const void *) {}
    virtual void OnNotifyError(const void *, const void *, const void *) {}
    virtual void NotifyConfigiration(const void *, const void *, const void *) {}
    virtual void OnNotifySoundStatus(const void *, const void *, const void *) {}
    virtual void OnNotifyChangeVolume(const unsigned char &v) { g_bt_sink.store((int)v); }
    virtual void OnNotifyUpdateCapabilities(const void *, const void *, const void *) {}
};

static BtVolumeListener g_bt_listener;
static void *g_bt_client = nullptr;
static std::atomic<bool> g_bt_listener_ready{false};
static std::atomic<bool> g_bt_worker{false};
static std::atomic<int> g_bt_target{-1};

static void *bt_slot(void *obj, int index) {
    void **vptr = *reinterpret_cast<void ***>(obj);
    return vptr[index];
}

static void *bt_client(void) {
    if (g_bt_client) return g_bt_client;
    /* The app's loader does not resolve this Sony service library for a
     * preloaded object, even though the app itself maps it and the library
     * sits in its namespace.  dlopen it explicitly instead of carrying it as
     * DT_NEEDED. */
    const char *sym = "_ZN3pst8services33BtTransmitterServiceClientFactory14CreateInstanceEv";
    void *fn = dlsym(RTLD_DEFAULT, sym);
    if (!fn) {
        static void *handle = nullptr;
        if (!handle) {
            handle = dlopen("/system/vendor/sony/lib/libBtTransmitterService.so", RTLD_NOW | RTLD_GLOBAL);
            if (!handle) {
                static bool logged = false;
                if (!logged) { logged = true; logline("volume bt dlopen failed: %s", dlerror()); }
                return nullptr;
            }
        }
        fn = dlsym(handle, sym);
    }
    if (!fn) {
        logline("volume bt factory missing");
        return nullptr;
    }
    try {
        typedef void *(*FnCreate)(void);
        g_bt_client = ((FnCreate)fn)();
    } catch (...) {
        g_bt_client = nullptr;
    }
    if (!g_bt_client) logline("volume bt client unavailable");
    return g_bt_client;
}

static bool bt_listener_start(void) {
    if (g_bt_listener_ready.load()) return true;
    void *client = bt_client();
    if (!client) return false;
    try {
        typedef int (*FnAdd)(void *, void *, const std::string *);
        std::string key;
        int rc = ((FnAdd)bt_slot(client, 39))(client, (void *)&g_bt_listener, &key);
        if (rc == 0) {
            g_bt_listener_ready.store(true);
            logline("volume bt listener ready");
            return true;
        }
        logline("volume bt listener failed rc=%d", rc);
    } catch (...) {
        logline("volume bt listener threw");
    }
    return false;
}

static bool bt_step(bool up) {
    if (!g_bt_client) return false;
    try {
        typedef int (*Fn0)(void *);
        int rc = ((Fn0)bt_slot(g_bt_client, up ? 17 : 16))(g_bt_client);
        if (rc == 0) logline("volume bt step failed dir=%d", up ? 1 : -1);
        return rc != 0;
    } catch (...) {
        return false;
    }
}

static int g_bt_observed = -2;
static void bt_observed_write(int sink) {
    if (sink < 0 || sink > 127 || sink == g_bt_observed) return;
    char temp[160];
    snprintf(temp, sizeof temp, "%s.new", BT_OBSERVED_PATH);
    FILE *f = fopen(temp, "w");
    if (!f) return;
    fprintf(f, "%d\n", sink);
    if (!fclose(f)) {
        if (rename(temp, BT_OBSERVED_PATH) == 0) g_bt_observed = sink;
    }
}

static void bt_volume_worker(void) {
    int last_target = -1;
    int last_dir = 0;
    int steps = 0;
    bool probe_up = true;
    while (true) {
        int sink = g_bt_sink.load();
        if (sink >= 0) bt_observed_write(sink);
        int target = g_bt_target.load();
        if (target < 0) {
            last_target = -1;
            usleep(50000);
            continue;
        }
        if (!bt_client()) {
            usleep(500000);
            continue;
        }
        if (!g_bt_listener_ready.load() && !bt_listener_start()) {
            usleep(500000);
            continue;
        }
        if (target != last_target) {
            last_target = target;
            last_dir = 0;
            steps = 0;
            probe_up = (target * 127 + 60) / 120 >= 64;
        }
        int target_sink = (target * 127 + 60) / 120;
        if (sink < 0) {
            /* Give a just-registered listener a moment to replay the sink
             * level before poking it with a step. */
            if (steps == 0) {
                usleep(500000);
                sink = g_bt_sink.load();
                if (sink >= 0) { bt_observed_write(sink); continue; }
            }
            /* Registration does not always replay the current sink level.  A
             * single step makes the sink answer with OnNotifyChangeVolume. */
            if (steps >= 6) {
                logline("volume bt cannot read sink target=%d", target);
                g_bt_target.store(-1); last_target = -1;
                continue;
            }
            bt_step(probe_up);
            last_dir = probe_up ? 1 : -1;
            probe_up = !probe_up;
            steps++;
            logline("volume bt probe target=%d dir=%d", target, last_dir);
            usleep(400000);
            continue;
        }
        int delta = target_sink - sink;
        if (delta == 0) {
            if (g_bt_target.load() == target) {
                logline("volume bt reached target=%d sink=%d", target, sink);
                g_bt_target.store(-1); last_target = -1;
            }
            usleep(50000);
            continue;
        }
        int dir = delta > 0 ? 1 : -1;
        if (last_dir != 0 && dir != last_dir) {
            /* The previous step crossed the target.  Stop on the reached
             * step instead of stepping back and oscillating forever. */
            if (g_bt_target.load() == target) {
                logline("volume bt passed target=%d sink=%d", target, sink);
                g_bt_target.store(-1); last_target = -1;
            }
            usleep(50000);
            continue;
        }
        if (steps >= 40) {
            logline("volume bt step limit target=%d sink=%d", target, sink);
            g_bt_target.store(-1); last_target = -1;
            continue;
        }
        logline("volume bt step target=%d sink=%d dir=%d", target, sink, dir);
        if (!bt_step(dir > 0)) {
            logline("volume bt step failed target=%d sink=%d", target, sink);
            g_bt_target.store(-1); last_target = -1;
            continue;
        }
        last_dir = dir;
        steps++;
        usleep(180000);
    }
}

static void bt_volume_start(void) {
    bool expected = false;
    if (g_bt_worker.compare_exchange_strong(expected, true)) {
        std::thread(bt_volume_worker).detach();
    }
}

static int cloud_volume(int level) {
    if (level < 0 || level > 120) return -1;
    g_bt_target.store(level);
    bt_volume_start();
    logline("volume bt target=%d", level);
    return 0;
}

extern "C" void handle_bridge_command(int fd, const char *cmd) {
    if (!strcmp(cmd, "STATUS")) {
        status_reply(fd);
        return;
    }
    if (!strncmp(cmd, "TAKEOVER ", 9)) {
        int rc = take_over(cmd + 9);
        reply(fd, rc == 0 ? "OK\n" : "ERR takeover=%d\n", rc);
        return;
    }
    if (!strcmp(cmd, "RESTORE")) {
        int rc = restore_stock();
        reply(fd, rc == 0 ? "OK\n" : "ERR restore=%d\n", rc);
        return;
    }
    if (!strncmp(cmd, "PAUSE ", 6)) {
        int rc = cloud_pause(atoi(cmd + 6) != 0);
        reply(fd, rc == 0 ? "OK\n" : "ERR pause=%d\n", rc);
        return;
    }
    if (!strncmp(cmd, "PLAY", 4)) {
        int rc = cloud_pause(false);
        reply(fd, rc == 0 ? "OK\n" : "ERR play=%d\n", rc);
        return;
    }
    if (!strncmp(cmd, "SEEK ", 5)) {
        int rc = cloud_seek(atoi(cmd + 5));
        reply(fd, rc == 0 ? "OK\n" : "ERR seek=%d\n", rc);
        return;
    }
    if (!strncmp(cmd, "VOLUME ", 7)) {
        int rc = cloud_volume(atoi(cmd + 7));
        reply(fd, rc == 0 ? "OK\n" : "ERR volume=%d\n", rc);
        return;
    }
    if (!strcmp(cmd, "STOCKINFO")) {
        stock_tree_info_reply(fd);
        return;
    }
    if (!strcmp(cmd, "STOCKMARK")) {
        uint32_t id = 0;
        int rc = stock_tree_mark(&id);
        reply(fd, rc == 0 ? "OK id=%u\n" : "ERR stockmark=%d\n", rc == 0 ? id : (uint32_t)rc);
        return;
    }
    if (!strcmp(cmd, "STOCKREMOVE")) {
        uint32_t id = 0;
        int rc = stock_tree_remove(&id);
        reply(fd, rc == 0 ? "OK id=%u\n" : "ERR stockremove=%d\n",
              rc == 0 ? id : (uint32_t)rc);
        return;
    }
    if (!strncmp(cmd, "STOCKNOTIFY ", 12)) {
        int reason = 0, value = 0;
        sscanf(cmd + 12, "%d %d", &reason, &value);
        int rc = stock_notify_reason(reason, value);
        reply(fd, rc == 0 ? "OK\n" : "ERR stocknotify=%d\n", rc);
        return;
    }
    if (!strcmp(cmd, "STOCKCACHE")) {
        int rc = stock_write_cache();
        reply(fd, rc == 0 ? "OK\n" : "ERR stockcache=%d\n", rc);
        return;
    }
    reply(fd, "ERR unknown\n");
}

__attribute__((constructor)) static void bridge_loaded(void) {
    unlink(BT_OBSERVED_PATH);
    logline("bridge loaded uid=%d", (int)getuid());
}
