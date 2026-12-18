/* OPWRP recovery screens. */
#include "font.h"

#define ROWS 3
#define ROW_TOP 104
#define ROW_PITCH 39
#define BH 33
#define BX 78
#define BW 310
#define STATUS_Y 225
#define LOG_X 100
#define LOG_W 266
#define LOG_COLS 42     /* characters per log line (scale 1: 6 px per character) */
#define LOG_PITCH 11
#define LOG_Y 243
#define LOG_H 171
#define LOG_LINES 15
#define ACCENT 0x35D0C2
#define DIM 0x5E9B98

static void present(void);

static void header(void) {
    rect(0, 0, W, H, 0x05090D);
    /* Kept inside the 466x466 circle: this outline fits the chord at its top edge. */
    rrect(139, 20, 188, 60, 18, 0x10242A);
    rrect(143, 24, 180, 52, 15, 0x05090D);
    text("OPWRP", W / 2, 42, 4, ACCENT);
    text("ONEPLUS WATCH RECOVERY", W / 2, 91, 1, 0x8AB4BA);
}

static void status_line(const char *s, int y) { /* at most 22 characters at scale 2 stay inside the round panel */
    int sc = text_w(s, 2) <= 262 ? 2 : 1;
    text(s, W / 2, y, sc, DIM);
}

struct item { const char *label; int act, arg, enabled; };

/* verbose window: the newest line last, at most LOG_LINES lines of LOG_COLS characters, already upper case */
static void draw_log(const char *const *ln, int n) {
    rrect(LOG_X, LOG_Y, LOG_W, LOG_H, 10, 0x18383C);
    rrect(LOG_X + 1, LOG_Y + 1, LOG_W - 2, LOG_H - 2, 9, 0x070D11);
    if (n > LOG_LINES) { ln += n - LOG_LINES; n = LOG_LINES; }
    for (int i = 0; i < n; i++)
        text_left(ln[i], LOG_X + 7, LOG_Y + 9 + i * LOG_PITCH + LOG_PITCH / 2, 1, i == n - 1 ? 0xE5F3F4 : 0x729194);
}

static void draw_menu(const struct item *it, int n, int sel, int top, const char *status, const char *const *log, int nlog) {
    header();
    for (int k = 0; k < ROWS && top + k < n; k++) {
        int i = top + k, on = (i == sel), y = ROW_TOP + k * ROW_PITCH;
        rrect(BX, y, BW, BH, 13, on ? ACCENT : 0x18383C);
        if (!on) rrect(BX + 2, y + 2, BW - 4, BH - 4, 11, 0x091115);
        text(it[i].label, W / 2, y + BH / 2, 3, on ? 0x041013 : it[i].enabled ? 0xE5F3F4 : 0x52676B);
    }
    if (n > ROWS) { /* scroll bar: track + thumb, right of the buttons */
        int th = ROWS * ROW_PITCH - 6, bh = th * ROWS / n, by = ROW_TOP + (th - bh) * top / (n - ROWS);
        rect(BX + BW + 12, ROW_TOP, 4, th, 0x17262A);
        rect(BX + BW + 12, by, 4, bh, ACCENT);
    }
    status_line(status, STATUS_Y);
    draw_log(log, nlog);
    present();
}

static void draw_lines(const char *const *ln, int n, const char *status) { /* info page: n lines of at most 22 characters */
    header();
    for (int i = 0; i < n; i++) text(ln[i], W / 2, 126 + i * 30, 2, 0xE6F7DC);
    status_line(status, 396);
    present();
}
