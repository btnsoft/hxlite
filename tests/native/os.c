/* Folders and paths from a program that lives in memory, through the public header only. */
#include "check.h"
#include "libhxl.h"

#include <signal.h>
#include <string.h>

static const char source[] =
    "class Main {\n"
    "  public static function program():Null<String> return Sys.programPath();\n"
    "  public static function here():Bool return StringTools.endsWith(Sys.getCwd(), \"/\") && haxe.io.Path.isAbsolute(Sys.getCwd()) && sys.FileSystem.absolutePath(\"q\") == haxe.io.Path.join([Sys.getCwd(), \"q\"]);\n"
    "  public static function make(p:String):Int { sys.FileSystem.createDirectory(p + \"/a/b\"); for (i in 0...40) sys.io.File.saveContent(p + \"/file\" + i, \"\" + i); return sys.FileSystem.readDirectory(p).length; }\n"
    "  public static function list(p:String):Int return sys.FileSystem.readDirectory(p).length;\n"
    "  public static function size(p:String):Int return sys.FileSystem.stat(p).size;\n"
    "  public static function run(c:String):Int return Sys.command(c);\n"
    "  public static function env(v:String):Null<String> { Sys.putEnv(\"HXL_TEST_OS\", v == \"\" ? null : v); return Sys.environment()[\"HXL_TEST_OS\"]; }\n"
    "  public static function clear(p:String):Bool { for (f in sys.FileSystem.readDirectory(p)) if (f != \"a\") sys.FileSystem.deleteFile(p + \"/\" + f);\n"
    "    for (d in [p + \"/a/b\", p + \"/a\", p]) sys.FileSystem.deleteDirectory(d); return sys.FileSystem.exists(p); }\n"
    "}\n";

static char seen[2][1 << 17];
static size_t length[2];
static HxlVM *inside;
static int calls;
/* Takes what the commands write; the machine may be used from here. */
static void take(void *ud, const char *s, size_t n, bool error) {
    int i = error;
    HxlValue out;
    (void)ud;
    if (length[i] + n < sizeof seen[i]) { memcpy(seen[i] + length[i], s, n); length[i] += n; seen[i][length[i]] = 0; }
    if (inside && calls++ < 20) { CHECK(hxl_call(inside, "Main.here", 0, NULL, &out) && out.as.boolean); }
}
static bool run(HxlVM *vm, const char *command, HxlValue *out) {
    HxlValue c = {.kind = HXL_STRING};
    c.as.string.bytes = command;
    c.as.string.length = strlen(command);
    length[0] = length[1] = 0;
    seen[0][0] = seen[1][0] = 0;
    return hxl_call(vm, "Main.run", 1, &c, out);
}
static void commands(HxlVM *vm) {
    HxlValue out, v = {.kind = HXL_STRING};
    hxl_output(vm, take, NULL);
    CHECK(run(vm, "echo one&& echo two>&2&& exit 5", &out) && out.kind == HXL_INT && out.as.i32 == 5);
    CHECK_STR(seen[0], "one\n");
    CHECK_STR(seen[1], "two\n");
    /* nothing stays open: more commands than a process may have files */
    for (int i = 0; i < 120; i++) CHECK(run(vm, "exit 7", &out) && out.as.i32 == 7);
#ifndef _WIN32
    CHECK(run(vm, "cat; echo end", &out) && out.as.i32 == 0);        /* the input is empty, nobody waits */
    CHECK_STR(seen[0], "end\n");
    /* a host in the background ignores interrupts, its commands do not */
    void (*old)(int) = signal(SIGINT, SIG_IGN);
    CHECK(run(vm, "kill -INT $$; exit 3", &out) && out.as.i32 == -6);
    CHECK(signal(SIGINT, old) == SIG_IGN);
    /* more than a pipe holds on both sides at once, and a host that calls back meanwhile */
    inside = vm;
    CHECK(run(vm, "i=0; while [ $i -lt 1000 ]; do echo 0123456789012345678901234567890123456789012345678901234567890123456789012345678; "
                  "echo 0123456789012345678901234567890123456789012345678901234567890123456789012345678 >&2; i=$((i+1)); done", &out));
    inside = NULL;
    CHECK(calls > 0);
    CHECK_INT(length[0], 80000);
    CHECK_INT(length[1], 80000);
#endif
    v.as.string.bytes = "value";
    v.as.string.length = 5;
    CHECK(hxl_call(vm, "Main.env", 1, &v, &out) && out.kind == HXL_STRING && out.as.string.length == 5);
#ifdef _WIN32
    CHECK(run(vm, "echo %HXL_TEST_OS%", &out));
#else
    CHECK(run(vm, "echo $HXL_TEST_OS", &out));
#endif
    CHECK_STR(seen[0], "value\n");
    v.as.string.length = 0;
    CHECK(hxl_call(vm, "Main.env", 1, &v, &out) && out.kind == HXL_NULL);
    int refused = 0;
    for (size_t room = 0; room < 8000; room += 400) {
        hxl_collect(vm);
        hxl_limit_memory(vm, hxl_usage(vm).memory + room);
        if (!run(vm, "exit 7", &out)) refused++;
        else CHECK(out.as.i32 == 7);
        hxl_limit_memory(vm, 0);
    }
    CHECK(refused > 0);
    CHECK(run(vm, "exit 7", &out) && out.as.i32 == 7);
    hxl_output(vm, NULL, NULL);
}

static HxlVM *start(void) {
    HxlVM *vm = hxl_new();
    CHECK(vm != NULL);
    CHECK(vm && hxl_compile(vm, "Main.hx", source, strlen(source)));
    return vm;
}

int main(void) {
    const char *folder = "hxl_test_os_folder";
    HxlVM *vm = start();
    HxlValue out, arg = {.kind = HXL_STRING};
    arg.as.string.bytes = folder;
    arg.as.string.length = strlen(folder);
    /* there is no such file, so there is no path to give */
    CHECK(hxl_call(vm, "Main.program", 0, NULL, &out) && out.kind == HXL_NULL);
    CHECK(hxl_call(vm, "Main.here", 0, NULL, &out) && out.kind == HXL_BOOL && out.as.boolean);
    commands(vm);
    CHECK(hxl_call(vm, "Main.make", 1, &arg, &out) && out.kind == HXL_INT && out.as.i32 == 41);
    /* a failure leaves the machine usable */
    for (int i = 0; i < 400; i++) {
        HxlValue bad = {.kind = HXL_STRING};
        bad.as.string.bytes = "hxl_test_no_folder";
        bad.as.string.length = strlen(bad.as.string.bytes);
        CHECK(!hxl_call(vm, "Main.list", 1, &bad, &out) && strstr(hxl_error(vm), "hxl_test_no_folder: No such file or directory"));
        CHECK(!hxl_call(vm, "Main.size", 1, &bad, &out) && strstr(hxl_error(vm), "(stat, hxl_test_no_folder)"));
        CHECK(hxl_call(vm, "Main.list", 1, &arg, &out) && out.as.i32 == 41);
    }
    /* so does running out of memory anywhere on the way; nothing stays open or allocated */
    HxlUsage before = hxl_usage(vm);
    int refused = 0;
    for (size_t room = 0; room < 40000; room += 40) {
        hxl_collect(vm);
        hxl_limit_memory(vm, hxl_usage(vm).memory + room);
        if (!hxl_call(vm, "Main.list", 1, &arg, &out)) refused++;
        else CHECK(out.as.i32 == 41);
        hxl_limit_memory(vm, 0);
    }
    hxl_collect(vm);
    CHECK(refused > 0);
    CHECK(hxl_usage(vm).memory < before.memory + 100000);
    CHECK(hxl_call(vm, "Main.list", 1, &arg, &out) && out.as.i32 == 41);
    CHECK(hxl_call(vm, "Main.clear", 1, &arg, &out) && out.kind == HXL_BOOL && !out.as.boolean);
    hxl_free(vm);
    return CHECK_DONE();
}
