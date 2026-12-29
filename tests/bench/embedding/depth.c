/* Compare steady recursive calls and repeated calls immediately after explicit
   collection. Pass initial sizes in KiB, or zero for the compiled default. */
#include "libhxl.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double us(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}
static const char text[] =
    "class Main { static function deep(n:Int):Int { if(n<=0) return 0; return 1+deep(n-1); }"
    " static function main() {} }";
static void call(HxlVM *vm, int n) {
    HxlValue a=hxl_int(n), v;
    if (!hxl_call(vm,"Main.deep",1,&a,&v) || v.kind!=HXL_INT || v.as.i32!=n) {
        fprintf(stderr, "wrong result for depth %d\n", n);
        exit(2);
    }
}
static HxlVM *make_vm(int size) {
    HxlVM *vm=hxl_new();
    if (!vm || (size && !hxl_configure_stack(vm, (size_t)size*1024,0)) ||
        !hxl_compile(vm,"Main.hx",text,sizeof text-1)) exit(3);
    call(vm,0);
    hxl_collect(vm);
    return vm;
}
int main(int argc,char **argv) {
    int sizes[2]={argc>1?atoi(argv[1]):64,argc>2?atoi(argv[2]):8};
    const int depths[]={32,128,256,512,1000,2048,8000};
    puts("round,initial_kib,depth,mode,us_per_call,extra_bytes");
    for (size_t d=0;d<sizeof depths/sizeof *depths;d++) {
        int depth=depths[d], count=240000/depth+1;
        HxlVM *vms[2]={make_vm(sizes[0]),make_vm(sizes[1])};
        for (int mode=0;mode<2;mode++) {
            for (int round=-1;round<21;round++) for (int pos=0;pos<2;pos++) {
                int ix=(round+pos+1)%2;
                HxlVM *vm=vms[ix];
                hxl_collect(vm);
                size_t base=hxl_usage(vm).memory;
                call(vm,depth);
                size_t extra=hxl_usage(vm).memory-base;
                int repeat=mode ? count/3+20 : count;
                double start=us();
                for(int i=0;i<repeat;i++) {
                    if (mode) hxl_collect(vm);
                    call(vm,depth);
                }
                double elapsed=us()-start;
                if(round>=0) printf("%d,%d,%d,%s,%.7f,%zu\n",round,sizes[ix],depth,
                    mode?"collect":"warm",elapsed/repeat,extra);
            }
        }
        hxl_free(vms[0]); hxl_free(vms[1]);
    }
}
