/* Timers and other events of the program under the loop of a host. */
#include "libhxl.h"
#include "check.h"

#include <time.h>

#define LOAD(vm, s) CHECK(hxl_compile(vm, "Main.hx", s, strlen(s)) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0))

static int count(HxlVM *vm, const char *name) {
    HxlValue v = hxl_int(-1);
    CHECK(hxl_get_static(vm, name, &v));
    return v.kind == HXL_INT ? v.as.i32 : -1;
}
static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static void until(double t) { while (now() < t) {} }
static bool call(HxlVM *vm, const char *name) { return hxl_call(vm, name, 0, NULL, NULL); }

static const char timers[] =
    "class Main {\n"
    "  static var ticks = 0; static var once = 0; static var t:haxe.Timer;\n"
    "  static function start():Void { t = new haxe.Timer(20); t.run = () -> ticks++; haxe.Timer.delay(() -> once++, 1); }\n"
    "  static function stop():Void t.stop();\n"
    "  static function far():Void haxe.Timer.delay(() -> ticks++, 3600000);\n"
    "  static function main() {}\n"
    "}\n";

static void timer(void) {
    HxlVM *vm = hxl_new();
    double next = 5;
    CHECK(!hxl_events(vm, &next) && hxl_error(vm) && next == 5);
    LOAD(vm, timers);
    CHECK(hxl_events(vm, &next) && next < 0);
    CHECK(call(vm, "Main.start"));
    CHECK(hxl_events(vm, &next) && next >= 0 && next <= .02);
    CHECK(count(vm, "Main.ticks") == 0);
    const double begin = now();
    int rounds = 0;
    while (count(vm, "Main.ticks") < 3 && rounds++ < 1000) {
        CHECK(hxl_events(vm, &next) && next >= 0);
        until(now() + next);
    }
    CHECK(count(vm, "Main.ticks") == 3 && count(vm, "Main.once") == 1);
    CHECK(now() - begin > .03 && rounds < 1000);
    CHECK(hxl_events(vm, NULL));
    CHECK(call(vm, "Main.stop") && hxl_events(vm, &next) && next < 0);
    /* it does not wait for what is far away */
    CHECK(call(vm, "Main.far"));
    const double t = now();
    CHECK(hxl_events(vm, &next) && next > 3500 && next <= 3600 && now() - t < 5);
    /* a new program has no events of the old one */
    CHECK(hxl_reload(vm, "Main.hx", timers, strlen(timers), NULL));
    CHECK(hxl_events(vm, &next) && next < 0);
    CHECK(!hxl_events(NULL, &next));
    hxl_free(vm);
}

static void none(void) {
    static const char s[] = "class Main { static function main() {} }";
    HxlVM *vm = hxl_new();
    double next = 1;
    LOAD(vm, s);
    CHECK(hxl_events(vm, &next) && next < 0);
    hxl_free(vm);
}

static void failing(void) {
    static const char s[] =
        "import sys.thread.Thread;\n"
        "class Main {\n"
        "  static var ran = 0; static var turns = 0;\n"
        "  static function start():Void {\n"
        "    var e = Thread.current().events;\n"
        "    e.run(() -> ran += 1); e.run(() -> throw 'lost'); e.run(() -> ran += 10);\n"
        "    e.run(() -> { ran += 100; e.run(() -> ran += 1000); });\n"
        "  }\n"
        "  static function forever():Void Thread.current().events.run(() -> while (true) turns++);\n"
        "  static function main() {}\n"
        "}\n";
    HxlVM *vm = hxl_new();
    double next = 1;
    HxlValue e;
    LOAD(vm, s);
    CHECK(call(vm, "Main.start"));
    CHECK(!hxl_events(vm, &next) && strstr(hxl_error(vm), "lost"));
    CHECK(hxl_exception(vm, &e) && e.kind == HXL_STRING);
    CHECK(count(vm, "Main.ran") == 1);
    CHECK(hxl_events(vm, &next) && next == 0 && count(vm, "Main.ran") == 111);
    CHECK(hxl_events(vm, &next) && next < 0 && count(vm, "Main.ran") == 1111);
    hxl_limit_steps(vm, 10000);
    CHECK(call(vm, "Main.forever"));
    CHECK(!hxl_events(vm, &next) && !hxl_exception(vm, &e));
    CHECK(hxl_events(vm, &next) && next < 0);
    hxl_free(vm);
}

static bool nested(HxlVM *vm, void *ud, size_t argc, const HxlValue *argv, HxlValue *out) {
    (void)argc; (void)argv; (void)out;
    *(bool *)ud = hxl_events(vm, NULL);
    return true;
}
static void threads(void) {
    static const char s[] =
        "import sys.thread.Thread;\n"
        "extern class Host { static function again():Void; }\n"
        "class Main {\n"
        "  static var steps = 0; static var loops = 0;\n"
        "  static function start():Void Thread.create(() -> for (i in 0...3) { steps++; Sys.sleep(0.005); });\n"
        "  static function loop():Void { var e:haxe.MainLoop.MainEvent = null; e = haxe.MainLoop.add(() -> if (++loops == 4) e.stop()); }\n"
        "  static function again():Void Thread.current().events.run(() -> Host.again());\n"
        "  static function main() {}\n"
        "}\n";
    HxlVM *vm = hxl_new();
    double next = 0;
    bool inside = true;
    CHECK(hxl_bind(vm, "Host.again", "() -> Void", nested, &inside));
    LOAD(vm, s);
    CHECK(call(vm, "Main.start"));
    int rounds = 0;
    do { CHECK(hxl_events(vm, &next)); if (next > 0) until(now() + next); } while (next >= 0 && ++rounds < 1000);
    CHECK(count(vm, "Main.steps") == 3 && rounds >= 2 && rounds < 1000);
    CHECK(call(vm, "Main.loop"));
    for (int i = 1; i <= 4; i++) CHECK(hxl_events(vm, &next) && count(vm, "Main.loops") == i && (i < 4 ? next == 0 : next < 0));
    CHECK(call(vm, "Main.again") && hxl_events(vm, &next) && !inside);
    hxl_free(vm);
}

typedef struct Observer {
    HxlVM *vm;
    int loads, observations, expected;
} Observer;

static const char *supply(void *data, const char *filename, size_t *length) {
    static const char src[] = "class Points { public static function step():Int return 5; }";
    if (strcmp(filename, "Points.hx")) return NULL;
    Observer *o = data;
    o->loads++;
    *length = sizeof src - 1;
    return src;
}

static void observe(void *data, const char *s, size_t len, bool error) {
    Observer *o = data;
    CHECK(!error && len == 1 && *s == '!');
    CHECK(count(o->vm, "Main.score") == o->expected);
    o->observations++;
}

/* The program is suspended across a failed replacement. Both the old
   continuation and an object kept by the host must still be usable. */
static void pending_reload(void) {
    static const char live[] =
        "import sys.thread.Thread; class Main {"
        " static var score = 0; static var label = {value:42};"
        " static function start():Void Thread.create(() -> {"
        "  score += Points.step(); Sys.print('!'); Sys.sleep(0.01);"
        "  score += Points.step(); Sys.print('!'); });"
        " static function main() {} }";
    static const char bad[] =
        "class Main { static var score = Points.step(); static var init = run();"
        " static function run():Int { Sys.print('!'); throw 'reject'; return 0; }"
        " static function main() {} }";
    HxlVM *vm = hxl_new();
    Observer o = {.vm = vm, .expected = 5};
    hxl_resolver(vm, supply, &o);
    hxl_output(vm, observe, &o);
    LOAD(vm, live);
    HxlValue keep = {0}, v = {0};
    CHECK(hxl_get_static(vm, "Main.label", &keep) && hxl_keep(vm, &keep));
    CHECK(call(vm, "Main.start"));
    double next = 0;
    CHECK(hxl_events(vm, &next));
    CHECK(o.observations == 1 && count(vm, "Main.score") == 5);
    CHECK(!hxl_reload(vm, "Main.hx", bad, sizeof bad - 1, NULL));
    CHECK(hxl_error(vm) && strstr(hxl_error(vm), "reject"));
    CHECK(o.loads == 2 && o.observations == 2);
    hxl_collect(vm);
    CHECK(hxl_get(vm, &keep, "value", &v) && v.kind == HXL_INT && v.as.i32 == 42);
    CHECK(count(vm, "Main.score") == 5);
    o.expected = 10;
    for (int i = 0; i < 50 && next >= 0; i++) {
        if (next > 0) until(now() + next);
        CHECK(hxl_events(vm, &next));
    }
    CHECK(next < 0 && o.observations == 3 && count(vm, "Main.score") == 10);
    CHECK(hxl_release(vm, &keep));
    CHECK(hxl_reload(vm, "Main.hx", live, sizeof live - 1, NULL));
    CHECK(o.loads == 3 && count(vm, "Main.score") == 0);
    hxl_free(vm);
}

int main(void) {
    pending_reload();
    timer();
    none();
    failing();
    threads();
    return CHECK_DONE();
}
