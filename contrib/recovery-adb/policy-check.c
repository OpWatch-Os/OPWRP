/* Offline policy compatibility check for the stock Android Recovery ADB shell.
 * libsepol runs in this process only. No kernel changes and no USB transport. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sepol/policydb/services.h>

static void check(int status, const char *what) {
    if (status != 0) {
        fprintf(stderr, "cannot evaluate %s (status %d)\n", what, status);
        exit(2);
    }
}
static sepol_security_id_t sid(const char *label) {
    sepol_security_id_t id;
    check(sepol_context_to_sid(label,strlen(label)+1,&id),label);
    return id;
}
static int query(const char *from,const char *to,const char *cls,const char *perm) {
    sepol_security_class_t c;
    sepol_access_vector_t v;
    struct sepol_av_decision result={0};
    unsigned int reason=0;
    check(sepol_string_to_security_class(cls,&c),cls);
    check(sepol_string_to_av_perm(c,perm,&v),perm);
    check(sepol_compute_av_reason(sid(from),sid(to),c,v,&result,&reason),perm);
    int ok=(result.allowed & v)==v;
    printf("%s %s %s %s %s reason=%u\n",from,to,cls,perm,ok?"allowed":"denied",reason);
    return ok;
}
int main(int argc,char **argv) {
    if(argc!=2){fputs("usage: policy-check FILE\n",stderr);return 2;}
    FILE *f=fopen(argv[1],"rb");
    if(!f){perror(argv[1]);return 2;}
    check(fseek(f,0,SEEK_END),"seek");
    long n=ftell(f);
    if(n<=0||n>32*1024*1024)return 2;
    rewind(f);
    void *p=malloc(n);
    if(!p||fread(p,1,n,f)!=(size_t)n)return 2;
    fclose(f);
    check(sepol_load_policy(p,n),"libsepol policy parse");
    const char *a="u:r:adbd:s0", *s="u:r:shell:s0";
    int current=query(a,a,"process","setcurrent");
    int change=query(a,s,"process","dyntransition");
    free(p);
    return current && change ? 0 : 1;
}
