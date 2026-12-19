#!/usr/bin/env python3
"""Check the new INFO line using a simulated filesystem. No device I/O."""
from pathlib import Path
import tempfile
import subprocess
import sys

repo=Path(sys.argv[1]) if len(sys.argv)>1 else Path('.')
s=(repo/'src/opwrp-menu.c').read_text(encoding="utf-8")
body=s[s.index("static const char *recovery_selinux_mode("):s.index("/* ---------------- leaving")]
pre=r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
static int sim, disp_tries=1, nin=2, usb_fastbootd;
static char bcb_in[24]="EMPTY";
#define BUILD "TEST"
static int batt(int *ch){*ch=1;return 75;}
static const char *mock;
static int rd(const char *p, char *buf, int n) {
    if(!strcmp(p,"/proc/uptime")) return snprintf(buf,n,"123");
    assert(!strcmp(p,"/sys/fs/selinux/enforce"));
    if(!mock) return -1;
    return snprintf(buf,n,"%s",mock);
}
'''
post=r'''
static void check(const char *value,const char *label) {
    mock=value;
    char data[INFO_LINES][32]={{0}};
    const char* lines[INFO_LINES]={0};
    info_lines(data,lines);
    assert(INFO_LINES==7 && !strcmp(lines[5],"USB ADB") && !strcmp(lines[6],label));
    // OPWRP uses 6 pixels per glyph at scale 1, plus the 2x scale.
    int hw=(int)strlen(label)*6, dy=(126+30*6)-233+8;
    assert(hw*hw+dy*dy<233*233);
    puts(label);
}
int main(void){
    check("1","SELINUX ENFORCING");
    check("0","SELINUX PERMISSIVE");
    check(NULL,"SELINUX UNKNOWN");
    check("1x","SELINUX UNKNOWN");
    check("2","SELINUX UNKNOWN");
    sim=1;
    check("1","SELINUX SIM");
}
'''
with tempfile.TemporaryDirectory() as t:
    src=Path(t)/'check.c'
    exe=Path(t)/'check'
    src.write_text(pre+body+post,encoding='utf-8')
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)