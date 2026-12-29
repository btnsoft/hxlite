/* A game loop in C with its rules in a script that is replaced while the game runs.
 *
 *     haxe --run tools.Main amalgamate
 *     cc -std=c17 -Idist tests/api/game.c dist/libhxl.c -lm -o /tmp/game
 *     /tmp/game                          plays the scripts below and checks itself
 *     /tmp/game path/to/Game.hx    plays the file and takes it again whenever it changes
 *
 * The first form prints
 *     frame 0: hero at 42.0
 *     frame 60: hero at 162.0
 *     sound: bounce 0.5
 *     reload refused: Game.hx:4:37: error[TYPE_MISMATCH] String should be Float
 *     frame 120: hero at 122.0, still the old rules
 *     reloaded, bounces so far: 1
 *     frame 180: hero at 122.0 and 30.0 high
 *     ok
 */
#include "libhxl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the engine: plain C, knows nothing about scripts ---- */

typedef struct Sprite { char name[16]; double x, y; struct Sprite *next; } Sprite;
typedef struct Engine { Sprite *sprites; int sounds; } Engine;

static void sprite_free(void *user_data, void *pointer) {
    Engine *e = user_data;
    for (Sprite **s = &e->sprites; *s; s = &(*s)->next) if (*s == pointer) { *s = (*s)->next; break; }
    free(pointer);
}

/* ---- what scripts see of it ---- */

static const char sprite_hx[] =
    "package engine;\n"
    "extern class Sprite {\n"
    "    var x(get, set):Float;\n"
    "    var y(get, set):Float;\n"
    "    function new(name:String):Void;\n"
    "}\n";
static const char audio_hx[] =
    "package engine;\n"
    "extern class Audio { static function play(name:String, volume:Float):Void; }\n";

static bool sprite_new(HxlVM *vm, void *ud, size_t argc, const HxlValue *argv, HxlValue *out) {
    (void)argc;
    Engine *e = ud;
    Sprite *s = calloc(1, sizeof *s);
    if (!s) return hxl_fail(vm, "no memory for a sprite");
    if (argv[0].kind == HXL_STRING) snprintf(s->name, sizeof s->name, "%.*s", (int)argv[0].as.string.length, argv[0].as.string.bytes);
    if (!hxl_native(vm, "engine.Sprite", s, sprite_free, e, out)) { free(s); return false; }
    s->next = e->sprites;
    e->sprites = s;
    return true;
}
/* one function for all four accessors: user_data says which */
static bool sprite_field(HxlVM *vm, void *ud, size_t argc, const HxlValue *argv, HxlValue *out) {
    Sprite *s = hxl_pointer(vm, &argv[0], "engine.Sprite");
    if (!s) return false;
    double *field = *(const char *)ud == 'x' ? &s->x : &s->y;
    if (argc == 2) *field = argv[1].as.f64;
    *out = hxl_float(*field);
    return true;
}
static bool audio_play(HxlVM *vm, void *ud, size_t argc, const HxlValue *argv, HxlValue *out) {
    (void)vm; (void)argc; (void)out;
    ((Engine *)ud)->sounds++;
    printf("sound: %.*s %.1f\n", (int)argv[0].as.string.length, argv[0].as.string.bytes, argv[1].as.f64);
    return true;
}

static HxlVM *machine(Engine *e) {
    HxlVM *vm = hxl_new();
    if (!vm) return NULL;
    bool ok = hxl_source(vm, "engine/Sprite.hx", sprite_hx, sizeof sprite_hx - 1) && hxl_source(vm, "engine/Audio.hx", audio_hx, sizeof audio_hx - 1)
        && hxl_bind(vm, "engine.Sprite.new", "(String) -> Void", sprite_new, e)
        && hxl_bind(vm, "engine.Sprite.get_x", NULL, sprite_field, "x") && hxl_bind(vm, "engine.Sprite.set_x", NULL, sprite_field, "x")
        && hxl_bind(vm, "engine.Sprite.get_y", NULL, sprite_field, "y") && hxl_bind(vm, "engine.Sprite.set_y", NULL, sprite_field, "y")
        && hxl_bind(vm, "engine.Audio.play", "(String, Float) -> Void", audio_play, e);
    if (!ok) { fprintf(stderr, "%s\n", hxl_error(vm)); hxl_free(vm); return NULL; }
    hxl_limit_memory(vm, 64u << 20);
    hxl_limit_steps(vm, 5000000);           /* a script that never returns must not stop the game */
    return vm;
}

/* ---- loading ---- */

static bool load(HxlVM *vm, const char *text, size_t length) {
    static const char *const functions[] = {"Game.start", "() -> Void", "Game.update", "(Float) -> Void"};
    static const char *const state[] = {"Game.hero", "Game.time", "Game.bounces"};
    return hxl_reload(vm, "Game.hx", text, length, &(HxlReload){functions, 2, state, 3});
}
static bool frame(HxlVM *vm, double dt) {
    HxlValue v = hxl_float(dt);
    /* the timers of the script take part in the frame */
    if (hxl_call(vm, "Game.update", 1, &v, NULL) && hxl_events(vm, NULL)) return true;
    fprintf(stderr, "%s\n", hxl_error(vm));
    return false;
}

static const char first[] =
    "import engine.Sprite;\n"
    "class Game {\n"
    "    static var hero:Sprite; static var time = 0.0; static var bounces = 0; static var speed = 120.0;\n"
    "    static function start():Void { hero = new Sprite('hero'); hero.x = 40; }\n"
    "    static function update(dt:Float):Void {\n"
    "        time += dt;\n"
    "        hero.x += speed * dt;\n"
    "        if (hero.x > 200) { speed = -speed; bounces++; engine.Audio.play('bounce', 0.5); }\n"
    "    }\n"
    "}\n";
static const char broken[] =
    "import engine.Sprite;\n"
    "class Game {\n"
    "    static var hero:Sprite; static var time = 0.0; static var bounces = 0;\n"
    "    static function start():Void {} static var speed:Float = 'fast';\n"
    "    static function update(dt:Float):Void {}\n"
    "}\n";
static const char second[] =
    "import engine.Sprite;\n"
    "class Game {\n"
    "    static var hero:Sprite; static var time = 0.0; static var bounces = 0;\n"
    "    static function start():Void hero = new Sprite('hero');\n"
    "    static function update(dt:Float):Void { time += dt; hero.y += 30 * dt; }\n"
    "}\n";

static int demo(HxlVM *vm, Engine *e) {
    const double dt = 1.0 / 60;
    HxlValue v;
    if (!load(vm, first, sizeof first - 1) || !hxl_call(vm, "Game.start", 0, NULL, NULL)) { fprintf(stderr, "%s\n", hxl_error(vm)); return 1; }
    const Sprite *hero = e->sprites;
    double before = 0;
    for (int i = 0; i <= 180; i++) {
        if (i == 100) {
            if (load(vm, broken, sizeof broken - 1)) return 1;
            printf("reload refused: %s\n", hxl_error(vm));
        }
        if (i == 121) {
            before = hero->x;
            if (!load(vm, second, sizeof second - 1) || !hxl_get_static(vm, "Game.bounces", &v)) { fprintf(stderr, "%s\n", hxl_error(vm)); return 1; }
            printf("reloaded, bounces so far: %d\n", (int)v.as.i32);
            if (v.as.i32 != 1) return 1;
        }
        if (!frame(vm, dt)) return 1;
        if (i == 0 || i == 60) printf("frame %d: hero at %.1f\n", i, hero->x);
        if (i == 120) printf("frame %d: hero at %.1f, still the old rules\n", i, hero->x);
        if (i == 180) printf("frame %d: hero at %.1f and %.1f high\n", i, hero->x, hero->y);
    }
    if (!hxl_get_static(vm, "Game.time", &v)) return 1;
    bool ok = hero == e->sprites && !hero->next && hero->x == before && fabs(hero->y - 30) < 1e-6 && fabs(v.as.f64 - 181 * dt) < 1e-6 && e->sounds == 1;
    puts(ok ? "ok" : "something is wrong");
    return ok ? 0 : 1;
}

/* ---- a script on disk ---- */

static char *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *s = NULL;
    size_t cap = 0, got;
    *n = 0;
    do {
        if (cap - *n < 4096) {
            char *q = realloc(s, cap = cap * 2 + 8192);
            if (!q) { free(s); fclose(f); return NULL; }
            s = q;
        }
        *n += got = fread(s + *n, 1, cap - *n, f);
    } while (got);
    fclose(f);
    return s;
}
static int play(HxlVM *vm, Engine *e, const char *path) {
    size_t n = 0, m;
    char *now = read_file(path, &n), *then;
    if (!now || !load(vm, now, n) || !hxl_call(vm, "Game.start", 0, NULL, NULL)) {
        fprintf(stderr, "%s\n", now ? hxl_error(vm) : "cannot read the script");
        free(now);
        return 1;
    }
    puts("Return plays one second, q ends");
    for (int c; (c = getchar()) != EOF && c != 'q';) {
        if (c != '\n') continue;
        if ((then = read_file(path, &m)) != NULL) {
            if (m != n || memcmp(now, then, n)) {
                puts(load(vm, then, m) ? "reloaded" : hxl_error(vm));
                free(now);
                now = then;
                n = m;
            } else free(then);
        }
        for (int i = 0; i < 60 && frame(vm, 1.0 / 60); i++) {}
        for (const Sprite *s = e->sprites; s; s = s->next) printf("%s at %.1f, %.1f\n", s->name, s->x, s->y);
    }
    free(now);
    return 0;
}

int main(int argc, char **argv) {
    Engine engine = {0};
    HxlVM *vm = machine(&engine);
    if (!vm) return 1;
    int result = argc > 1 ? play(vm, &engine, argv[1]) : demo(vm, &engine);
    hxl_free(vm);
    if (engine.sprites) { puts("a sprite was left behind"); return 1; }
    return result;
}
