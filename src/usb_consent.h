/* OPWRP one-connection USB consent. No public key or hostname enters the UI. */
#pragma once
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>

#define CONSENT_ADDR "opwrp.usb.approval.v1"
#define CONSENT_MS 60000

enum consent_state { CONSENT_IDLE, CONSENT_READING, CONSENT_SHOWING, CONSENT_RESULT };
struct usb_consent {
    int server, peer;
    enum consent_state state;
    unsigned char sha256[32];
    int allow;
    long deadline, ignore_until;
};
static struct usb_consent consent = {.server = -1, .peer = -1};

static int consent_peer_ok(int fd) {
    struct ucred cred;
    socklen_t len = sizeof(cred);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) ||
        len != sizeof(cred) || cred.uid != 2000) return 0;
    char ctx[80] = {0};
    len = sizeof(ctx);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERSEC, ctx, &len) || (size_t)len >= sizeof(ctx)) return 0;
    ctx[len] = 0;
    return !strcmp(ctx, "u:r:adbd:s0");
}

static void consent_listen(void) {
    if (sim) return;
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    memcpy(addr.sun_path + 1, CONSENT_ADDR, sizeof(CONSENT_ADDR) - 1);
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0 || bind(s, (struct sockaddr *)&addr,
                      offsetof(struct sockaddr_un, sun_path) + sizeof(CONSENT_ADDR)) ||
        listen(s, 1)) {
        flog("USB approval unavailable, errno=%d", errno);
        if (s >= 0) close(s);
        return;
    }
    consent.server = s;
}

static void consent_begin(const unsigned char hash[32], long now) {
    memcpy(consent.sha256, hash, 32);
    consent.allow = 0;
    consent.state = CONSENT_SHOWING;
    consent.deadline = now + CONSENT_MS;
    consent.ignore_until = now + 800;
    dirty = 1;
}

static void consent_clear(const char *message, long now) {
    if (consent.peer >= 0) close(consent.peer);
    consent.peer = -1;
    consent.state = CONSENT_IDLE;
    consent.allow = 0;
    memset(consent.sha256, 0, sizeof(consent.sha256));
    consent.ignore_until = now + 650;
    if (message) {
        flog("%s", message);
        notice(5, "%s", message);
    }
    dirty = 1;
}

static void consent_finish(int approve, long now) {
    int yes = consent.state == CONSENT_SHOWING && approve && consent.allow &&
              now < consent.deadline && now >= consent.ignore_until;
    if (yes && consent.peer >= 0 &&
        send(consent.peer, "Y", 1, MSG_NOSIGNAL) == 1) {
        consent.state = CONSENT_RESULT;
        consent.deadline = now + 4000;
        consent.ignore_until = now + 650;
        notice(3, "CHECKING USB");
        dirty = 1;
        return;
    }
    if (consent.peer >= 0) {
        ssize_t ignored = send(consent.peer, "N", 1, MSG_NOSIGNAL);
        (void)ignored;
    }
    consent_clear(yes ? "USB REPLY FAILED" : "USB ACCESS DENIED", now);
}

/* The channel is local, one socket per request. Never block the UI or watchdog. */
static void consent_poll(long now) {
    if (consent.state != CONSENT_IDLE && now >= consent.deadline) {
        if (consent.state == CONSENT_RESULT) consent_clear("NO USB ACK", now);
        else consent_finish(0, now);
        return;
    }
    if (consent.server < 0) return;
    int fd = accept4(consent.server, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd >= 0) {
        if (consent.state != CONSENT_IDLE || usb_fastbootd || !consent_peer_ok(fd)) {
            close(fd);
        } else {
            consent.peer = fd;
            consent.state = CONSENT_READING;
            consent.deadline = now + 3000;
        }
    }
    if (consent.peer < 0) return;
    unsigned char bytes[33];
    ssize_t n = recv(consent.peer, bytes, sizeof(bytes), MSG_DONTWAIT | MSG_TRUNC);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (consent.state == CONSENT_RESULT) {
        consent_clear(n == 1 && bytes[0] == 'G' ? "USB AUTHORIZED" : "USB CLOSED", now);
    } else if (consent.state == CONSENT_READING && n == 32) consent_begin(bytes, now);
    else consent_finish(0, now);  /* EOF, malformed or duplicate */
}

static int consent_move(long now) {
    if (consent.state == CONSENT_SHOWING) {
        if (now >= consent.ignore_until && now < consent.deadline) {
            consent.allow = !consent.allow;
            dirty = 1;
        }
        return 1;
    }
    return now < consent.ignore_until;
}

static int consent_key(int code, long now) {
    if (now < consent.ignore_until) return 1;
    if (consent.state != CONSENT_SHOWING) return 0;
    if (code == select_key) consent_finish(1, now);
    else if (code == nav_key) consent_move(now);
    return 1;
}

static void consent_draw(long now) {
    rect(0, 0, W, H, 0x05090D);
    text("OPWRP", W / 2, 39, 2, ACCENT);
    text("ALLOW USB DEBUGGING?", W / 2, 82, 2, 0xF5FAFC);
    text("PC KEY  SHA256", W / 2, 117, 2, DIM);
    for (int i = 0; i < 4; i++) {
        char row[24];
        const unsigned char *p = consent.sha256 + 8*i;
        snprintf(row, sizeof(row), "%02X%02X %02X%02X %02X%02X %02X%02X",
                 p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7]);
        text(row, W / 2, 147 + 24*i, 2, 0xE5F3F4);
    }
    for (int i = 0; i < 2; i++) {
        int selected = consent.allow == i, y = 247 + 51*i;
        rrect(96, y, 274, 42, 17, selected ? ACCENT : 0x193437);
        text(i ? "ALLOW ONCE" : "DENY", W / 2, y + 21, 3,
             selected ? 0x041013 : 0xE5F3F4);
    }
    char line[32];
    long left = (consent.deadline - now + 999) / 1000;
    snprintf(line, sizeof(line), "DENY IN %ldS", left > 0 ? left : 0);
    text(line, W / 2, 369, 2, 0xFFC49A);
    text("CROWN MOVE", W / 2, 398, 2, DIM);
    text("BOTTOM SELECT", W / 2, 420, 2, DIM);
    present();
}
