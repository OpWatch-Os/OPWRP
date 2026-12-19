#!/usr/bin/env python3
"""Check the Recovery USB authorization state machine with test doubles.

Run on trusted sources. No keys, devices, emulated hosts or network needed.
"""
from pathlib import Path
import subprocess
import sys
import tempfile


def between(source, first, last):
    i = source.index(first)
    return source[i:source.index(last, i)]


root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
adb = root / "packages/modules/adb"
auth = (adb / "daemon/auth.cpp").read_text(encoding="utf-8")
main = (adb / "daemon/main.cpp").read_text(encoding="utf-8")
ffs = (adb / "daemon/usb.cpp").read_text(encoding="utf-8")
core = (adb / "adb.cpp").read_text(encoding="utf-8")
keys = between(auth, "static void IteratePublicKeys(", "\n}\n") + "\n}\n"
decision = between(auth, "void ReadDecision(", "\n}\n") + "\n}\n"
forget = between(auth, "void adbd_recovery_forget(", "\n}\n") + "\n}\n"
usb = between(main, "    bool is_usb = false;", '    LOG(INFO) << "adbd started";')
wifi = between(auth, "    auth_ctx = adbd_auth_new(&cb);", "    std::thread(").split("\n", 1)[1]
tag = between(ffs, '        transport->serial = "UsbFfs";', "        std::promise")
live = between(auth, "bool LiveUsb(", "\n}\n") + "\n}\n"
assert "adbd_recovery_forget(t)" in between(core, "void handle_offline(", "t->RunDisconnects();")
assert "adbd_recovery_signature(t," in core
assert "RSA_verify(NID_sha1" in auth and "handle_online(" not in decision
assert "if (!signed_key) return;" in auth

prelude = r"""
#include <cassert>
#include <chrono>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <vector>
#define __ANDROID__ 1
#define __ANDROID_RECOVERY__ 1
using namespace std::chrono_literals;
static bool connected;
static int usb_calls, approved;
using Clock = std::chrono::steady_clock;
#define LOG(x) Logger{}
struct Logger { void operator<<(const char*) {} };
#define F_OK 0
#define USB_FFS_ADB_EP0 "mock-endpoint"
static int access(const char*, int) { return connected ? 0 : -1; }
static void usb_init() { ++usb_calls; }
enum Type { kTransportAny, kTransportUsb };
struct atransport {
    std::string serial, auth_key;
    size_t failed_auth_attempts=0;
    Type type=kTransportAny;
    bool online=false, use_tls=false, stopped=false;
    bool kicked() const { return stopped; }
};
struct Owner { atransport* t=nullptr; atransport* get() const {return t;} };
struct Request {
    Owner owner;
    std::string key="test";
    void* event=nullptr;
    bool asked=true, verified=true;
    std::chrono::steady_clock::time_point expires;
};
static Request state;
static Request* request=&state;
static std::string wire;
enum { FDE_READ=1, FDE_TIMEOUT=8 };
static int fake_recv(int, char* out, size_t size, int) {
    memcpy(out,wire.data(),std::min(wire.size(),size));
    return static_cast<int>(wire.size());
}
#define recv fake_recv
static void fdevent_destroy(void*) {}
static void ResetRequest() {state=Request{}; state.asked=false; state.verified=false;}
static void adbd_auth_verified(atransport* t) {assert(t->auth_key=="test");approved++;}
static void adbd_notify_framework_connected_key(atransport*) {}
static int fake_send(int,const char*,size_t,int) {return 1;}
#define send fake_send
"""
post = r"""
int main() {
    IteratePublicKeys([](std::string_view){ assert(false); return false; });
    connected=false;
    assert(transport_start()==1 && usb_calls==0);
    connected=true;
    assert(transport_start()==0 && usb_calls==1);
    atransport usb;
    tag_usb(&usb);
    assert(usb.type==kTransportUsb);
    for (int i=0;i<13;i++) {
        ResetRequest();
        approved=0; state.verified=state.asked=true;
        wire="Y";
        state.owner.t=&usb;
        state.expires=std::chrono::steady_clock::now()+60s;
        int events=FDE_READ;
        usb.online=usb.use_tls=usb.stopped=false;
        tag_usb(&usb);
        if(i==1) wire="N";
        if(i==2) wire="";
        if(i==3) wire="YY";
        if(i==4) events|=FDE_TIMEOUT;
        if(i==5) state.expires-=65s;
        if(i==6) usb.online=true;
        if(i==7) usb.use_tls=true;
        if(i==8) usb.stopped=true;
        if(i==9) usb.type=kTransportAny;
        if(i==10) state.verified=false;
        if(i==11) state.asked=false;
        if(i==12) state.owner.t=nullptr;
        ReadDecision(0,events,nullptr);
        assert(approved==(i==0));
        adbd_recovery_forget(&usb);
        assert(!state.owner.get());
    }
    puts("PASS no pre-trust, USB source, proof gate, decision, timeout, disconnect");
}
"""
code = prelude + keys + live + decision + forget
code += "static void tag_usb(atransport* transport) {\n" + tag + "}\n"
code += "static int transport_start() {\n" + wifi + usb + "\n    return 0;\n}\n" + post
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / "check.cpp"
    binary = Path(tmp) / "check"
    source.write_text(code, encoding="utf-8")
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-parameter", str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
