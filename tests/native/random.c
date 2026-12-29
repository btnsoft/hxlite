/* Random sequences of embedding calls, checked against a plain model in C. Public header and ISO C only.
   random [first] [last] [steps]: one VM for each seed. */
#include "libhxl.h"
#include "check.h"

#include <stdlib.h>

enum { NODES = 400, KIDS = 12, SLOTS = 12, NAME = 40 };

/* what the script's objects have to look like */
typedef struct Node { int32_t value; double weight; char name[NAME]; int name_n; int kids[KIDS], nkids; } Node;
typedef struct World {
    HxlVM *vm;
    Node node[NODES];
    int nodes;
    HxlValue slot[SLOTS];      /* kept references */
    int at[SLOTS];             /* their node or -1 */
    uint32_t seed;
    int depth, first_seed, step;
    long refused, reloads, native_calls;
    bool tight;
} World;

static uint32_t rnd(World *w, uint32_t n) {
    w->seed ^= w->seed << 13; w->seed ^= w->seed >> 17; w->seed ^= w->seed << 5;
    return w->seed % n;
}
static const char *const NAMES[] = {"", "a", "gövde", "日本語", "long name with many letters in it", "x\ty"};

#define EXPECT(w, x) do { check_count++; if (!(x)) { check_failed++; if (check_failed < 20) \
    fprintf(stderr, "seed %d step %d line %d: %s: %s\n", (w)->first_seed, (w)->step, __LINE__, #x, hxl_error((w)->vm) ? hxl_error((w)->vm) : "wrong value"); } } while (0)

/* An operation that may only fail when a limit is in force. */
static bool done(World *w, bool ok, int line) {
    if (ok) return true;
    const char *e = hxl_error(w->vm);
    w->refused++;
    check_count++;
    if (!w->tight || !e || (!strstr(e, "Out of memory") && !strstr(e, "Step limit"))) {
        check_failed++;
        fprintf(stderr, "seed %d step %d line %d: %s\n", w->first_seed, w->step, line, e ? e : "no reason given");
    }
    return false;
}
#define DONE(w, x) done(w, x, __LINE__)

static const char SOURCE[] =
    "class Node {\n"
    "	public var id:Int; public var value:Int = 0; public var weight:Float = 0.5; public var name:String = ''; public var kids:Array<Node> = [];\n"
    "	public var twice(get, set):Int;\n"
    "	function get_twice() return value * 2;\n"
    "	function set_twice(v:Int) { value = v >> 1; return v; }\n"
    "	public function new(id:Int, ?value:Int) { this.id = id; if (value != null) this.value = value; }\n"
    "	public function add(n:Node):Int return kids.push(n);\n"
    "	public function drop():Int { var k = kids.pop(); return k == null ? -1 : k.id; }\n"
    "	public function rename(s:String, n:Int):String { var b = new StringBuf(); for (i in 0...n) b.add(s); return name = b.toString(); }\n"
    "}\n"
    "extern class Host { static function nested(n:Node):Int; static function give(id:Int):Node; }\n"
    "class Main {\n"
    "	public static var roots:Array<Node> = [];\n"
    "	public static var made = 0;\n"
    "	static function sum(n:Node, depth:Int):Int { if (depth == 0) return n.id; var s = n.id * 31 + n.value; for (k in n.kids) s = s * 7 + sum(k, depth - 1); return s; }\n"
    "	static function check(n:Node):Int { var rubbish = [for (i in 0...20) 'text $i ${n.name}']; return sum(n, 3) + rubbish.length - 20; }\n"
    "	static function adder(n:Node):Int->Int { var calls = 0; return function(x) { n.value += x; return n.value + calls++ * 0; } }\n"
    "	static function pass(n:Node):Int return Host.nested(n) + n.value;\n"
    "	static function given(id:Int):Int { var n = Host.give(id); return n == null ? -1 : sum(n, 2); }\n"
    "	static function park(n:Node):Int return roots.push(n);\n"
    "	static function same(n:Node):Node return n;\n"
    "	static function refuse(n:Node):Int throw 'no ' + n.id;\n"
    "}\n";

static int32_t sum(World *w, int n, int depth) {
    const Node *x = &w->node[n];
    if (!depth) return n;
    uint32_t s = (uint32_t)n * 31u + (uint32_t)x->value;
    for (int i = 0; i < x->nkids; i++) s = s * 7u + (uint32_t)sum(w, x->kids[i], depth - 1);
    return (int32_t)s;
}

static int used(World *w) { for (int k = 0; k < 30; k++) { int i = (int)rnd(w, SLOTS); if (w->at[i] >= 0) return i; } return -1; }
static void put_slot(World *w, int i, const HxlValue *v, int n) {
    if (!DONE(w, hxl_keep(w->vm, v))) return;
    if (w->at[i] >= 0) EXPECT(w, hxl_release(w->vm, &w->slot[i]));
    w->slot[i] = *v;
    w->at[i] = n;
}
static bool create(World *w, int i) {
    if (w->nodes == NODES) return false;
    HxlValue a[2] = {hxl_int(w->nodes), hxl_int((int32_t)rnd(w, 1000))}, o;
    const bool both = rnd(w, 2);
    if (!DONE(w, hxl_create(w->vm, "Node", both ? 2 : 1, a, &o))) return false;
    Node *n = &w->node[w->nodes];
    memset(n, 0, sizeof *n);
    n->value = both ? a[1].as.i32 : 0;
    n->weight = 0.5;
    put_slot(w, i, &o, w->nodes);
    w->nodes++;
    return true;
}
static void compare(World *w, const HxlValue *o, int n) {
    HxlValue v;
    const Node *x = &w->node[n];
    size_t k;
    if (DONE(w, hxl_get(w->vm, o, "id", &v))) EXPECT(w, v.kind == HXL_INT && v.as.i32 == n);
    if (DONE(w, hxl_get(w->vm, o, "value", &v))) EXPECT(w, v.kind == HXL_INT && v.as.i32 == x->value);
    if (DONE(w, hxl_get(w->vm, o, "weight", &v))) EXPECT(w, v.kind == HXL_FLOAT && !(v.as.f64 < x->weight) && !(v.as.f64 > x->weight));
    if (DONE(w, hxl_get(w->vm, o, "name", &v))) EXPECT(w, v.kind == HXL_STRING && v.as.string.length == (size_t)x->name_n && !memcmp(v.as.string.bytes, x->name, v.as.string.length));
    if (DONE(w, hxl_get(w->vm, o, "kids", &v))) {
        EXPECT(w, hxl_length(w->vm, &v, &k) && k == (size_t)x->nkids);
        if (x->nkids) {
            const int i = (int)rnd(w, (uint32_t)x->nkids);
            HxlValue kid, id;
            if (DONE(w, hxl_at(w->vm, &v, (size_t)i, &kid)) && DONE(w, hxl_get(w->vm, &kid, "id", &id))) EXPECT(w, id.as.i32 == x->kids[i]);
        }
        EXPECT(w, !hxl_at(w->vm, &v, k, &v));
    }
}

static void step(World *w);
static bool nested(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    World *w = ud;
    HxlValue id;
    w->native_calls++;
    if (argc != 1 || !hxl_get(vm, &a[0], "id", &id)) return false;
    const int n = id.as.i32;
    w->depth++;
    for (int i = (int)rnd(w, 6); i > 0 && w->depth < 4; i--) step(w);
    w->depth--;
    compare(w, &a[0], n);          /* the argument lasts until the function returns */
    if (!rnd(w, 6)) return hxl_fail(vm, "nested refused");
    *out = hxl_int(n);
    return true;
}
static bool give(HxlVM *vm, void *ud, size_t argc, const HxlValue *a, HxlValue *out) {
    World *w = ud;
    (void)argc;
    const int i = a[0].as.i32;
    if (i < 0 || w->at[i] < 0) { *out = hxl_null(); return true; }
    if (rnd(w, 2)) hxl_collect(vm);
    *out = w->slot[i];
    return true;
}

static void reload(World *w) {
    /* all slots go through a static variable; the references end */
    static const char *const state[] = {"Main.roots", "Main.made"};
    static const char *const need[] = {"Main.check", "(Node) -> Int"};
    HxlValue l, v;
    if (!DONE(w, hxl_array(w->vm, &l)) || !DONE(w, hxl_keep(w->vm, &l))) return;
    bool ok = true;
    for (int i = 0; i < SLOTS && ok; i++) { v = hxl_null(); ok = DONE(w, hxl_put(w->vm, &l, (size_t)i, w->at[i] < 0 ? &v : &w->slot[i])); }
    if (ok) ok = DONE(w, hxl_set_static(w->vm, "Main.roots", &l));
    EXPECT(w, hxl_release(w->vm, &l));
    if (!ok) return;
    static char text[sizeof SOURCE + 100];
    const bool broken = rnd(w, 3) == 0;
    const int n = snprintf(text, sizeof text, "%s%s", SOURCE, broken ? "class Broken { static function f():Int return 'x'; }" : "class Extra { static function f():Int return 1; }");
    const HxlReload o = {need, 1, state, 2};
    if (hxl_reload(w->vm, "Main.hx", text, (size_t)n, &o)) {
        EXPECT(w, !broken);
        w->reloads++;
        for (int i = 0; i < SLOTS; i++) if (w->at[i] >= 0) { EXPECT(w, !hxl_get(w->vm, &w->slot[i], "id", &v)); }
        const bool tight = w->tight;
        hxl_limit_memory(w->vm, 0);
        w->tight = false;
        EXPECT(w, hxl_get_static(w->vm, "Main.roots", &l));
        for (int i = 0; i < SLOTS; i++) {
            HxlValue x;
            EXPECT(w, hxl_at(w->vm, &l, (size_t)i, &x));
            if (w->at[i] < 0) EXPECT(w, x.kind == HXL_NULL);
            else { EXPECT(w, hxl_keep(w->vm, &x)); w->slot[i] = x; compare(w, &x, w->at[i]); }
        }
        w->tight = tight;
        if (tight) hxl_limit_memory(w->vm, hxl_usage(w->vm).memory + 100000);
    } else {
        const char *e = hxl_error(w->vm);
        EXPECT(w, e && (broken ? strstr(e, "String should be Int") != NULL || w->tight : w->tight && strstr(e, "Out of memory")));
        for (int i = 0; i < SLOTS; i++) if (w->at[i] >= 0) compare(w, &w->slot[i], w->at[i]);
    }
}

static void step(World *w) {
    HxlVM *vm = w->vm;
    HxlValue v, r, a[2];
    const int i = used(w), j = used(w);
    const uint32_t what = rnd(w, 24);
    if (i < 0 || j < 0 || what < 3) { create(w, (int)rnd(w, SLOTS)); return; }
    Node *n = &w->node[w->at[i]];
    const int id = w->at[i];
    switch (what) {
    case 3: case 4: compare(w, &w->slot[i], id); break;
    case 5: v = hxl_int((int32_t)rnd(w, 100000)); if (DONE(w, hxl_set(vm, &w->slot[i], "value", &v))) n->value = v.as.i32; break;
    case 6: v = hxl_int((int32_t)rnd(w, 9)); if (DONE(w, hxl_set(vm, &w->slot[i], "weight", &v))) n->weight = v.as.i32; break;
    case 7: {
        const char *t = NAMES[rnd(w, sizeof NAMES / sizeof *NAMES)];
        v = hxl_string(t);
        if (DONE(w, hxl_set(vm, &w->slot[i], "name", &v))) { n->name_n = (int)strlen(t); memcpy(n->name, t, strlen(t)); }
        break;
    }
    case 8: case 9:
        if (n->nkids == KIDS) break;
        if (what == 8) { if (DONE(w, hxl_method(vm, &w->slot[i], "add", 1, &w->slot[j], &r))) { n->kids[n->nkids++] = w->at[j]; EXPECT(w, r.as.i32 == n->nkids); } }
        else if (DONE(w, hxl_get(vm, &w->slot[i], "kids", &v)) && DONE(w, hxl_put(vm, &v, (size_t)n->nkids, &w->slot[j]))) n->kids[n->nkids++] = w->at[j];
        break;
    case 10: if (DONE(w, hxl_method(vm, &w->slot[i], "drop", 0, NULL, &r))) { EXPECT(w, r.as.i32 == (n->nkids ? n->kids[n->nkids - 1] : -1)); if (n->nkids) n->nkids--; } break;
    case 11: case 12: if (DONE(w, hxl_call(vm, "Main.check", 1, &w->slot[i], &r))) EXPECT(w, r.as.i32 == sum(w, id, 3)); break;
    case 13: EXPECT(w, hxl_release(vm, &w->slot[i])); w->at[i] = -1; break;
    case 14: if (DONE(w, hxl_call(vm, "Main.same", 1, &w->slot[i], &r))) put_slot(w, (int)rnd(w, SLOTS), &r, id); break;      /* a reference of its own */
    case 15: hxl_collect(vm); break;
    case 16: {
        if (!DONE(w, hxl_call(vm, "Main.adder", 1, &w->slot[i], &v)) || !DONE(w, hxl_keep(vm, &v))) break;
        for (int k = 0; k < 3; k++) {
            a[0] = hxl_int((int32_t)rnd(w, 50));
            if (DONE(w, hxl_apply(vm, &v, 1, a, &r))) { n->value += a[0].as.i32; EXPECT(w, r.as.i32 == n->value); }
        }
        EXPECT(w, hxl_release(vm, &v));
        break;
    }
    case 17:
        if (hxl_call(vm, "Main.pass", 1, &w->slot[i], &r)) EXPECT(w, r.as.i32 == id + w->node[id].value);
        else EXPECT(w, w->tight || (hxl_error(vm) && strstr(hxl_error(vm), "nested refused")));
        break;
    case 18: a[0] = hxl_int(rnd(w, 4) ? i : -1); if (DONE(w, hxl_call(vm, "Main.given", 1, a, &r))) EXPECT(w, r.as.i32 == (a[0].as.i32 < 0 ? -1 : sum(w, id, 2))); break;
    case 19: EXPECT(w, !hxl_call(vm, "Main.refuse", 1, &w->slot[i], &r)); EXPECT(w, hxl_error(vm) && (w->tight || strstr(hxl_error(vm), "no "))); break;
    case 20: {
        const int k = (int)rnd(w, 6);
        a[0] = hxl_string("ab"); a[1] = hxl_int(k);
        if (DONE(w, hxl_method(vm, &w->slot[i], "rename", 2, a, &r))) {
            n->name_n = 2 * k;
            for (int q = 0; q < k; q++) memcpy(n->name + 2 * q, "ab", 2);
            EXPECT(w, r.as.string.length == (size_t)n->name_n);
        }
        break;
    }
    case 21:
        v = hxl_int(8);
        if (DONE(w, hxl_set(vm, &w->slot[i], "twice", &v))) n->value = 4;
        if (DONE(w, hxl_get(vm, &w->slot[i], "twice", &r))) EXPECT(w, r.as.i32 == n->value * 2);
        break;
    case 22:                          /* wrong uses change nothing */
        v = hxl_string("text");
        EXPECT(w, !hxl_set(vm, &w->slot[i], "value", &v));
        EXPECT(w, !hxl_set(vm, &w->slot[i], "missing", &v));
        EXPECT(w, !hxl_method(vm, &w->slot[i], "add", 1, &v, &r));
        EXPECT(w, !hxl_call(vm, "Main.check", 0, NULL, &r));
        EXPECT(w, !hxl_at(vm, &w->slot[i], 0, &r));
        compare(w, &w->slot[i], id);
        break;
    default:
        if (w->depth) { EXPECT(w, !hxl_reload(vm, "Main.hx", SOURCE, sizeof SOURCE - 1, NULL)); break; }
        if (rnd(w, 4) == 0) { reload(w); break; }
        w->tight = !w->tight;
        hxl_limit_memory(vm, w->tight ? hxl_usage(vm).memory + rnd(w, 30000) : 0);
        hxl_limit_steps(vm, w->tight && rnd(w, 2) ? 30 + rnd(w, 200) : 0);
    }
}

int main(int argc, char **argv) {
    const int first = argc > 1 ? atoi(argv[1]) : 1, last = argc > 2 ? atoi(argv[2]) : 12, steps = argc > 3 ? atoi(argv[3]) : 1500;
    static World w;
    long refused = 0, reloads = 0, natives = 0;
    for (int s = first; s <= last; s++) {
        memset(&w, 0, sizeof w);
        w.first_seed = s;
        w.seed = (uint32_t)s * 2654435761u | 1u;
        for (int i = 0; i < SLOTS; i++) w.at[i] = -1;
        w.vm = hxl_new();
        CHECK(hxl_bind(w.vm, "Host.nested", "(Node) -> Int", nested, &w) && hxl_bind(w.vm, "Host.give", "(Int) -> Node", give, &w));
        EXPECT(&w, hxl_compile(w.vm, "Main.hx", SOURCE, sizeof SOURCE - 1));
        for (w.step = 0; w.step < steps && w.nodes < NODES; w.step++) step(&w);
        hxl_limit_memory(w.vm, 0);
        hxl_limit_steps(w.vm, 0);
        w.tight = false;
        for (int i = 0; i < SLOTS; i++) if (w.at[i] >= 0) { compare(&w, &w.slot[i], w.at[i]); EXPECT(&w, hxl_release(w.vm, &w.slot[i])); }
        HxlValue none;
        EXPECT(&w, hxl_array(w.vm, &none));
        EXPECT(&w, hxl_set_static(w.vm, "Main.roots", &none));
        hxl_free(w.vm);
        refused += w.refused; reloads += w.reloads; natives += w.native_calls;
    }
    printf("%ld refused by a limit, %ld reloads, %ld host calls\n", refused, reloads, natives);
    return CHECK_DONE();
}
