/* From this directory, time each stage separately. Build with -DUSE_LUA
   and Lua's headers/library for the equivalent Lua program. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif
#ifdef USE_LUA
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#define SCRIPT "main.lua"
#else
#include "libhxl.h"
#define SCRIPT "Main.hx"
#endif

static void check(int ok, const char *what) {
    if (!ok) { fprintf(stderr, "failed: %s\n", what); exit(1); }
}
static size_t heap(void) {
#ifdef __APPLE__
    malloc_statistics_t s;
    malloc_zone_statistics(NULL, &s);
    return s.size_in_use;
#else
    return 0;  /* process heap counter unavailable */
#endif
}
static double ms(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

int main(void) {
    char src[32768];
    FILE *f = fopen(SCRIPT, "rb");
    check(f != NULL, SCRIPT);
    size_t len = fread(src, 1, sizeof src, f);
    check(feof(f) && !ferror(f), "read");
    fclose(f);
    puts("compile_ms,first_ms,heap_bytes,apply_ms,lookup_ms,checksum");
    fflush(stdout);
    (void)ms();
    size_t baseline = heap();
    double start = ms();
#ifdef USE_LUA
    lua_State *vm = luaL_newstate();
    check(vm != NULL, "new");
    luaL_openlibs(vm);
    double t = ms();
    check(luaL_loadbuffer(vm, src, len, SCRIPT) == LUA_OK, "load");
    double compile_ms = ms() - t;
    check(lua_pcall(vm, 0, 0, 0) == LUA_OK, "init");
    const char *names[] = {"tick","count","fib","lists","motion","size","clearData","fill"};
    int fn = LUA_NOREF;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        lua_getglobal(vm, names[i]);
        check(lua_isfunction(vm, -1), names[i]);
        int ref = luaL_ref(vm, LUA_REGISTRYINDEX);
        if (i == 0) fn = ref;
    }
    lua_rawgeti(vm, LUA_REGISTRYINDEX, fn);
    lua_pushinteger(vm, 7);
    check(lua_pcall(vm, 1, 1, 0) == LUA_OK && lua_tointeger(vm, -1) == 22, "first");
    lua_pop(vm, 1);
    double first = ms() - start;
    lua_gc(vm, LUA_GCCOLLECT);
#else
    HxlVM *vm = hxl_new();
    check(vm != NULL, "new");
#ifdef SMALL_STACK
    check(hxl_configure_stack(vm, 2048, 0), "stack");
#endif
    double t = ms();
    check(hxl_compile(vm, SCRIPT, src, len), "compile");
    double compile_ms = ms() - t;
    HxlValue fn, a = hxl_int(7), v;
    check(hxl_get_static(vm, "Main.entry", &fn) && hxl_keep(vm, &fn), "keep");
    check(hxl_apply(vm, &fn, 1, &a, &v) && v.kind == HXL_INT && v.as.i32 == 22, "first");
    double first = ms() - start;
    hxl_collect(vm);
#endif
    size_t ready = heap() - baseline;
    double calls[2] = {0, 0};
    long long sum = 0;
    for (int round = 0; round < 4; round++) {
        int by_name = round % 2;
        sum = 0;
        t = ms();
        for (int i = 1; i <= 100000; i++) {
#ifdef USE_LUA
            if (by_name) lua_getglobal(vm, "tick");
            else lua_rawgeti(vm, LUA_REGISTRYINDEX, fn);
            lua_pushinteger(vm, i);
            if (lua_pcall(vm, 1, 1, 0) != LUA_OK || !lua_isinteger(vm, -1)) return 2;
            sum += lua_tointeger(vm, -1);
            lua_pop(vm, 1);
#else
            a = hxl_int(i);
            int ok = by_name ? hxl_call(vm, "Main.tick", 1, &a, &v) : hxl_apply(vm, &fn, 1, &a, &v);
            if (!ok || v.kind != HXL_INT) return 2;
            sum += v.as.i32;
#endif
        }
        calls[by_name] = ms() - t;
        check(sum == 15000250000LL, "checksum");
    }
#ifdef USE_LUA
    lua_close(vm);
#else
    check(hxl_release(vm, &fn), "release");
    hxl_free(vm);
#endif
    printf("%.6f,%.6f,%zu,%.6f,%.6f,%lld\n", compile_ms, first, ready, calls[0], calls[1], sum);
    return 0;
}
