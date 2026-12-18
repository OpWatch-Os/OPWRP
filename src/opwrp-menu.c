/* OPWRP recovery menu for OnePlus Watch 3 (OPWWE251).
 * Offline/experimental: display handoff, key map, AVB acceptance and BCB
 * behavior must be checked on the exact A.165 device before any flash.
 * KEY_POWER selects; KEY_VOLUMEDOWN (crown click) navigates.
 * Only the standard 32-byte BCB command field is read or cleared. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include "ui.h"

#define BUILD "OPWRP-EXP1"
#define STOCK "/system/bin/recovery"
#define WD_FILE "/tmp/opwrp_watchdog"
#define MAXIN 8
#define LBITS (sizeof(long) * 8)
#define DEFAULT_PIXEL_FORMAT 0x34324258u

enum { A_WEAROS, A_STOCK, A_SIDELOAD, A_BOOTLOADER, A_FASTBOOTD, A_INFO, A_OFF };
enum { S_MAIN, S_INFO };

static int sim, real_inputs, keylog, hang_s, nin, disp_tries;
static int idle_s = 120, slack_s = 45, stuck_s = 20, grace_s = 60, cap_s = 3000, batt_min = 15;
static int display_attempts = 3, pixel_swap_rb = 1;
static int nav_key = KEY_VOLUMEDOWN, select_key = KEY_POWER, usb_fastbootd;
static int wheel_step = 30, wheel_invert, wheel_recoil_max = 1;
static int wheel_idle_ms = 120, wheel_recoil_window_ms = 350;
static off_t bcb_offset;
static uint32_t pixel_format = DEFAULT_PIXEL_FORMAT;
static char drm_device[64] = "/dev/dri/card0";
static const char *misc_path, *wd_path = WD_FILE, *dump_dir, *keys;
static const char *config_path = "/system/etc/opwrp.conf";
static const char *batt_dir = "/sys/class/power_supply/battery";
static long t0, last_input, notice_until;
static int wd_fd = -1;
static int log_fd = -1;
static char notice_buf[64], bcb_in[24];
static int dirty = 1;

/* ---------------- verbose window: ring of the last lines, upper case, hard-wrapped to the window width ---------------- */
#define RING_N 48
static char ring[RING_N][LOG_COLS + 1];
static int ring_n; /* lines ever added; the newest is ring[(ring_n - 1) % RING_N] */

static void ring_add(const char *s) {
    int first = 1;
    while (*s || first) {
        char *d = ring[ring_n++ % RING_N];
        int n = 0;
        if (!first) { d[n++] = ' '; d[n++] = ' '; }
        for (; *s && n < LOG_COLS; s++) d[n++] = *s >= 'a' && *s <= 'z' ? *s - 32 : (*s >= ' ' && *s < 127) ? *s : '?';
        d[n] = 0;
        first = 0;
    }
    dirty = 1;
}

static int ring_view(const char **p, int max) { /* the last max lines, oldest first */
    int n = ring_n < max ? ring_n : max;
    for (int i = 0; i < n; i++) p[i] = ring[(ring_n - n + i) % RING_N];
    return n;
}

static long mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
static long mono(void) { return mono_ms() / 1000; }

/* ---------------- misc: standard bootloader_message.command only ---------------- */
static int misc_fd(void) {
    static const char *c[] = {"/dev/block/bootdevice/by-name/misc", "/dev/block/by-name/misc", 0};
    if (misc_path) return open(misc_path, O_RDWR | (sim ? O_CREAT : 0) | O_CLOEXEC, 0600);
    if (sim) return -1;
    for (int i = 0; c[i]; i++) { int fd = open(c[i], O_RDWR); if (fd >= 0) return fd; }
    return -1;
}

static int misc_read(off_t off, void *b, size_t n) {
    int fd = misc_fd();
    if (fd < 0) return -1;
    ssize_t r = pread(fd, b, n, off);
    close(fd);
    return r == (ssize_t)n ? 0 : -1;
}

static int misc_write_command(const void *b, size_t n) {
    int fd = misc_fd();
    if (fd < 0) return -1;
    if (n > 32) n = 32;
    ssize_t written = pwrite(fd, b, n, bcb_offset);
    int result = written == (ssize_t)n && fsync(fd) == 0 ? 0 : -1;
    close(fd);
    return result;
}

static void emit(const char *fmt, va_list ap) {
    char msg[200], m[240], r[240];
    vsnprintf(msg, sizeof msg, fmt, ap);
    long sec = mono() - t0;
    int n = snprintf(m, sizeof m, "[%ld] %s\n", sec, msg);
    if (n >= (int)sizeof m) { n = sizeof m - 1; m[n - 1] = '\n'; }
    fwrite(m, 1, n, stderr);
    if (!sim) {
        if (log_fd < 0) log_fd = open("/tmp/opwrp.log", O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
        if (log_fd >= 0) write(log_fd, m, n);
    }
    snprintf(r, sizeof r, "%ld %s", sec, msg);
    ring_add(r);
}

static void flog(const char *fmt, ...) { va_list ap; va_start(ap, fmt); emit(fmt, ap); va_end(ap); }
static void vlog(const char *fmt, ...) { va_list ap; va_start(ap, fmt); emit(fmt, ap); va_end(ap); }

static int bcb_clear_command(void) {
    const char command[32] = {0};
    int result = misc_write_command(command, sizeof command);
    if (result != 0)
        flog("BCB command clear failed at offset %lld: errno=%d", (long long)bcb_offset, errno);
    return result;
}

static int bcb_clear_or_confirm(void) {
    char command[32];
    if (bcb_clear_command() == 0) return 1;
    if (misc_read(bcb_offset, command, sizeof command) != 0) return 0;
    return command[0] == '\0';
}

static void load_config(void) {
    FILE *file = fopen(config_path, "r");
    if (!file) return;

    char line[128];
    while (fgets(line, sizeof line, file)) {
        char key[48], value[64];
        if (sscanf(line, " %47[^=]=%63s", key, value) != 2) continue;
        if (strcmp(key, "nav_key") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed == 0) nav_key = -1;
            else if (parsed > 0 && parsed <= KEY_MAX) nav_key = (int)parsed;
        } else if (strcmp(key, "select_key") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed > 0 && parsed <= KEY_MAX) select_key = (int)parsed;
        } else if (strcmp(key, "wheel_step") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed >= 1 && parsed <= 1000) wheel_step = (int)parsed;
        } else if (strcmp(key, "wheel_invert") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed == 0 || parsed == 1) wheel_invert = (int)parsed;
        } else if (strcmp(key, "wheel_recoil_max") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed >= 0 && parsed <= 10) wheel_recoil_max = (int)parsed;
        } else if (strcmp(key, "wheel_idle_ms") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed >= 10 && parsed <= 1000) wheel_idle_ms = (int)parsed;
        } else if (strcmp(key, "wheel_recoil_window_ms") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed >= wheel_idle_ms && parsed <= 2000) wheel_recoil_window_ms = (int)parsed;
        } else if (strcmp(key, "bcb_command_offset") == 0) {
            long long parsed = strtoll(value, NULL, 0);
            if (parsed >= 0 && parsed <= 0x10000) bcb_offset = (off_t)parsed;
        } else if (strcmp(key, "drm_device") == 0) {
            snprintf(drm_device, sizeof drm_device, "%s", value);
        } else if (strcmp(key, "drm_fourcc") == 0) {
            unsigned long parsed = strtoul(value, NULL, 0);
            if (parsed <= UINT32_MAX) pixel_format = (uint32_t)parsed;
        } else if (strcmp(key, "pixel_swap_rb") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed == 0 || parsed == 1) pixel_swap_rb = (int)parsed;
        } else if (strcmp(key, "display_attempts") == 0) {
            long parsed = strtol(value, NULL, 0);
            if (parsed >= 1 && parsed <= 5) display_attempts = (int)parsed;
        }
    }
    fclose(file);
}

/* ---------------- environment ---------------- */
static int rd(const char *p, char *buf, int n) {
    int fd = open(p, O_RDONLY);
    if (fd < 0) return -1;
    int r = read(fd, buf, n - 1);
    close(fd);
    if (r < 0) return -1;
    buf[r] = 0;
    while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == ' ')) buf[--r] = 0;
    return r;
}

static int batt(int *charging) {
    char b[32], s[32] = {0}, p[96];
    snprintf(p, sizeof p, "%s/capacity", batt_dir);
    if (rd(p, b, sizeof b) < 0) return -1;
    snprintf(p, sizeof p, "%s/status", batt_dir);
    rd(p, s, sizeof s);
    *charging = (s[0] == 'C' || s[0] == 'F');
    return atoi(b);
}

/* ---------------- watchdog: heartbeat file written by the menu, read by the init-supervised deadman ---------------- */
static void beat(int pinned) {
    static int err_logged;
    if (wd_fd < 0) wd_fd = open(wd_path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
    if (wd_fd < 0) { if (!err_logged++) flog("beat: cannot open %s errno=%d", wd_path, errno); return; }
    char b[64];
    int n = snprintf(b, sizeof b, "%012ld %012ld %d\n", mono(), last_input + idle_s + slack_s, pinned);
    pwrite(wd_fd, b, n, 0);
}

/* The deadman stands down for a pinned session (the stock recovery, which clears the BCB itself and reboots on its own). Two bad
 * readings in a row are needed, so a torn read of the heartbeat file never reboots the watch. When this returns, init reboots. */
static int deadman_main(void) {
    long start = mono();
    int bad = 0;
    flog("deadman armed: idle %d+%ds, stuck %ds, grace %ds, cap %ds, battery %d%%", idle_s, slack_s, stuck_s, grace_s, cap_s, batt_min);
    for (;; sleep(1)) {
        char b[64] = {0};
        long hb = 0, dl = 0, now = mono();
        int pin = 0, ch = 1, cap;
        const char *why = 0;
        int have = rd(wd_path, b, sizeof b) > 0 && sscanf(b, "%ld %ld %d", &hb, &dl, &pin) == 3;
        if (have && pin) { bad = 0; continue; }
        if (!have) { if (now - start > grace_s) why = "no menu heartbeat"; }
        else if (now - hb > stuck_s) why = "menu stuck or gone";
        else if (now > dl) why = "idle deadline";
        if (!why && now - start > cap_s) why = "session cap";
        if (!why && (cap = batt(&ch)) >= 0 && cap <= batt_min && !ch) why = "low battery";
        bad = why ? bad + 1 : 0;
        if (bad >= 2) {
            flog("DEADMAN: %s -> clearing the BCB, init reboots", why);
            if (!bcb_clear_or_confirm()) {
                flog("watchdog will not reboot because BCB command state is unknown");
                bad = 0;
                continue;
            }
            return 0;
        }
    }
}

/* ---------------- display: stock minui sequence (legacy DRM calls only), see the header comment ---------------- */
struct fbuf { uint32_t handle, pitch, fb_id; uint64_t size; uint32_t *map; };
static int drm_fd = -1, cur, flip_logged;
static uint32_t crtc_id, conn_id;
static struct fbuf buf[2];
static struct drm_mode_modeinfo mode;

static int xioctl(unsigned long r, void *a) {
    int rc, tries = 0;
    do { rc = ioctl(drm_fd, r, a); } while (rc < 0 && (errno == EINTR || errno == EAGAIN) && ++tries < 50);
    return rc;
}

static void drm_close(void) {
    for (int i = 0; i < 2; i++) if (buf[i].map) munmap(buf[i].map, buf[i].size);
    memset(buf, 0, sizeof buf);
    if (drm_fd >= 0) close(drm_fd);
    drm_fd = -1;
}

static int make_fb(struct fbuf *b, int w, int h) {
    struct drm_mode_create_dumb cd;
    struct drm_mode_fb_cmd2 f;
    struct drm_mode_map_dumb md;
    memset(&cd, 0, sizeof cd); memset(&f, 0, sizeof f); memset(&md, 0, sizeof md);
    cd.width = w; cd.height = h; cd.bpp = 32;
    if (xioctl(DRM_IOCTL_MODE_CREATE_DUMB, &cd) < 0) return -1;
    f.width = w; f.height = h; f.pixel_format = pixel_format; f.handles[0] = cd.handle; f.pitches[0] = cd.pitch;
    if (xioctl(DRM_IOCTL_MODE_ADDFB2, &f) < 0) return -1;
    md.handle = cd.handle;
    if (xioctl(DRM_IOCTL_MODE_MAP_DUMB, &md) < 0) return -1;
    void *m = mmap(0, cd.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, md.offset);
    if (m == MAP_FAILED) return -1;
    memset(m, 0, cd.size);
    b->handle = cd.handle; b->pitch = cd.pitch; b->fb_id = f.fb_id; b->size = cd.size; b->map = m;
    return 0;
}

/* one attempt: open, pick the connected connector and its CRTC, two buffers, SETCRTC on a black one; on failure the device is closed */
static int drm_attempt(int n) {
    drm_fd = open(drm_device, O_RDWR | O_CLOEXEC);
    if (drm_fd < 0) { flog("display %d: open %s errno=%d", n, drm_device, errno); return -1; }
    uint32_t crtcs[8] = {0}, conns[8] = {0}, encs[8] = {0};
    struct drm_mode_card_res res;
    memset(&res, 0, sizeof res);
    xioctl(DRM_IOCTL_MODE_GETRESOURCES, &res); /* counts */
    res.count_crtcs = res.count_crtcs > 8 ? 8 : res.count_crtcs;
    res.count_connectors = res.count_connectors > 8 ? 8 : res.count_connectors;
    res.count_encoders = res.count_encoders > 8 ? 8 : res.count_encoders;
    res.crtc_id_ptr = (uintptr_t)crtcs; res.connector_id_ptr = (uintptr_t)conns; res.encoder_id_ptr = (uintptr_t)encs;
    res.fb_id_ptr = 0; res.count_fbs = 0;
    if (xioctl(DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { flog("display %d: GETRESOURCES errno=%d", n, errno); drm_close(); return -1; }

    uint32_t enc_id = 0;
    struct drm_mode_modeinfo modes[16];
    int nmodes = 0;
    conn_id = 0;
    for (uint32_t i = 0; i < res.count_connectors && !conn_id; i++) {
        struct drm_mode_get_connector probe, gc;
        uint32_t ee[8];
        memset(&probe, 0, sizeof probe); memset(&gc, 0, sizeof gc);
        probe.connector_id = conns[i];
        xioctl(DRM_IOCTL_MODE_GETCONNECTOR, &probe); /* the first pass makes the kernel probe the modes */
        gc.connector_id = conns[i];
        gc.modes_ptr = (uintptr_t)modes; gc.count_modes = probe.count_modes > 16 ? 16 : probe.count_modes;
        gc.encoders_ptr = (uintptr_t)ee; gc.count_encoders = probe.count_encoders > 8 ? 8 : probe.count_encoders;
        if (xioctl(DRM_IOCTL_MODE_GETCONNECTOR, &gc) < 0 || gc.connection != 1 || !gc.count_modes) continue;
        conn_id = conns[i]; enc_id = gc.encoder_id; nmodes = gc.count_modes > 16 ? 16 : gc.count_modes;
    }
    if (!conn_id) { flog("display %d: no connected connector with modes", n); drm_close(); return -1; }
    int sel = 0;
    for (int i = 0; i < nmodes; i++) if (modes[i].type & DRM_MODE_TYPE_PREFERRED) { sel = i; break; }
    mode = modes[sel];
    if (mode.hdisplay < W || mode.vdisplay < H) { flog("display %d: mode %ux%u is smaller than the UI", n, mode.hdisplay, mode.vdisplay); drm_close(); return -1; }

    crtc_id = 0;
    if (enc_id) {
        struct drm_mode_get_encoder e;
        memset(&e, 0, sizeof e);
        e.encoder_id = enc_id;
        if (xioctl(DRM_IOCTL_MODE_GETENCODER, &e) == 0) crtc_id = e.crtc_id;
    }
    if (!crtc_id) crtc_id = crtcs[0];
    struct drm_mode_crtc c0;
    memset(&c0, 0, sizeof c0);
    c0.crtc_id = crtc_id;
    xioctl(DRM_IOCTL_MODE_GETCRTC, &c0);
    flog("display %d: connector %u crtc %u mode %ux%u, crtc fb=%u mode_valid=%u", n, conn_id, crtc_id, mode.hdisplay, mode.vdisplay, c0.fb_id, c0.mode_valid);

    if (make_fb(&buf[0], mode.hdisplay, mode.vdisplay) < 0 || make_fb(&buf[1], mode.hdisplay, mode.vdisplay) < 0) {
        flog("display %d: buffers failed errno=%d", n, errno); drm_close(); return -1;
    }
    for (uint32_t i = 0; i < res.count_crtcs; i++) /* like the stock backend: every other CRTC off */
        if (crtcs[i] != crtc_id) { struct drm_mode_crtc o; memset(&o, 0, sizeof o); o.crtc_id = crtcs[i]; xioctl(DRM_IOCTL_MODE_SETCRTC, &o); }
    struct drm_mode_crtc sc;
    memset(&sc, 0, sizeof sc);
    sc.crtc_id = crtc_id; sc.fb_id = buf[1].fb_id; sc.set_connectors_ptr = (uintptr_t)&conn_id; sc.count_connectors = 1;
    sc.mode_valid = 1; sc.mode = mode;
    if (xioctl(DRM_IOCTL_MODE_SETCRTC, &sc) < 0) { flog("display %d: SETCRTC errno=%d", n, errno); drm_close(); return -1; }
    pitch_px = buf[0].pitch / 4; cur = 0; fb = buf[0].map; swap_rb = pixel_swap_rb;
    return 0;
}

static int display_init(void) {
    if (sim) { pitch_px = W; fb = calloc(W * H, 4); swap_rb = 0; disp_tries = 1; return 1; }
    for (int i = 0; i < 100 && access(drm_device, F_OK); i++) usleep(100000);
    for (int n = 1; n <= display_attempts; n++) {
        if (drm_attempt(n) == 0) { disp_tries = n; flog("display: ok after %d attempt(s)", n); return n; }
        beat(0);
    }
    return 0;
}

/* SETCRTC(off) + close: the lastclose then leaves the pipeline disabled, so the next user (stock recovery, bootloader) starts clean */
static void display_off(void) {
    if (drm_fd < 0) return;
    struct drm_mode_crtc off;
    memset(&off, 0, sizeof off);
    off.crtc_id = crtc_id;
    int r = xioctl(DRM_IOCTL_MODE_SETCRTC, &off);
    flog("display off: SETCRTC(off) -> %d", r);
    drm_close();
}

static void dump_frame(void) {
    static int n;
    static uint32_t last_sum;
    if (!dump_dir || n >= 40) return;
    uint32_t sum = 0;
    for (int i = 0; i < W * H; i++) sum = sum * 31 + fb[i];
    if (n && sum == last_sum) return;
    last_sum = sum;
    char p[160];
    snprintf(p, sizeof p, "%s/frame_%03d.ppm", dump_dir, n++);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) { fputc(fb[i] >> 16, f); fputc((fb[i] >> 8) & 255, f); fputc(fb[i] & 255, f); }
    fclose(f);
}

static void present(void) {
    if (sim) { dump_frame(); return; }
    if (drm_fd < 0) return;
    struct drm_mode_crtc_page_flip pf;
    memset(&pf, 0, sizeof pf);
    pf.crtc_id = crtc_id; pf.fb_id = buf[cur].fb_id; pf.flags = DRM_MODE_PAGE_FLIP_EVENT;
    int r = xioctl(DRM_IOCTL_MODE_PAGE_FLIP, &pf), e = errno;
    if (r < 0) { /* no flip: show the frame with a modeset instead */
        struct drm_mode_crtc c;
        memset(&c, 0, sizeof c);
        c.crtc_id = crtc_id; c.fb_id = buf[cur].fb_id; c.set_connectors_ptr = (uintptr_t)&conn_id; c.count_connectors = 1; c.mode_valid = 1; c.mode = mode;
        int r2 = xioctl(DRM_IOCTL_MODE_SETCRTC, &c);
        if (!flip_logged++) flog("display: page flip errno=%d, SETCRTC fallback -> %d", e, r2);
        if (r2 < 0) return;
    } else {
        struct pollfd p = {.fd = drm_fd, .events = POLLIN};
        if (poll(&p, 1, 300) > 0) { char ev[256]; read(drm_fd, ev, sizeof ev); }
    }
    cur ^= 1;
    fb = buf[cur].map;
}

/* ---------------- inputs: every non-touch key device, so a numbering difference in recovery does not matter ---------------- */
static struct pollfd pf[MAXIN];
static char inname[MAXIN][32];
static int input_is_key[MAXIN], input_is_wheel[MAXIN];
static int64_t wheel_accumulator[MAXIN], wheel_last_event_ms[MAXIN];
static int wheel_direction[MAXIN];

static void open_inputs(void) {
    for (int i = 0; i < 16 && nin < MAXIN; i++) {
        char p[32], name[32] = {0};
        unsigned long types[(EV_MAX + LBITS) / LBITS] = {0};
        unsigned long absb[(ABS_MAX + LBITS) / LBITS] = {0};
        unsigned long relb[(REL_MAX + LBITS) / LBITS] = {0};
        snprintf(p, sizeof p, "/dev/input/event%d", i);
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        memset(absb, 0, sizeof absb);
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        ioctl(fd, EVIOCGBIT(0, sizeof types), types);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof absb), absb);
        ioctl(fd, EVIOCGBIT(EV_REL, sizeof relb), relb);
        int key = (types[EV_KEY / LBITS] >> (EV_KEY % LBITS)) & 1;
        int touch = (absb[ABS_MT_POSITION_Y / LBITS] >> (ABS_MT_POSITION_Y % LBITS)) & 1;
        int wheel = (relb[REL_WHEEL / LBITS] >> (REL_WHEEL % LBITS)) & 1;
        int crown = strcmp(name, "oplus_crown") == 0 && wheel;
        flog("input event%d '%s' key=%d touch=%d wheel=%d", i, name, key, touch, wheel);
        if ((!key || touch) && !crown) { close(fd); continue; }
        pf[nin].fd = fd; pf[nin].events = POLLIN;
        snprintf(inname[nin], sizeof inname[nin], "%s", name);
        input_is_key[nin] = key && !touch;
        input_is_wheel[nin] = crown;
        nin++;
    }
}

/* ---------------- menu model ---------------- */
static struct item main_items[] = {
    {"WEAR OS", A_WEAROS, 0, 1}, {"STOCK RECOVERY", A_STOCK, 0, 1},
    {"ADB SIDELOAD", A_SIDELOAD, 0, 1}, {"FASTBOOTD USB", A_FASTBOOTD, 0, 1},
    {"BOOTLOADER", A_BOOTLOADER, 0, 1}, {"INFO", A_INFO, 0, 1},
    {"POWER OFF", A_OFF, 0, 1},
};
static int screen = S_MAIN, sel, top;

static void notice(int secs, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(notice_buf, sizeof notice_buf, fmt, ap);
    va_end(ap);
    notice_until = mono() + secs;
    dirty = 1;
}

#include "usb_consent.h"

static const char *recovery_selinux_mode(void) {
    char value[8];
    if (sim) return "SIM";
    if (rd("/sys/fs/selinux/enforce", value, sizeof value) != 1) return "UNKNOWN";
    if (value[0] == '1') return "ENFORCING";
    if (value[0] == '0') return "PERMISSIVE";
    return "UNKNOWN";
}

enum { INFO_LINES = 7 };

static void info_lines(char ln[][32], const char **p) {
    char b[32];
    int ch = 0, cap = batt(&ch), n = 0;
    long up = 0;
    if (rd("/proc/uptime", b, sizeof b) > 0) up = atol(b);
    if (cap >= 0) snprintf(ln[n], 32, "BATTERY %d%% %s", cap, ch ? "CHARGING" : "ON BATTERY"); else snprintf(ln[n], 32, "BATTERY ?");
    snprintf(ln[++n], 32, "UP %lds BUILD %s", up, BUILD);
    snprintf(ln[++n], 32, "BCB CMD %.18s", bcb_in);
    snprintf(ln[++n], 32, "DISPLAY TRY %d", disp_tries);
    snprintf(ln[++n], 32, "INPUT DEVICES %d", nin);
    snprintf(ln[++n], 32, "USB %s", usb_fastbootd ? "FASTBOOTD" : "ADB");
    snprintf(ln[++n], 32, "SELINUX %s", recovery_selinux_mode());
    for (int i = 0; i <= n; i++) p[i] = ln[i];
}

/* ---------------- leaving ---------------- */
static void leave(const char *ctl, const char *why) {
    flog("LEAVE %s (%s)", ctl, why);
    if (!bcb_clear_or_confirm()) {
        notice(5, "BCB CLEAR FAILED; EXIT CANCELLED");
        return;
    }
    display_off();
    if (sim) { flog("SIM: sys.powerctl %s", ctl); exit(0); }
    sync();
    int r = __system_property_set("sys.powerctl", ctl);
    flog("sys.powerctl '%s' -> %d", ctl, r);
    for (;;) sleep(60); /* init takes the watch down; the heartbeat has stopped, so the deadman covers a request that is not honoured */
}

static void draw(const char *status) {
    if (consent.state == CONSENT_SHOWING) { consent_draw(mono_ms()); return; }
    const char *lv[LOG_LINES];
    int nlv = ring_view(lv, LOG_LINES);
    if (screen == S_INFO) {
        char ln[INFO_LINES][32];
        const char *p[INFO_LINES];
        info_lines(ln, p);
        draw_lines(p, INFO_LINES, status);
    } else draw_menu(main_items, (int)(sizeof main_items / sizeof main_items[0]), sel, top, status, lv, nlv);
}

static void run_stock(void) {
    flog("Launching stock recovery");
    if (!bcb_clear_or_confirm()) {
        notice(5, "BCB CLEAR FAILED; EXIT CANCELLED");
        return;
    }
    beat(1);
    display_off();
    if (sim) { flog("SIM: exec %s", STOCK); exit(0); }
    execl(STOCK, "recovery", (char *)0);
    flog("exec stock failed errno=%d", errno);
    beat(0);
    if (!display_init()) leave("reboot,", "stock exec failed and no display");
    notice(4, "STOCK RECOVERY FAILED");
}

static void run_sideload(void) {
    flog("Launching stock recovery sideload");
    if (!bcb_clear_or_confirm()) {
        notice(5, "BCB CLEAR FAILED; EXIT CANCELLED");
        return;
    }
    beat(1);
    display_off();
    if (sim) {
        flog("SIM: exec %s --sideload", STOCK);
        notice(4, "SIDELOAD HANDOFF");
        return;
    }
    execl(STOCK, "recovery", "--sideload", (char *)0);
    flog("exec stock sideload failed errno=%d", errno);
    beat(0);
    if (!display_init()) leave("reboot,", "stock sideload failed and no display");
    notice(4, "STOCK SIDELOAD FAILED");
}

static void usb_set_mode(const char *mode) {
    if (sim) {
        flog("SIM: sys.usb.config=%s", mode);
        return;
    }
    int r = __system_property_set("sys.usb.config", "none");
    flog("USB disconnect request -> %d", r);
    sleep(1);
    r = __system_property_set("sys.usb.config", mode);
    flog("USB mode '%s' request -> %d", mode, r);
}

static void activate(const struct item *it) {
    switch (it->act) {
    case A_WEAROS: leave("reboot,", "wear os"); break;
    case A_STOCK: run_stock(); break;
    case A_SIDELOAD:
        run_sideload();
        break;
    case A_BOOTLOADER: leave("reboot,bootloader", "bootloader fastboot"); break;
    case A_FASTBOOTD:
        usb_fastbootd = !usb_fastbootd;
        usb_set_mode(usb_fastbootd ? "fastboot" : "adb");
        notice(4, usb_fastbootd ? "FASTBOOTD USB REQUESTED" : "ADB USB REQUESTED");
        break;
    case A_INFO:
        screen = S_INFO;
        flog("INFO screen opened");
        break;
    case A_OFF: leave("shutdown,", "power off"); break;
    }
    dirty = 1;
}

static void move_selection(int steps) {
    if (consent_move(mono_ms())) return;
    const int count = (int)(sizeof main_items / sizeof main_items[0]);
    while (steps > 0) {
        sel = (sel + 1) % count;
        steps--;
    }
    while (steps < 0) {
        sel = (sel + count - 1) % count;
        steps++;
    }
    if (sel < top) top = sel;
    if (sel >= top + ROWS) top = sel - ROWS + 1;
    dirty = 1;
}

static void on_wheel_delta(int device, int32_t delta, const char *name) {
    if (delta == 0 || wheel_step < 1) return;
    int64_t now = mono_ms();
    int64_t gap = wheel_last_event_ms[device] ? now - wheel_last_event_ms[device] : 0;
    int direction = delta > 0 ? 1 : -1;
    int magnitude = delta > 0 ? delta : -(int64_t)delta;

    if (wheel_last_event_ms[device] && gap >= wheel_idle_ms) {
        if (magnitude <= wheel_recoil_max && gap <= wheel_recoil_window_ms) {
            flog("crown recoil ignored delta=%d gap=%lldms", delta, (long long)gap);
            wheel_accumulator[device] = 0;
            wheel_direction[device] = 0;
            wheel_last_event_ms[device] = now;
            return;
        }
        wheel_accumulator[device] = 0;
        wheel_direction[device] = 0;
    }
    if (wheel_direction[device] && wheel_direction[device] != direction) {
        flog("crown direction changed; dropping partial wheel accumulator");
        wheel_accumulator[device] = 0;
    }

    wheel_direction[device] = direction;
    wheel_last_event_ms[device] = now;
    wheel_accumulator[device] += wheel_invert ? -(int64_t)delta : (int64_t)delta;

    while (wheel_accumulator[device] >= wheel_step) {
        flog("crown %s REL_WHEEL=%d: scroll down", name, delta);
        move_selection(1);
        wheel_accumulator[device] -= wheel_step;
    }
    while (wheel_accumulator[device] <= -wheel_step) {
        flog("crown %s REL_WHEEL=%d: scroll up", name, delta);
        move_selection(-1);
        wheel_accumulator[device] += wheel_step;
    }
    last_input = mono();
}

static void on_wheel_delta(int device, int32_t delta, const char *name);

static void on_key(int code, const char *dev) {
    static int logged;
    if (logged++ < (keylog ? 400 : 40)) flog("key %s code=%d", dev, code); else vlog("key %s code=%d", dev, code);
    if (keylog) return;
    last_input = mono();
    dirty = 1;
    if (consent_key(code, mono_ms())) return;
    if (screen == S_INFO) { screen = S_MAIN; return; }
    if (code == select_key) { activate(&main_items[sel]); return; }
    if (nav_key < 0 || code == nav_key) move_selection(1);
}

static const char *status_text(char *b, size_t n) {
    long left = idle_s - (mono() - last_input);
    if (mono() < notice_until) return notice_buf;
    if (screen == S_INFO) return "ANY KEY: BACK";
    if (left <= 30) { snprintf(b, n, "AUTO REBOOT IN %lds", left > 0 ? left : 0); return b; }
    return "CROWN=SCROLL  BOTTOM=SELECT";
}

static int ioption(const char *a, int *v, int *i, int argc, char **argv, const char *name) {
    if (strcmp(a, name) || *i + 1 >= argc) return 0;
    *v = atoi(argv[++*i]);
    return 1;
}

int main(int argc, char **argv) {
    int deadman = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--deadman")) deadman = 1;
        else if (!strcmp(a, "--sim")) sim = 1;
        else if (!strcmp(a, "--real-inputs")) real_inputs = 1;
        else if (!strcmp(a, "--keylog")) sim = real_inputs = keylog = 1;
        else if (!strcmp(a, "--misc") && i + 1 < argc) misc_path = argv[++i];
        else if (!strcmp(a, "--config") && i + 1 < argc) config_path = argv[++i];
        else if (!strcmp(a, "--wd") && i + 1 < argc) wd_path = argv[++i];
        else if (!strcmp(a, "--batt-dir") && i + 1 < argc) batt_dir = argv[++i];
        else if (!strcmp(a, "--dump") && i + 1 < argc) dump_dir = argv[++i];
        else if (!strcmp(a, "--keys") && i + 1 < argc) keys = argv[++i];
        else if (!strcmp(a, "--nav-key") && i + 1 < argc) nav_key = atoi(argv[++i]);
        else if (ioption(a, &idle_s, &i, argc, argv, "--idle") || ioption(a, &slack_s, &i, argc, argv, "--slack") ||
                  ioption(a, &stuck_s, &i, argc, argv, "--stuck") || ioption(a, &grace_s, &i, argc, argv, "--grace") ||
                  ioption(a, &cap_s, &i, argc, argv, "--cap") || ioption(a, &batt_min, &i, argc, argv, "--batt-min") ||
                  ioption(a, &hang_s, &i, argc, argv, "--hang")) continue;
    }
    t0 = mono();
    load_config();
    if (deadman) return deadman_main();
    consent_listen();

    flog("=== OPWRP %s pid=%d sim=%d idle=%d select-key=%d nav-key=%d wheel-step=%d invert=%d",
         BUILD, (int)getpid(), sim, idle_s, select_key, nav_key, wheel_step, wheel_invert);
    char c[32] = {0};
    if (misc_read(bcb_offset, c, 24) == 0) {
        for (int i = 0; i < 23 && c[i]; i++) bcb_in[i] = c[i] >= 'a' && c[i] <= 'z' ? c[i] - 32 : c[i] >= ' ' && c[i] < 127 ? c[i] : '?';
    }
    if (!bcb_in[0]) strcpy(bcb_in, "EMPTY");
    flog("BCB at entry: '%s'", bcb_in);
    bcb_clear_command(); /* clear only bootloader_message.command; preserve all other misc bytes */
    if (!sim) flog("ADB USB request -> %d", __system_property_set("sys.usb.config", "adb"));
    last_input = mono();
    beat(0);
    if (!display_init()) leave("reboot,", "no display");
    if (!sim || real_inputs) open_inputs();
    flog("ready: %d key device(s)", nin);

    char shown[32] = "", sb[32];
    long next_key = mono_ms() + 600, last_draw = 0;
    const char *kp = sim ? keys : NULL;
    for (;;) {
        long now = mono();
        beat(0);
        consent_poll(mono_ms());
        if (hang_s && now - t0 >= hang_s) { flog("TEST: the menu freezes"); for (;;) sleep(100); }
        if (now - last_input >= idle_s) leave("reboot,", "idle timeout");
        const char *st = status_text(sb, sizeof sb);
        if (dirty || strcmp(st, shown) || ((screen == S_INFO || consent.state == CONSENT_SHOWING) && now != last_draw)) {
            draw(st);
            snprintf(shown, sizeof shown, "%s", st);
            dirty = 0;
            last_draw = now;
        }
        if (kp && *kp && mono_ms() >= next_key) { /* --keys */
            char k = *kp++;
            int delay_ms = k == 'w' ? 1000 : *kp == '~' ? 174 : 50;
            next_key = mono_ms() + delay_ms;
            if (sim && k == 'a') {
                unsigned char sample[32];
                for (int i = 0; i < 32; i++) sample[i] = (unsigned char)i;
                consent_begin(sample, mono_ms());
            } else if (k == 'n' || k == 'v') on_key(nav_key < 0 ? KEY_VOLUMEDOWN : nav_key, "script");
            else if (k == 'p') on_key(select_key, "script");
            else if (k == '+') on_wheel_delta(0, 103, "script-crown");
            else if (k == '-') on_wheel_delta(0, -107, "script-crown");
            else if (k == '~') {
                on_wheel_delta(0, -1, "script-crown-recoil");
            } else if (k == 'd') on_wheel_delta(0, 35, "script-crown");
            else if (k == 'u') on_wheel_delta(0, -35, "script-crown");
        }
        if (poll(pf, nin, sim ? 100 : 500) <= 0) continue;
        for (int k = 0; k < nin; k++) {
            struct input_event ev[8];
            if (!(pf[k].revents & POLLIN)) continue;
            ssize_t n = read(pf[k].fd, ev, sizeof ev);
            if (n < (ssize_t)sizeof ev[0]) { static int once; if (!once++) flog("input read -> %d errno=%d (event size %d)", (int)n, errno, (int)sizeof ev[0]); continue; }
            for (int j = 0; j < n / (int)sizeof ev[0]; j++) {
                if (input_is_key[k] && ev[j].type == EV_KEY && ev[j].value == 1)
                    on_key(ev[j].code, inname[k]);
                if (input_is_wheel[k] && ev[j].type == EV_REL && ev[j].code == REL_WHEEL)
                    on_wheel_delta(k, ev[j].value, inname[k]);
            }
        }
    }
}
