/* Compile and run a source text inside the test, collecting its output. */
#ifndef RUN_H
#define RUN_H
#include "check.h"
#include "driver.h"

static char run_out[1 << 16];
static size_t run_len;
static void run_put(void *ud, const char *s, size_t n, int fd) {
    (void)ud; (void)fd;
    if (n > sizeof run_out - 1 - run_len) n = sizeof run_out - 1 - run_len;
    memcpy(run_out + run_len, s, n);
    run_len += n;
    run_out[run_len] = 0;
}
static void run_reset(VM *vm) { run_len = 0; run_out[0] = 0; vm->out = run_put; }

static const char *run(VM *vm, const char *src) {
    run_reset(vm);
    if (!hxl_build(vm, "Main.hx", src, strlen(src), NULL)) return hxl_error(vm);
    if (!hxl_main(vm)) return hxl_error(vm);
    return run_out;
}
/* The body of main, on a machine of its own. */
static inline const char *body(const char *stmts) {
    static char src[1 << 15];
    HxlVM *vm = hxl_new();
    if (!vm) return "no vm";
    snprintf(src, sizeof src, "class Main { static function main() { %s } }", stmts);
    const char *r = run(vm, src);
    if (r != run_out) { run_len = 0; run_put(NULL, r, strlen(r), 1); }
    hxl_free(vm);
    return run_out;
}
static inline const char *prog(const char *src) {
    HxlVM *vm = hxl_new();
    if (!vm) return "no vm";
    const char *r = run(vm, src);
    if (r != run_out) { run_len = 0; run_put(NULL, r, strlen(r), 1); }
    hxl_free(vm);
    return run_out;
}
#endif
