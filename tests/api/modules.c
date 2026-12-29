/* Modules the host hands out when they are asked for, and flags for conditional compilation. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

typedef struct Disk { int asked, enemies; char *lent[16]; int nlent; const char *enemy; } Disk;

static const char *lend(Disk *d, const char *text, size_t *length) {
    size_t n = strlen(text);
    char *s = malloc(n);        /* no terminating zero */
    if (!s || d->nlent == 16) { free(s); return NULL; }
    memcpy(s, text, n);
    d->lent[d->nlent++] = s;
    *length = n;
    return s;
}
static void forget(Disk *d) { while (d->nlent) { char *s = d->lent[--d->nlent]; memset(s, '#', 1); free(s); } }
static const char *resolve(void *ud, const char *filename, size_t *length) {
    Disk *d = ud;
    d->asked++;
    if (!strcmp(filename, "game/Enemy.hx")) { d->enemies++; return lend(d, d->enemy, length); }
    if (!strcmp(filename, "game/Empty.hx")) return lend(d, "", length);
    return NULL;
}
static int number(HxlVM *vm, const char *name) {
    HxlValue v = hxl_int(-1);
    CHECK(hxl_call(vm, name, 0, NULL, &v) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0));
    return v.kind == HXL_INT ? v.as.i32 : -1;
}
static bool load(HxlVM *vm, const char *text) { return hxl_compile(vm, "Main.hx", text, strlen(text)); }

static void modules(void) {
    static const char enemy[] = "package game;\nclass Enemy {\n  public static function hits():Int return 3;\n  public static function fall():Void\n    throw 'fell';\n}\n";
    static const char program[] = "class Main { static function run():Int return game.Enemy.hits(); static function fall():Int { game.Enemy.fall(); return 0; } }";
    Disk d = {.enemy = enemy};
    HxlVM *vm = hxl_new();
    CHECK(!load(vm, program) && strstr(hxl_error(vm), "Enemy"));
    hxl_resolver(vm, resolve, &d);
    hxl_resolver(NULL, resolve, &d);
    CHECK(load(vm, program) && d.enemies == 1);
    forget(&d);         /* the program does not need the text any more */
    CHECK(number(vm, "Main.run") == 3);
    HxlValue v;
    CHECK(!hxl_call(vm, "Main.fall", 0, NULL, &v) && strstr(hxl_error(vm), "game/Enemy.hx:5") && strstr(hxl_error(vm), "fell"));
    /* hxl_reload asks again; a refused text leaves the program as it was */
    d.enemy = "package game;\nclass Enemy { public static function hits():Int return 'no'; public static function fall():Void {} }\n";
    CHECK(!hxl_reload(vm, "Main.hx", program, strlen(program), NULL) && strstr(hxl_error(vm), "game/Enemy.hx:2"));
    forget(&d);
    CHECK(number(vm, "Main.run") == 3);
    d.enemy = "package game;\nclass Enemy { public static function hits():Int return 4; public static function fall():Void {} }\n";
    CHECK(hxl_reload(vm, "Main.hx", program, strlen(program), NULL) && number(vm, "Main.run") == 4);
    forget(&d);
    /* what hxl_source has comes first */
    static const char given[] = "package game;\nclass Enemy { public static function hits():Int return 5; public static function fall():Void {} }\n";
    const int before = d.enemies;
    CHECK(hxl_source(vm, "game/Enemy.hx", given, strlen(given)));
    CHECK(load(vm, program) && number(vm, "Main.run") == 5 && d.enemies == before);
    CHECK(hxl_source(vm, "game/Enemy.hx", NULL, 0));
    CHECK(load(vm, program) && number(vm, "Main.run") == 4);
    CHECK(!load(vm, "class Main { static var x = new game.Empty(); }") && strstr(hxl_error(vm), "Empty"));
    CHECK(!load(vm, "class Main { static var x = game.Nobody.x; }"));
    hxl_resolver(vm, NULL, NULL);
    CHECK(!load(vm, program));
    forget(&d);
    CHECK(d.asked > d.enemies);
    hxl_free(vm);
}

static void flags(void) {
    static const char program[] =
        "class Main {\n"
        "  static function run():Int return #if mobile 1 #elseif (level >= 3) 3 #else 2 #end;\n"
        "  static function dash():Int return #if low_end 1 #else 0 #end;\n"
        "  static function value():Int return haxe.macro.Compiler.getDefine('level') == '7' ? 7 : 0;\n"
        "}\n";
    HxlVM *vm = hxl_new();
    CHECK(load(vm, program) && number(vm, "Main.run") == 2 && number(vm, "Main.dash") == 0);
    CHECK(hxl_define(vm, "mobile", ""));
    CHECK(number(vm, "Main.run") == 2);          /* only for what is compiled later */
    CHECK(load(vm, program) && number(vm, "Main.run") == 1);
    CHECK(hxl_define(vm, "mobile", NULL) && hxl_define(vm, "level", "2") && load(vm, program) && number(vm, "Main.run") == 2);
    CHECK(hxl_define(vm, "level", "7") && hxl_define(vm, "low-end", "1") && load(vm, program));
    CHECK(number(vm, "Main.run") == 3 && number(vm, "Main.dash") == 1 && number(vm, "Main.value") == 7);
    /* the flags stay with the machine */
    CHECK(hxl_reload(vm, "Main.hx", program, strlen(program), NULL) && number(vm, "Main.run") == 3);
    CHECK(hxl_reload(vm, "Main.hx", program, strlen(program), NULL) && number(vm, "Main.dash") == 1);
    CHECK(!hxl_define(vm, "mobile", NULL) && strstr(hxl_error(vm), "mobile"));
    CHECK(!hxl_define(vm, NULL, "1") && !hxl_define(vm, "", "1") && !hxl_define(vm, "a b", "1") && !hxl_define(vm, "a=b", "1") && !hxl_define(vm, "1a", "1"));
    CHECK(!hxl_define(NULL, "a", "1"));
    CHECK(!hxl_define(vm, "a\xE9", "1"));
    CHECK(!hxl_define(vm, "\xC3\xA9", "1"));
    CHECK(hxl_define(vm, "game-level_2.dev", "1"));
    CHECK(hxl_define(vm, "game-level_2.dev", NULL));
    CHECK(number(vm, "Main.run") == 3);
    char name[32];
    for (int i = 0; i < 200; i++) { snprintf(name, sizeof name, "flag%d", i); CHECK(hxl_define(vm, name, "1")); }
    for (int i = 0; i < 200; i += 2) { snprintf(name, sizeof name, "flag%d", i); CHECK(hxl_define(vm, name, NULL)); }
    static const char many[] = "class Main { static function run():Int return #if (flag199 && !flag198 && flag1 && !flag0) 1 #else 0 #end; }";
    CHECK(load(vm, many) && number(vm, "Main.run") == 1);
    hxl_free(vm);
}

static bool nothing(HxlVM *vm, void *ud, size_t argc, const HxlValue *argv, HxlValue *out) {
    (void)vm; (void)ud; (void)argc; (void)argv; (void)out;
    return true;
}
/* All names that are missing, in the order of the program, and their signatures. */
static const char *missing(HxlVM *vm) {
    static char text[1024];
    const char *name, *signature;
    size_t n = 0;
    text[0] = 0;
    for (size_t i = 0; hxl_unbound(vm, i, &name, &signature); i++) n += (size_t)snprintf(text + n, sizeof text - n, "%s %s;", name, signature ? signature : "?");
    return text;
}
static void externs(void) {
    static const char program[] =
        "extern class Audio { static function play(name:String, ?volume:Float):Void; static function stop():Bool; }\n"
        "extern class Sprite { var x(get, never):Float; function new():Void; function move(by:Int):Sprite; }\n"
        "interface Shape { function area():Float; }\n"
        "class Main {\n"
        "  static function run():Int { Audio.play('a'); return Audio.stop() ? 1 : 0; }\n"
        "  static function sprite():Float { var s = new Sprite(); s.move(1); return s.x; }\n"
        "  static function shape(s:Shape):Float return s.area() + Math.sin(1) + haxe.Timer.stamp();\n"
        "}\n";
    HxlVM *vm = hxl_new();
    CHECK(!hxl_unbound(vm, 0, NULL, NULL) && !hxl_unbound(NULL, 0, NULL, NULL));
    CHECK(load(vm, program));
    const char *all = missing(vm);
    CHECK(strstr(all, "Audio.play (String, ?Float) -> Void;") && strstr(all, "Audio.stop () -> Bool;"));
    CHECK(strstr(all, "Sprite.new () -> Void;") && strstr(all, "Sprite.move (Int) -> Sprite;") && strstr(all, "Sprite.get_x ?;"));
    CHECK(!strstr(all, "area") && !strstr(all, "Main") && !strstr(all, "Math") && !strstr(all, "haxe"));
    CHECK(hxl_bind(vm, "Audio.play", "(String, ?Float) -> Void", nothing, NULL) && hxl_bind(vm, "Sprite.get_x", NULL, nothing, NULL));
    all = missing(vm);
    CHECK(!strstr(all, "play") && !strstr(all, "get_x") && strstr(all, "Audio.stop"));
    CHECK(hxl_unbound(vm, 0, NULL, NULL) && !hxl_unbound(vm, 99, NULL, NULL));
    CHECK(load(vm, "class Main { static function run():Int return 1; }") && !*missing(vm));
    hxl_free(vm);
}

/* Macros ask for files of a host that hands them out by name and cannot list anything. */
static const char *shelf(void *ud, const char *filename, size_t *length) {
    static const char *const files[][2] = {
        {"note.txt", "n"}, {"lib/note.txt", "l"}, {"lib/only.txt", "o"},
        {"game/Enemy.eval.hx", "package game;\nclass Enemy { public static function hits():Int return 9; }\n"},
        {"game/Enemy.hx", "package game;\nclass Enemy { public static function hits():Int return 6; }\n"}
    };
    (void)ud;
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        if (!strcmp(filename, files[i][0])) { *length = strlen(files[i][1]); return files[i][1]; }
    return NULL;
}
static bool said(HxlVM *vm, const char *name, const char *want) {
    HxlValue v;
    if (!hxl_call(vm, name, 0, NULL, &v) || v.kind != HXL_STRING) { fprintf(stderr, "%s\n", hxl_error(vm)); return false; }
    return v.as.string.length == strlen(want) && !memcmp(v.as.string.bytes, want, v.as.string.length);
}
static void paths(void) {
    static const char program[] =
        "import haxe.macro.*;\n"
        "class Main {\n"
        "  static macro function find(add:Bool) {\n"
        "    if (add) Compiler.addClassPath('lib');\n"
        "    var l = [for (n in ['note.txt', 'only.txt', 'none.txt', '/x']) try Context.resolvePath(n) catch (e:Dynamic) '-'];\n"
        "    return macro $v{l.join(' ')};\n"
        "  }\n"
        "  static function plain():String return find(false);\n"
        "  static function more():String return find(true);\n"
        "  static function run():Int return game.Enemy.hits();\n"
        "}\n";
    static const char std[] = "class Main { static macro function add() { haxe.macro.Compiler.include('haxe.crypto'); return macro 1; } static function run():Int return add(); }";
    static const char own[] = "class Main {\nstatic macro function add() { haxe.macro.Compiler.include('game'); return macro 1; }\nstatic function run():Int return add(); }";
    HxlVM *vm = hxl_new();
    hxl_resolver(vm, shelf, NULL);
    CHECK(load(vm, program) || (fprintf(stderr, "%s\n", hxl_error(vm)), 0));
    CHECK(said(vm, "Main.plain", "note.txt - - -") && said(vm, "Main.more", "lib/note.txt lib/only.txt - -"));
    CHECK(number(vm, "Main.run") == 6);
    CHECK(load(vm, std) && number(vm, "Main.run") == 1);
    CHECK(!load(vm, own) && strstr(hxl_error(vm), "Main.hx:3") && strstr(hxl_error(vm), "UNSUPPORTED"));
    hxl_free(vm);
}

/* The last component still matters after forty package names. */
static void long_package(void) {
    char pack[128] = "", path[160] = "", source[256], program[512];
    for (int i = 0; i < 42; i++) {
        strcat(pack, i ? ".p" : "p");
        strcat(path, "p/");
    }
    strcat(path, "Secret.hx");
    snprintf(source, sizeof source, "package %s; class Secret { static function value() return 7; }", pack);
    HxlVM *vm = hxl_new();
    CHECK(hxl_source(vm, path, source, strlen(source)));
    snprintf(program, sizeof program, "@:access(%s.Secret.value)"
             " class Main { static function run():Int return %s.Secret.value(); }", pack, pack);
    CHECK(load(vm, program) && number(vm, "Main.run") == 7);
    for (int i = 0; i < 2; i++) {
        snprintf(program, sizeof program, "import %s.Secret; @:access(%s.Secret.%s)"
                 " class Main { static function run():Int return Secret.value(); }",
                 pack, pack, i ? "other" : "value");
        if (i)
            CHECK(!load(vm, program) && strstr(hxl_error(vm), "private"));
        else
            CHECK(load(vm, program) && number(vm, "Main.run") == 7);
    }
    hxl_free(vm);
}

int main(void) {
    modules();
    long_package();
    paths();
    externs();
    flags();
    return CHECK_DONE();
}
