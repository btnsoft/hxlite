/* Run the same script on two VMs in one process and alternate timing order.
   Pass sizes in KiB, with 0 selecting this build's default. */
#include "libhxl.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double ms(void) {
    struct timespec t;
    timespec_get(&t,TIME_UTC);
    return t.tv_sec*1e3 + t.tv_nsec/1e6;
}
static void require(int ok, const char *where) {
    if (!ok) { fprintf(stderr,"Failed at %s\n",where); exit(1); }
}
typedef struct Runner { HxlVM *vm; HxlValue fn; } Runner;
static Runner make_vm(int kib, const char *src, size_t len) {
    Runner r = {0};
    r.vm = hxl_new();
    require(r.vm && (!kib || hxl_configure_stack(r.vm,(size_t)kib*1024,0)),"config");
    require(hxl_compile(r.vm,"Main.hx",src,len),"compile");
    require(hxl_get_static(r.vm,"Main.entry",&r.fn) && hxl_keep(r.vm,&r.fn),"entry");
    hxl_collect(r.vm);
    return r;
}
static int named(HxlVM *vm, const char *fn, int n) {
    HxlValue arg = hxl_int(n), out;
    require(hxl_call(vm,fn,1,&arg,&out) && out.kind==HXL_INT,fn);
    return out.as.i32;
}
static double sample(Runner *r, int k) {
    HxlVM *vm = r->vm;
    int repeats = k == 0 ? 5 : k == 5 ? 3 : 1;
    double total=0;
    for (int j=0;j<repeats;j++) {
        hxl_collect(vm);
        if (k==3) require(named(vm,"Main.fill",200000)==200000,"setup");
        double t=ms();
        if (k==0) {
            long long sum=0;
            for(int n=1;n<=100000;n++) {
                HxlValue a=hxl_int(n),v;
                if(!hxl_apply(vm,&r->fn,1,&a,&v) || v.kind!=HXL_INT) exit(2);
                sum+=v.as.i32;
            }
            require(sum==15000250000LL,"tick");
        } else if(k==1) require(named(vm,"Main.count",2000000)==1007994480,"count");
        else if(k==2) require(named(vm,"Main.fib",30)==832040,"fib");
        else if(k==3) require(named(vm,"Main.lists",200000)==154171236,"lists");
        else if(k==4) require(named(vm,"Main.motion",400000)==399600000,"motion");
        else require(named(vm,"Main.fill",200000)==200000,"fill");
        total+=ms()-t;
        if(k==3 || k==5) require(named(vm,"Main.clearData",0)==0,"clear");
    }
    return total/repeats;
}
int main(int argc,char **argv) {
    char src[32768];
    FILE *in=fopen("Main.hx","rb");
    require(in!=NULL,"open Main.hx");
    size_t n=fread(src,1,sizeof src,in);
    require(feof(in)&&!ferror(in),"read");
    fclose(in);
    const char *names[]={"tick","count","fib","lists","motion","fill"};
    int sizes[2]={argc>1?atoi(argv[1]):64,argc>2?atoi(argv[2]):0};
    puts("round,initial_kib,workload,ms");
    for(int batch=0;batch<4;batch++) {
        Runner vm[2];
        for(int i=0;i<2;i++) {
            int which=(i+batch)%2;
            vm[which]=make_vm(sizes[which],src,n);
        }
        for(int i=-1;i<12;i++) for(int j=0;j<6;j++) {
            int task=(i+1+j)%6;
            for(int p=0;p<2;p++) {
                int ix=(p+i+j+1+batch)%2;
                double t=sample(&vm[ix],task);
                if(i>=0) printf("%d,%d,%s,%.6f\n",batch*12+i,sizes[ix],names[task],t);
            }
        }
        for(int i=0;i<2;i++) hxl_free(vm[i].vm);
    }
    return 0;
}
