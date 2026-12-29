/* Launch this executable as the child so Windows and POSIX exercise the same protocol. */
#include "check.h"
#include "libhxl.h"

static const char literal[] = "a b\"c |& %PATH% \\";

static int helper(int argc, char **argv) {
    if (argc != 4 || strcmp(argv[1], "helper") || strcmp(argv[2], literal) || *argv[3])
        return 91;
    if (getchar() != 0 || getchar() != 255 || getchar() != EOF)
        return 92;
    puts("reply");
    fputs("diagnostic\n", stderr);
    return 37;
}

static const char source[] =
    "import sys.io.Process;\n"
    "class Main {\n"
    " static var p:Process;\n"
    " static function start(path:String, arg:String):Int {\n"
    "   p = new Process(path, ['helper', arg, '']); return p.getPid();\n"
    " }\n"
    " static function write() { p.stdin.writeByte(0); p.stdin.writeByte(255); }\n"
    " static function read() return p.stdout.readLine();\n"
    " static function wait() return p.exitCode();\n"
    " static function kill() p.kill();\n"
    " static function finish():Int {\n"
    "   p.stdin.close(); p.stdin.close();\n"
    "   var code = p.exitCode();\n"
    "   if (p.stdout.readLine() != 'reply' || p.stderr.readLine() != 'diagnostic') return 93;\n"
    "   try { p.stdout.readByte(); return 94; } catch (_:haxe.io.Eof) {}\n"
    "   return code;\n"
    " }\n"
    " static function close() { p.close(); p.close(); }\n"
    " static function forget() p = null;\n"
    "}\n";

#ifndef HXL_NO_OS
static void denied(HxlVM *vm, const char *method) {
    CHECK(!hxl_call(vm, method, 0, NULL, NULL));
    CHECK(strstr(hxl_error(vm), "Permission denied") != NULL);
}

static void check_macro(void) {
    static const char program[] =
        "class Main { static macro function run() {"
        " new sys.io.Process('echo', ['forbidden']); return macro 1; }"
        " static function probe():Int return run(); }";
    HxlVM *vm = hxl_new();
    CHECK(hxl_permissions(vm, 0));
    CHECK(!hxl_compile(vm, "Main.hx", program, sizeof program - 1));
    CHECK(strstr(hxl_error(vm), "Permission denied: sys.io.Process") != NULL);
    hxl_free(vm);
}
#endif

int main(int argc, char **argv) {
    if (argc > 1)
        return helper(argc, argv);

    HxlVM *vm = hxl_new();
    HxlValue args[] = {hxl_string(argv[0]), hxl_string(literal)}, result;
    if (!hxl_compile(vm, "Main.hx", source, sizeof source - 1)) {
        fprintf(stderr, "%s\n", hxl_error(vm));
        hxl_free(vm);
        return 1;
    }
#ifdef HXL_NO_OS
    CHECK(!hxl_call(vm, "Main.start", 2, args, &result));
    CHECK(strstr(hxl_error(vm), "UNSUPPORTED: sys.io.Process") != NULL);
#else
    CHECK(hxl_permissions(vm, 0));
    CHECK(!hxl_call(vm, "Main.start", 2, args, &result));
    CHECK(strstr(hxl_error(vm), "Permission denied: sys.io.Process") != NULL);

    CHECK(hxl_permissions(vm, HXL_COMMAND));
    CHECK(hxl_call(vm, "Main.start", 2, args, &result) && result.as.i32 > 0);
    hxl_collect(vm);
    CHECK(hxl_permissions(vm, 0));
    denied(vm, "Main.write");
    denied(vm, "Main.read");
    denied(vm, "Main.wait");
    denied(vm, "Main.kill");
    CHECK(hxl_permissions(vm, HXL_COMMAND));
    CHECK(hxl_call(vm, "Main.write", 0, NULL, NULL));
    CHECK(hxl_call(vm, "Main.finish", 0, NULL, &result) && result.as.i32 == 37);
    CHECK(hxl_permissions(vm, 0));
    CHECK(hxl_call(vm, "Main.close", 0, NULL, NULL));

    CHECK(hxl_permissions(vm, HXL_COMMAND));
    CHECK(hxl_call(vm, "Main.start", 2, args, NULL));
    CHECK(hxl_call(vm, "Main.kill", 0, NULL, NULL));
#ifdef _WIN32
    CHECK(hxl_call(vm, "Main.wait", 0, NULL, &result) && result.as.i32 != 0);
#else
    CHECK(!hxl_call(vm, "Main.wait", 0, NULL, NULL));
    CHECK(strstr(hxl_error(vm), "process_exit") != NULL);
#endif
    CHECK(hxl_call(vm, "Main.close", 0, NULL, NULL));
    CHECK(!hxl_call(vm, "Main.kill", 0, NULL, NULL));

    /* A child waiting on stdin must not stall collection or VM teardown. */
    CHECK(hxl_call(vm, "Main.start", 2, args, NULL));
    CHECK(hxl_call(vm, "Main.forget", 0, NULL, NULL));
    hxl_collect(vm);
    CHECK(hxl_call(vm, "Main.start", 2, args, NULL));
    check_macro();
#endif
    hxl_free(vm);
    return CHECK_DONE();
}
