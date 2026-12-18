/* Build as a host test with tests/include and the DRM headers. */
#define main opwrp_main
#include "../src/opwrp-menu.c"
#undef main
#include <assert.h>

static int channel[2];
static const unsigned char sample[32] = {0x1f, 0x20, 0x3a, 0x40};
static void start(void) {
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, channel) == 0);
    consent.peer = channel[0];
    consent.state = CONSENT_READING;
    consent.deadline = 4000;
    assert(send(channel[1], sample, sizeof(sample), 0) == 32);
    consent_poll(1000);
    assert(consent.state == CONSENT_SHOWING && !consent.allow);
    assert(!memcmp(consent.sha256, sample, 32));
}
static void expect(int decision) {
    char reply = 0;
    assert(recv(channel[1], &reply, 1, MSG_DONTWAIT) == 1 && reply == decision);
    if (decision == 'Y') {
        assert(consent.state == CONSENT_RESULT);
        assert(send(channel[1], "G", 1, 0) == 1);
        consent_poll(2505);
    }
    assert(consent.state == CONSENT_IDLE && consent.peer == -1 && !consent.allow);
    close(channel[1]);
}
int main(void) {
    consent_listen();
    assert(consent.server >= 0);
    start();
    assert(consent_key(nav_key, 1200) && !consent.allow);
    assert(consent_key(select_key, 1300) && consent.state == CONSENT_SHOWING);
    assert(consent_key(select_key, 2200));
    expect('N');
    start();
    assert(consent_key(nav_key, 2000) && consent.allow);
    assert(consent_key(select_key, 2500));
    expect('Y');
    assert(consent_key(select_key, 2600));
    assert(!consent_key(select_key, 3300));
    start();
    assert(consent_move(2200) && consent.allow);
    consent_poll(61000);
    expect('N');
    start();
    consent_move(2000);
    close(channel[1]);
    consent_poll(2100);
    assert(consent.state == CONSENT_IDLE && !consent.allow);
    start();
    assert(send(channel[1], sample, 32, 0) == 32);
    consent_poll(2200);
    expect('N');
    start();
    consent_move(2200);
    consent_key(select_key, 61000);
    expect('N');
    close(consent.server);
    puts("PASS default denial, debounce, one approval, timeout, unplug and duplicate request");
}
