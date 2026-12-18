#!/usr/bin/env python3
"""Exercise the Recovery trust policy and transport selection with test doubles.

Run against a trusted source tree. No USB, networking, ADB keys or device needed.
The AOSP signature verifier is unchanged and outside this unit test.
"""
from pathlib import Path
import subprocess
import sys
import tempfile


def between(source, first, last):
    i = source.index(first)
    return source[i:source.index(last, i)]


root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
daemon = root / "packages/modules/adb/daemon"
auth = (daemon / "auth.cpp").read_text(encoding="utf-8")
main = (daemon / "main.cpp").read_text(encoding="utf-8")
keys = between(auth, "static void IteratePublicKeys(", "\n}\n") + "\n}\n"
reject = between(auth, "void adbd_auth_confirm_key(", "\n}\n") + "\n}\n"
usb = between(main, "    bool is_usb = false;", '    LOG(INFO) << "adbd started";')
wifi = between(auth, "    auth_ctx = adbd_auth_new(&cb);", "    std::thread(")
wifi = wifi.split("\n", 1)[1]

prelude = r"""
#include <cassert>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#define __ANDROID__ 1
#define __ANDROID_RECOVERY__ 1
static std::string test_line;
static bool readable, connected;
static int usb_calls;
namespace android::base {
bool ReadFileToString(std::string path, std::string* out) {
    assert(path == "/adb_keys");
    if (readable) *out = test_line;
    return readable;
}
}
struct atransport {
    bool kicked = false;
    int auth_id = 0;
    std::string auth_key;
    void AddDisconnect(int*) { assert(false); }
    void Kick() { kicked = true; }
};
static int adb_disconnect, auth_ctx;
static int transport_to_callback_arg(atransport*) { return 0; }
static int (*adbd_auth_prompt_user_with_id)(int, const char*, size_t, int);
static void adbd_auth_prompt_user(int, const char*, size_t, int) { assert(false); }
struct Logger { void operator<<(const char*) {} };
#define LOG(x) Logger{}
#define F_OK 0
#define USB_FFS_ADB_EP0 "mock-endpoint"
static int access(const char*, int) { return connected ? 0 : -1; }
static void usb_init() { ++usb_calls; }
"""
post = r"""
static void check(std::string line, bool exists, int expected) {
    readable = exists;
    test_line = line;
    int seen = 0;
    IteratePublicKeys([&](std::string_view item){
        assert(item == "sample info");
        ++seen;
        return false;
    });
    assert(seen == expected);
}

int main() {
    check("", false, 0);
    check("", true, 0);
    check("sample info\n", true, 1);
    check("sample info", true, 1);
    check("sample info\nother", true, 0);
    check("sample info\r\n", true, 0);
    check(std::string("sample\0info", 11), true, 0);
    atransport peer;
    adbd_auth_confirm_key(&peer);
    assert(peer.kicked);
    connected = false;
    assert(transport() == 1 && usb_calls == 0);
    connected = true;
    assert(transport() == 0 && usb_calls == 1);
}
"""
code = prelude + keys + reject + "\nstatic int transport() {\n" + wifi + usb
code += "\n    return 0;\n}\n" + post
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / "check.cpp"
    binary = Path(tmp) / "check"
    source.write_text(code, encoding="utf-8")
    subprocess.run(
        ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(binary)],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
    print("PASS single-key input, enrollment rejection and USB-only transport")
