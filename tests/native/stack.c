/* Register blocks, their lifetime across C calls and suspension, and recovery
 * at a growth boundary. Tiny initial blocks force the uncommon paths. */
#include "vm.h"
#include "check.h"

/* Keep many locals live over a native call. A single frame then spans
 * more values than the entire initial block of a tiny configuration. */
#define LOCALS(k) "var x" #k "=[n];"
#define SUM(k) "+x" #k "[0]"
#define TEN(op, k) op(k##0) op(k##1) op(k##2) op(k##3) op(k##4) op(k##5) op(k##6) op(k##7) op(k##8) op(k##9)
#define SIXTY(op) TEN(op,1) TEN(op,2) TEN(op,3) TEN(op,4) TEN(op,5) TEN(op,6)

static const char program[] =
    "import sys.thread.Thread;\n"
    "extern class Host { static function collect():Void; static function back(n:Int):Int; }\n"
    "class Node { public var n:Int; public function new(i:Int) { if(i==0) { Host.collect(); n=1; }"
    " else { var child=new Node(i-1); n=child.n+1; } } }\n"
    "class Main {\n"
    " public static function test():Int return 42;\n"
    " public static function wide(n:Int):Int { " SIXTY(LOCALS) " Host.collect(); return 0" SIXTY(SUM) "; }\n"
    " public static function deep(n:Int):Int { if(n==0) return 0; return 1+deep(n-1); }\n"
    " public static function arrays(n:Int):Int { var a=[n,1]; if(n==0) {Host.collect(); return a[0];}"
    " var x=arrays(n-1); return x+a[1]; }\n"
    " public static function nodes(n:Int):Int return new Node(n).n;\n"
    " public static function closure(n:Int):Int { var step=1; var f:Int->Int=null;"
    " f=function(i:Int):Int { if(i==0) {Host.collect(); return 0;} return f(i-1)+step; }; return f(n); }\n"
    " public static function bounce(n:Int):Int { var a=[7]; return Host.back(n)+a[0]; }\n"
    " static function fail(n:Int):Int { if(n==0) { Host.collect(); throw 'expected'; } return fail(n-1)+1; }\n"
    " public static function caught(n:Int):Int { var a=[99]; try return fail(n) catch(e:String) return a[0]; }\n"
    " public static function traceDepth(n:Int):Int { try return fail(n) catch(e:haxe.Exception) return e.stack.length; }\n"
    " public static function catchLimit(n:Int):Int { try return deep(n) catch(e:Dynamic) return -7; }\n"
    " static var job:Thread; static var answer=-1;\n"
    " static function parked(n:Int):Int { var a=[1]; if(n==0) return Thread.readMessage(true);"
    " var t=parked(n-1); return a[0]+t; }\n"
    " public static function start(n:Int):Int { job=Thread.create(()->answer=parked(n)); Sys.sleep(0); return answer; }\n"
    " public static function finish():Int { job.sendMessage(7); Sys.sleep(0); return answer; }\n"
    " static function main() {} }";

static int visits;
static bool collect_inside(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n; (void)a; (void)out;
    visits++;
    CHECK(vm->stack && vm->stack->prev);
    StackBlock *top = vm->stack;
    hxl_collect(vm);
    CHECK(vm->stack == top);
    return true;
}
static bool back_inside(HxlVM *vm, void *ud, size_t n, const HxlValue *a, HxlValue *out) {
    (void)ud; (void)n;
    StackBlock *before = vm->stack;
    HxlValue arg = a[0];
    bool ok = hxl_call(vm, arg.as.i32 == 3 ? "Main.wide" : "Main.arrays", 1, &arg, out);
    CHECK(vm->stack == before && a[0].as.i32 == arg.as.i32);
    return ok;
}
static HxlVM *fresh(size_t initial, size_t max) {
    HxlVM *vm = hxl_new();
    CHECK(vm != NULL);
    if (initial || max) CHECK(hxl_configure_stack(vm, initial, max));
    CHECK(hxl_bind(vm, "Host.collect", NULL, collect_inside, NULL));
    CHECK(hxl_bind(vm, "Host.back", NULL, back_inside, NULL));
    CHECK(hxl_compile(vm, "Main.hx", program, sizeof program - 1) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0));
    return vm;
}
static bool attempt(HxlVM *vm, const char *name, int n, HxlValue *value) {
    HxlValue arg = hxl_int(n);
    return hxl_call(vm, name, n < 0 ? 0 : 1, n < 0 ? NULL : &arg, value);
}
static int result(HxlVM *vm, const char *name, int n) {
    HxlValue v = hxl_int(-100);
    bool ok = attempt(vm, name, n, &v);
    if (!ok) fprintf(stderr, "%s: %s\n", name, hxl_error(vm));
    CHECK(ok && v.kind == HXL_INT);
    CHECK(!vm->nframes && vm->stack && !vm->stack->prev);
    return v.as.i32;
}
static void grows(size_t initial) {
    HxlVM *vm = fresh(initial, 0);
    CHECK(!vm->stack);
    size_t before = hxl_usage(vm).memory;
    CHECK_INT(result(vm, "Main.test", -1), 42);
    CHECK_INT((size_t)vm->stack->capacity * sizeof(Value), initial);
    CHECK(hxl_usage(vm).memory - before < initial + (8u << 10));
    StackBlock *root = vm->stack;
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    CHECK(vm->stack == root && vm->spare_blocks);
    StackBlock *cached = vm->spare_blocks;
    size_t bytes = vm->stack_bytes;
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    CHECK(vm->spare_blocks == cached && vm->stack_bytes == bytes);
    hxl_collect(vm);
    CHECK(!vm->spare_blocks && vm->stack_bytes == sizeof(StackBlock) + initial);
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    CHECK(vm->spare_blocks && vm->stack_bytes == bytes);
    /* An ordinary allocation under pressure can reclaim the inactive blocks. */
    hxl_limit_memory(vm, hxl_usage(vm).memory + 1024);
    char text[32768];
    memset(text, 'x', sizeof text);
    HxlValue str = hxl_bytes(text, sizeof text);
    HxlValue array;
    CHECK(hxl_array(vm, &array));
    CHECK(hxl_put(vm, &array, 0, &str));
    CHECK(!vm->spare_blocks);
    hxl_limit_memory(vm, 0);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    hxl_free(vm);
}
static void automatic_stack(void) {
    HxlVM *vm = fresh(0, 0);
    CHECK(vm->stack_config.automatic && !vm->stack);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    CHECK_INT(vm->stack->capacity * sizeof(Value), 8192);
    CHECK_INT(vm->stack->limit * sizeof(Value), 16 * 1024 * 1024);
    CHECK_INT(vm->stack_config.worker * sizeof(Value), 2 * 1024 * 1024);
    hxl_collect(vm);
    CHECK_INT(vm->stack->capacity * sizeof(Value), 8192);
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    CHECK(vm->spare_blocks && vm->spare_blocks->safe > 0);
    /* An internal collection must invalidate all inactive slot prefixes.
       Only explicit host collection is allowed to exchange an idle root. */
    vm_gc(vm);
    CHECK(vm->spare_blocks != NULL);
    for (StackBlock *b = vm->spare_blocks; b; b = b->prev) CHECK(b->safe == 0);
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    CHECK_INT(vm->stack->capacity * sizeof(Value), 8192);
    hxl_limit_memory(vm, hxl_usage(vm).memory + 1024);
    hxl_collect(vm);
    CHECK(!vm->spare_blocks);
    CHECK_INT(vm->stack->capacity * sizeof(Value), 8192);
    hxl_limit_memory(vm, 0);
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    size_t live = hxl_usage(vm).memory;
    hxl_collect(vm);
    CHECK(hxl_usage(vm).memory < live);
    CHECK(!vm->spare_blocks && !vm->stack->prev && !vm->stack->origin && !vm->stack->first);
    CHECK_INT(vm->stack->capacity * sizeof(Value), 65536);
    CHECK_INT(vm->stack_bytes, sizeof(StackBlock) + 65536);
    CHECK_INT(vm->stack->limit * sizeof(Value), 16 * 1024 * 1024);
    CHECK_INT(result(vm, "Main.deep", 8000), 8000);
    CHECK(hxl_reload(vm, "Main.hx", program, sizeof program - 1, NULL));
    CHECK_INT(result(vm, "Main.test", -1), 42);
    CHECK_INT(vm->stack->capacity * sizeof(Value), 8192);
    hxl_free(vm);
}
static void edges(void) {
    HxlVM *vm = fresh(2048, 0);
    vm->gc_stress = true;
    CHECK_INT(result(vm, "Main.wide", 5), 300);
    CHECK_INT(result(vm, "Main.bounce", 3), 187);
    CHECK_INT(result(vm, "Main.arrays", 240), 240);
    CHECK_INT(result(vm, "Main.nodes", 160), 161);
    CHECK_INT(result(vm, "Main.closure", 280), 280);
    CHECK_INT(result(vm, "Main.bounce", 360), 367);
    CHECK_INT(result(vm, "Main.caught", 301), 99);
    CHECK(result(vm, "Main.traceDepth", 300) > 300);
    CHECK(visits == 8);
    vm->gc_stress = false;
    CHECK(!attempt(vm, "Main.fail", 401, NULL) && strstr(hxl_error(vm), "expected"));
    CHECK_INT(result(vm, "Main.test", -1), 42);
    hxl_limit_steps(vm, 240);
    CHECK(!attempt(vm, "Main.deep", 2000, NULL) && strstr(hxl_error(vm), "Step limit"));
    hxl_limit_steps(vm, 0);
    CHECK_INT(result(vm, "Main.deep", 2000), 2000);
    hxl_free(vm);
}
static void limits(void) {
    HxlVM *vm = fresh(0, 0);
    CHECK(!hxl_configure_stack(NULL, 0, 0));
    CHECK(!hxl_configure_stack(vm, 1024, 0));
    CHECK(!hxl_configure_stack(vm, 2049, 4096));
    CHECK(!hxl_configure_stack(vm, 4096, 2048));
    CHECK(!hxl_configure_stack(vm, 2048, SIZE_MAX));
    CHECK(!hxl_configure_stack(vm, 0, SIZE_MAX - 15));
    CHECK(hxl_configure_stack(vm, 0, 2048));
    CHECK(vm->stack_config.initial == 128);
    CHECK(hxl_configure_stack(vm, 2048, 8192));
    CHECK_INT(result(vm, "Main.deep", 45), 45);
    CHECK(!hxl_configure_stack(vm, 4096, 0));
    CHECK(!attempt(vm, "Main.deep", 1000, NULL) && strstr(hxl_error(vm), "Stack overflow"));
    CHECK_INT(result(vm, "Main.catchLimit", 1000), -7);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    CHECK(!hxl_reload(vm, "Main.hx", "class", 5, NULL));
    CHECK_INT(result(vm, "Main.catchLimit", 1000), -7);
    CHECK(hxl_reload(vm, "Main.hx", program, sizeof program - 1, NULL));
    CHECK(vm->stack->capacity == 128 && vm->stack->limit == 512);
    CHECK_INT(result(vm, "Main.catchLimit", 1000), -7);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    hxl_free(vm);
}
static void suspended(void) {
    HxlVM *vm = fresh(0, 0);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    hxl_limit_memory(vm, hxl_usage(vm).memory + 1500000);
    CHECK_INT(result(vm, "Main.start", 2600), -1);
    Thread *worker = vm->threads ? vm->threads->next : NULL;
    CHECK(worker && worker->stack && worker->stack->prev);
    StackBlock *base = worker ? worker->stack : NULL;
    while (base && base->prev) base = base->prev;
    CHECK(base && base->capacity * sizeof(Value) == 8192);
    hxl_collect(vm);
    CHECK_INT(result(vm, "Main.finish", -1), 2607);
    CHECK(vm->threads && !vm->threads->next);
    hxl_free(vm);
}
static void recovery(void) {
    HxlVM *vm = fresh(2048, 0);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    hxl_collect(vm);
    hxl_limit_memory(vm, hxl_usage(vm).memory + 2048);
    CHECK(!attempt(vm, "Main.deep", 300, NULL) && strstr(hxl_error(vm), "Out of memory"));
    hxl_limit_memory(vm, 0);
    CHECK_INT(result(vm, "Main.test", -1), 42);
    hxl_free(vm);
    /* Start from identical capacities for each injected allocation failure. */
    int failures = 0;
    for (int i = 0; i < 32; i++) {
        vm = fresh(2048, 0);
        CHECK_INT(result(vm, "Main.test", -1), 42);
        vm->mem.fail_after = i;
        HxlValue value;
        bool ok = attempt(vm, "Main.deep", 4200, &value);
        vm->mem.fail_after = -1;
        if (ok) CHECK_INT(value.as.i32, 4200);
        else {
            CHECK(hxl_error(vm) && strstr(hxl_error(vm), "Out of memory"));
            failures++;
        }
        CHECK_INT(result(vm, "Main.test", -1), 42);
        CHECK_INT(result(vm, "Main.deep", 4200), 4200);
        hxl_free(vm);
        if (ok) break;
    }
    CHECK(failures >= 6 && failures < 32);
}
int main(void) {
    grows(65536);
    grows(8192);
    automatic_stack();
    edges();
    limits();
    suspended();
    recovery();
    return CHECK_DONE();
}
