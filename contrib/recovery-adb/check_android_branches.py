#!/usr/bin/env python3
"""Exercise changed AOSP branches with simulated return codes, without a device.

Pass the root of a trusted Android 14 checkout with the paired patch applied.
Only compile source that you trust. This test never executes an Android shell.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

root=Path(sys.argv[1]) if len(sys.argv)>1 else Path('.')
dir_=root/'packages/modules/adb/daemon'
main=(dir_/'main.cpp').read_text(encoding="utf-8")
shell=(dir_/'shell_service.cpp').read_text(encoding="utf-8")

def section(text,start,end,after=''):
    i=text.index(start,text.index(after))
    return text[i:text.index(end,i)]

drop=section(main,'static bool should_drop_privileges()', 'static void drop_privileges(')
auth=section(main, '#if defined(__ANDROID__)', '// Our external storage path','adbd_cloexec_auth_socket();')
child=section(shell, '#ifdef __ANDROID_RECOVERY__', 'if (command_.empty())', 'close_on_exec(child_error_sfd);')
assert 'LOG(FATAL)' not in child
assert 'selinux_android_setcon' in child
prelude=r"""
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#define __ANDROID__ 1
#define __ANDROID_RECOVERY__ 1
#define AID_SHELL 2000
static bool auth_required=false;
static int u, e, enforced, con_error, transition_error, attempts;
static const char* domain;
static std::string message;
static int fake_uid() { return u; }
static int fake_euid() { return e; }
static int security_getenforce() { return enforced; }
static int getcon(char** out) {
    *out = const_cast<char*>(domain);
    return con_error ? -1 : 0;
}
static void freecon(char*) {}
static int selinux_android_setcon(const char* label) {
    assert(!strcmp(label, "u:r:shell:s0"));
    attempts++;
    errno=transition_error;
    return transition_error ? -1 : 0;
}
static const int child_error_sfd=42;
static void WriteFdExactly(int fd,const char* s) {
    assert(fd==child_error_sfd);
    message+=s;
}
struct Stopped {};
[[noreturn]] static void mock_exit(int status) { assert(status==1); throw Stopped{}; }
#define _Exit mock_exit
#define getuid fake_uid
#define geteuid fake_euid
"""
code=prelude + drop + '\nstatic void configure_auth() {\n' + auth + '\n}\nstatic void check_child() {\n' + child + r"""
}
static void trial(const char* name,int uid,int effective,int selinux,const char* ctx,int status,int seterr,bool ok,int calls) {
    u=uid; e=effective; enforced=selinux; domain=ctx; con_error=status; transition_error=seterr;
    attempts=0;message.clear();
    bool returned=false;
    try { check_child(); returned=true; } catch (const Stopped&) {}
    assert(returned==ok && attempts==calls);
    if (!ok) assert(!message.empty());
    if (seterr) assert(message.find(strerror(seterr))!=std::string::npos);
    printf("PASS %s\n",name);
}
int main() {
    configure_auth();
    assert(auth_required);
    assert(should_drop_privileges());
    puts("PASS recovery requests host authentication and privilege drop");
    const char* a="u:r:adbd:s0";
    trial("success path",2000,2000,1,a,0,0,true,1);
    trial("context change denied",2000,2000,1,a,0,EACCES,false,1);
    trial("invalid context",2000,2000,1,a,0,EINVAL,false,1);
    trial("context read failed",2000,2000,1,a,1,0,false,0);
    trial("no context",2000,2000,1,nullptr,0,0,false,0);
    trial("unexpected context",2000,2000,1,"u:r:other:s0",0,0,false,0);
    trial("wrong UID",0,2000,1,a,0,0,false,0);
    trial("wrong effective UID",2000,0,1,a,0,0,false,0);
    trial("permissive",2000,2000,0,a,0,0,false,0);
    trial("unknown SELinux state",2000,2000,-1,a,0,0,false,0);
}
"""
with tempfile.TemporaryDirectory() as t:
    src=Path(t)/'check.cpp'
    src.write_text(code,encoding="utf-8")
    exe=Path(t)/'check'
    subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror',str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
