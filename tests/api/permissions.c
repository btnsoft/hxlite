/* Also compiled as C++ to check that a host can link directly against the C library. */
#include "libhxl.h"
#include "check.h"

#ifdef __cplusplus
#define SAMPLE "hxl-permissions-cpp.tmp"
#else
#define SAMPLE "hxl-permissions-c.tmp"
#endif

static const char source[] =
    "import sys.io.File; import sys.FileSystem; class Main {"
    " static var path = '" SAMPLE "';"
    " static var input:sys.io.FileInput;"
    " static function write() File.saveContent(path, 'test');"
    " static function read() return File.getContent(path);"
    " static function update() File.update(path).close();"
    " static function open() input = File.read(path);"
    " static function next() return input.readByte();"
    " static function close() input.close();"
    " static function exists() return FileSystem.exists(path);"
    " static function stat() return FileSystem.stat(path).size;"
    " static function list() return FileSystem.readDirectory('.').length;"
    " static function remove() FileSystem.deleteFile(path);"
    " static function cwd() return Sys.getCwd();"
    " static function enter() Sys.setCwd('.');"
    " static function env() return Sys.getEnv('HXL_PERMISSION_TEST');"
    " static function all() return Sys.environment().exists('HXL_PERMISSION_TEST');"
    " static function put() Sys.putEnv('HXL_PERMISSION_TEST','yes');"
    " static function run() return Sys.command('');"
    " static function stdin() return Sys.stdin().readByte();"
    " static function key() return Sys.getChar(false);"
    " static function recover() { try read() catch (_:Dynamic) return 42; return 0; }"
    "}";

static bool call(HxlVM *vm, const char *name) {
    return hxl_call(vm, name, 0, NULL, NULL);
}

static void denied(HxlVM *vm, const char *name) {
    bool ok = !call(vm, name) && strstr(hxl_error(vm), "Permission denied");
    if (!ok) fprintf(stderr, "Expected access to be denied in %s\n", name);
    CHECK(ok);
}

static void runtime(void) {
    HxlVM *vm = hxl_new(), *other = hxl_new();
    HxlValue out;
    CHECK(hxl_permissions(vm, 0));
    CHECK(!hxl_permissions(vm, ~0u));
    CHECK(hxl_compile(vm, "Main.hx", source, sizeof source - 1));
    CHECK(hxl_compile(other, "Main.hx", source, sizeof source - 1));
    CHECK(call(other, "Main.write"));
    const char *blocked[] = {
        "Main.read", "Main.open", "Main.write", "Main.update", "Main.exists", "Main.stat",
        "Main.list", "Main.remove", "Main.cwd", "Main.enter", "Main.env", "Main.all",
        "Main.put", "Main.run", "Main.stdin", "Main.key"
    };
    for (size_t i = 0; i < sizeof blocked / sizeof *blocked; i++)
        denied(vm, blocked[i]);
    CHECK(hxl_call(vm, "Main.recover", 0, NULL, &out) && out.as.i32 == 42);
    CHECK(hxl_permissions(vm, HXL_FILE_READ | HXL_ENV_READ));
    CHECK(call(vm, "Main.open") && call(vm, "Main.stat") && call(vm, "Main.env"));
    denied(vm, "Main.put");
    denied(vm, "Main.update");
    denied(vm, "Main.write");
    CHECK(hxl_permissions(vm, HXL_FILE_WRITE));
    denied(vm, "Main.next");
    denied(vm, "Main.read");
    denied(vm, "Main.update");
    CHECK(call(vm, "Main.close") && call(vm, "Main.write"));
    CHECK(hxl_permissions(vm, HXL_FILE_READ | HXL_FILE_WRITE));
    CHECK(call(vm, "Main.update"));
    CHECK(hxl_permissions(vm, HXL_FILE_READ));
    CHECK(hxl_reload(vm, "Main.hx", source, sizeof source - 1, NULL));
    CHECK(call(vm, "Main.read"));
    denied(vm, "Main.remove");
    CHECK(call(other, "Main.remove"));
    hxl_free(vm);
    hxl_free(other);
}

static void macros(void) {
    static const char program[] =
        "class Main { static macro function probe() {"
        " Sys.getEnv('HXL_PERMISSION_TEST'); return macro 1; }"
        " static function run():Int return probe(); }";
    HxlVM *vm = hxl_new();
    CHECK(hxl_permissions(vm, 0));
    CHECK(!hxl_compile(vm, "Main.hx", program, sizeof program - 1));
    CHECK(strstr(hxl_error(vm), "Permission denied") != NULL);
    CHECK(hxl_permissions(vm, HXL_ENV_READ));
    CHECK(hxl_compile(vm, "Main.hx", program, sizeof program - 1));
    CHECK(hxl_permissions(vm, 0));
    CHECK(!hxl_reload(vm, "Main.hx", program, sizeof program - 1, NULL));
    CHECK(strstr(hxl_error(vm), "Permission denied") != NULL);
    CHECK(call(vm, "Main.run"));
    hxl_free(vm);
}

int main(void) {
    runtime();
    macros();
    return CHECK_DONE();
}
