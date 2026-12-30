/* The compiler leaves the signal masks of the host's other threads alone. */
#define _POSIX_C_SOURCE 200809L
#include "libhxl.h"
#include "check.h"
#include <pthread.h>
#include <signal.h>

typedef struct Case { const char *name, *source; bool compiles; } Case;

static const Case cases[] = {
    {"plain program", "class Main { static function main() {} }", true},
    {"skipped optional argument", "class Main { static function f(?a:Int, s:String) {} static function main() { f('x'); } }", true},
    {"exception while running", "class Main { static function main() { throw 'x'; } }", true},
    {"syntax error", "class Main { static function main() { var = 1; } }", false},
    {"type error", "class Main { static function main() { nope; } }", false},
    {"wrong field type", "class Main { var a:Nope; static function main() {} }", false},
};

static void *work(void *ud) {
    const Case *c = ud;
    sigset_t m;
    sigemptyset(&m);
    sigaddset(&m, SIGTERM);
    pthread_sigmask(SIG_SETMASK, &m, NULL);
    HxlVM *vm = hxl_new();
    CHECK(hxl_compile(vm, "Main.hx", c->source, strlen(c->source)) == c->compiles);
    if (c->compiles)
        hxl_call(vm, "Main.main", 0, NULL, NULL);
    hxl_free(vm);
    return NULL;
}

int main(void) {
    int changed = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        sigset_t m;
        sigemptyset(&m);
        sigaddset(&m, SIGUSR1);
        pthread_sigmask(SIG_SETMASK, &m, NULL);
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, (size_t)8 << 20);
        CHECK(pthread_create(&t, &a, work, (void *)&cases[i]) == 0);
        pthread_join(t, NULL);
        pthread_sigmask(SIG_SETMASK, NULL, &m);
        bool same = sigismember(&m, SIGUSR1) && !sigismember(&m, SIGTERM);
        printf("%-27s %s\n", cases[i].name, same ? "mask kept" : "MASK CHANGED");
        changed += !same;
    }
    CHECK(changed == 0);
    return CHECK_DONE();
}
