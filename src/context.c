/* Running macros: the compile time machine, haxe.macro.Context and build macros.
 *
 * The way of a macro call (macro.h describes the two compilers and the two machines):
 *
 *   macro_expand()        load_macro_twin() finds the function on the macro side,
 *     convert_arguments() turns the syntax of the call into values,
 *     enter_macro()       pushes a MacCtx and runs the bytecode; a service the script calls comes
 *                         back through API() and guard_service() to the compiler,
 *     un_expr()           reads the answer, while the MacCtx is still in place for messages,
 *     leave_macro()       pops the MacCtx.
 *
 * Build macros, --macro calls and events take the same way from enter_macro() on.
 *
 * What is put back when something fails (a FAIL is a longjmp):
 *   inside the script     enter_macro() pops its MacCtx and restores gc_off, then passes it on
 *   outside of it         nobody pops. Either the compilation ends, or a surrounding
 *                         guard_service() restores MacCtx, depth, temps and gc_off as they were
 *                         when its script asked, and the typer state is restored by attempt()
 *
 * Sections: life cycle, failures, services, program elements as values, typed trees as values,
 * values as typed trees and types, haxe.macro.Context by topic, haxe.macro.Compiler, table of
 * services, arguments of a macro, calls, build macros. */
#include "macro.h"
#include "driver.h"
#include "lexer.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

void module_import(Compiler *c, Module *m, TypeDecl *td);       /* typeload.c */

/* ---- life cycle ---- */

/* The macro side of a program, made when it is first needed. Its machine counts its memory against
 * the budget of the owner (mem.up) and shares the table of names. */
Mac *mac_get(Compiler *c) {
    if (c->mac)
        return c->mac;
    Mac *m = ANEW(CA(c), Mac);
    VM *owner = c->vm;
    VM *v = mem_alloc(&owner->mem, sizeof *v);
    memset(v, 0, sizeof *v);
    mem_init(&v->mem);
    v->mem.oom = owner->mem.oom;
    v->mem.up = &owner->mem;
    owner->sub = v; /* from here on mac_release() finds it, also after running out of memory */
    v->at = owner->at;
    arena_init(&v->code, &v->mem);
    vm_init(v);
    v->max_steps = owner->max_steps;
    v->permissions = owner->permissions;
    v->out = owner->out;
    v->out_ud = owner->out_ud;
    v->pr.file = owner->pr.file;
    v->invocation = owner->invocation;
    v->mac = m;
    m->vm = v;
    m->main = c;
    c->mac = m;

    Compiler *mc = ANEW(CA(c), Compiler);
    comp_init(mc, c->k, c->at, c->loader, true, false, NULL);
    /* #if in macro code sees the flags of the program, too */
    for (const Define *d = c->defs; d; d = d->next)
        comp_define(mc, d->name->s, d->value->s);
    mc->mac = m;
    mc->main = c;
    mc->vm = v;
    c->macro = m->mc = mc;
    return m;
}

/* Frees the macro machine of a VM if there is one. Mac itself goes away with the arena. */
void mac_release(VM *owner) {
    VM *v = owner->sub;
    if (!v)
        return;
    owner->sub = NULL;
    /* cached strings of shared names belonged to the other heap */
    for (uint32_t i = 0; owner->at->slots && i <= owner->at->mask; i++) {
        for (Atom *a = owner->at->slots[i]; a; a = a->next)
            a->rt = NULL;
    }
    vm_release(v);
    mem_free_all(&v->mem);
    mem_free(&owner->mem, v);
}

/* ---- failures ---- */

/* The byte offset n characters after byte offset `from`, at most the end of the text. */
static int skip_chars(const SrcFile *f, int from, int n) {
    int at = from;
    for (; n > 0 && at < (int)f->len; n--) {
        do
            at++;
        while (at < (int)f->len && ((unsigned char)f->text[at] & 0xC0) == 0x80);
    }
    return at;
}

static SrcFile *ensure_known_file(Mac *m, const char *path, int min_len);

/* Where the exception that ended the macro was thrown; `call` when that is no code of the user. */
static Pos uncaught_pos(Mac *m, Pos call) {
    VM *vm = m->vm;
    SrcFile *f = vm->exc_file;
    if (f && !f->is_std && !f->text)
        f = ensure_known_file(m, f->path, 0);
    if (!f || vm->exc_native || f->is_std || !f->text)
        return call;
    int at = 0;
    for (int line = 1; line < vm->exc_line && at < (int)f->len; at++) {
        if (f->text[at] == '\n')
            line++;
    }
    at = skip_chars(f, at, vm->exc_col - 1);
    return (Pos){f, at, at + 1};
}

/* The exception that ended a call into the macro machine becomes a compiler error at p. */
static _Noreturn void raise_exc(Mac *m, Compiler *c, Pos p) {
    VM *vm = m->vm;
    Value e = vm->exc;
    vm->exc = NULLV;
    vm->hard = false;
    bool gc = vm->gc_off;
    vm->gc_off = true; /* e is no root any more */

    /* the error object made by guard_service() comes back untouched: the original error goes on */
    if (e.t == V_OBJ && vm->host_ref.t == V_OBJ && e.u.o == vm->host_ref.u.o) {
        c->k->diag = m->last;
        vm->gc_off = gc;
        hx_rethrow(c->k);
    }
    if (is_obj(e, O_INST) && !strcmp(AS(Inst, e)->cls->name->s, "haxe.macro.Error")) {
        Value text = fget(m, e, "__message");
        const char *msg = "";
        if (is_obj(text, O_STR))
            msg = arena_strndup(CA(c), AS(Str, text)->s, AS(Str, text)->len);
        Pos at = un_pos(fget(m, e, "pos"), p);
        /* forwarding the text of a caught compiler error keeps its category */
        const bool forwarded = m->last.msg && !strcmp(m->last.msg, msg);
        const char *code = forwarded ? hx_sprintf(c->k, "%s", m->last.code) : "MACRO_CONTEXT";
        vm->gc_off = gc;
        FAIL(c, code, at, "%s", msg);
    }
    if (vm->exiting) { /* Sys.exit ends the compilation */
        m->main->vm->exiting = true;
        m->main->vm->exit_code = vm->exit_code;
        vm->gc_off = gc;
        FAIL(c, "EXIT", p, "Compilation ended by Sys.exit(%d)", vm->exit_code);
    }

    /* to_str() may run code of the script, which changes where the last exception was */
    p = uncaught_pos(m, p);
    Str *text;
    bool ok = to_str(vm, e, &text);
    vm->exc = NULLV;
    vm->gc_off = gc;
    FAIL(c, "MACRO_CONTEXT", p, "Uncaught exception %s", ok ? text->s : "?");
}

/* new haxe.macro.Error(message, pos). False when the constructor has thrown. */
static bool new_error_object(Mac *m, Value message, Value pos, Value *out) {
    Decl *d = macro_decl(m->mc, "haxe.macro.Expr", "Error");
    Value args[3] = {message, pos, NULLV};
    return vm_new(m->vm, code_class(m->mc, m->vm, d), args, 3, out);
}

/* ---- services ---- */

/* A function of haxe.macro.* that is written in C: n arguments in a, the result goes to *r, which
 * is null before. */
typedef void (*Service)(Mac *m, Value *a, int n, Value *r);

typedef struct ServiceCall {
    Mac *m;
    Service fn;
    Value a[8];
    int n;
    Value r;
} ServiceCall;

static void run_service(Compiler *c, void *ud) {
    (void)c;
    ServiceCall *call = ud;
    call->fn(call->m, call->a, call->n, &call->r);
}

/* Error codes "THROW" and "THROW:X" mark what is not a matter of the program but of the call. The
 * script gets a plain exception; X is the category should the text be reported after all. */
static bool is_plain_exception(const Diag *d) {
    return !strncmp(d->code, "THROW", 5);
}

static void drop_throw_prefix(Diag *d) {
    char category[sizeof d->code];
    snprintf(category, sizeof category, "%s", d->code[5] ? d->code + 6 : "MACRO_CONTEXT");
    memcpy(d->code, category, sizeof category);
}

/* Throws m->last as a haxe.macro.Error. host_ref remembers the object: when it leaves the macro
 * uncaught, raise_exc() continues with the error itself. */
static void throw_last_error(Mac *m) {
    VM *vm = m->vm;
    const char *msg = m->last.msg ? m->last.msg : "";
    Pos at = m->last.pos;
    if (at.f && at.f->outer && !at.f->within) {
        /* text without a place of its own */
        at = (Pos){at.f->outer, at.f->shift, at.f->shift + at.f->span};
    }
    Value message = OBJV(str_new(vm, msg, strlen(msg))), error;
    if (new_error_object(m, message, mk_pos(m, at), &error))
        vm->exc = vm->host_ref = error;
}

/* Runs a service for a script. Compiler errors inside become exceptions of the script.
 * attempt() rolls back the typer; what belongs to the macro side is put back here, because a
 * service may have entered other macros that never got to leave. An error that cannot be rolled
 * back passes through attempt() and leaves this function as well, then enter_macro() cleans up.
 * Collection is off meanwhile, services keep their values in C locals. */
static bool guard_service(VM *vm, Service fn, Value *a, int n, Value *ret) {
    Mac *m = vm->mac;
    if (!m)
        return vm_throw(vm, "The compiler can only be asked while a macro runs");
    Compiler *c = m->cur->c;
    ServiceCall call = {.m = m, .fn = fn, .n = n < 8 ? n : 8};
    memcpy(call.a, a, sizeof *a * (size_t)call.n);

    bool gc = vm->gc_off;
    int temps = vm->ntemps;
    MacCtx *cur = m->cur;
    int depth = m->depth;
    Atom *arg_name = c->arg_name;
    vm->gc_off = true;
    m->want = NULL;
    c->arg_name = NULL;
    bool ok = attempt(c, run_service, &call);
    c->arg_name = arg_name;
    m->cur = cur;
    m->depth = depth;
    vm->ntemps = temps;

    if (ok) {
        *ret = call.r;
    } else {
        m->last = c->k->diag;
        c->k->diag.set = false;
        if (is_plain_exception(&m->last)) {
            drop_throw_prefix(&m->last);
            vm->gc_off = gc;
            return vm_throw(vm, "%s", m->last.msg);
        }
        throw_last_error(m);
    }
    vm->gc_off = gc;
    return ok;
}

/* API(name) { USE; ... } defines the service name_() and, under the plain name, the native function
 * that runs it behind guard_service(). The body sees m, the arguments a and n, and the result r.
 * Up to 8 arguments arrive; reading one of them that was not given yields null. */
#define API(name)                                                                                  \
    static void name##_(Mac *m, Value *a, int n, Value *r);                                        \
    static bool name(VM *vm, Value *a, int n, Value *r) {                                          \
        return guard_service(vm, name##_, a, n, r);                                                \
    }                                                                                              \
    static void name##_(Mac *m, Value *a, int n, Value *r)
/* Not every service needs all of its parameters. */
#define USE (void)m, (void)a, (void)n, (void)r
/* The compiler the innermost macro works for: the program's, or the macro side's when a macro is
 * used by macro code. Needs a local `m`. */
#define C (m->cur->c)

/* ---- program elements as values ---- */

static Value str(Mac *m, const char *s) {
    return OBJV(str_new(m->vm, s, strlen(s)));
}

/* obj(m, "name", value, ..., (char *)NULL) */
static Value obj(Mac *m, const char *k, ...) {
    AnonO *o = anon_new(m->vm, 8);
    va_list ap;
    va_start(ap, k);
    for (; k; k = va_arg(ap, const char *)) {
        Value v = va_arg(ap, Value);
        anon_set(m->vm, o, ATOM(m->mc, k), v);
    }
    va_end(ap);
    return OBJV(o);
}

static Value arr(Mac *m) {
    return OBJV(arr_new(m->vm, 4));
}

static void push(Mac *m, Value list, Value v) {
    arr_push(m->vm, AS(Arr, list), v);
}

/* A function of the script that is written in C and gets `self` as its first argument. */
static Value closure(Mac *m, Native fn, const char *name, int nargs, Value self) {
    Proto *p = ANEW(&m->vm->code, Proto);
    p->name = ATOM(m->mc, name);
    p->cls = "";
    p->native = fn;
    p->nargs = nargs + 1;
    FuncO *f = func_new(m->vm, p, 0);
    f->self = self;
    f->bound = true;
    return OBJV(f);
}

static Value new_string_map(Mac *m) {
    Value map;
    Class *k = code_class(m->mc, m->vm, std_type(m->mc, "haxe.ds.StringMap"));
    if (!vm_new(m->vm, k, NULL, 0, &map))
        raise_exc(m, C, m->cur->pos);
    return map;
}

static Value map_method(Mac *m, Value map, const char *name) {
    Value method = NULLV;
    vm_get_field(m->vm, map, ATOM(m->mc, name), &method);
    return method;
}

/* Calls a function of the script; what it throws becomes a compiler error. */
static Value call_script(Mac *m, Value fn, Value *args, int n) {
    Value result;
    if (!vm_run(m->vm, fn, args, n, &result))
        raise_exc(m, C, m->cur->pos);
    return result;
}

static Value type_val(Mac *m, Type *t);
static Value followed_type_val(Mac *m, Type *t);
static Value enum_field_val(Mac *m, Field *f);

/* The class that holds the functions of an abstract. */
static const char *impl_path(Compiler *c, Decl *d) {
    const Atom *pack = d->mod->pack;
    if (d->impl_path)
        return d->impl_path->s;
    if (pack->len)
        return hx_sprintf(c->k, "%s._%s.%s_Impl_", pack->s, d->mod->name->s, d->name->s);
    return hx_sprintf(c->k, "_%s.%s_Impl_", d->mod->name->s, d->name->s);
}

/* It exists unless a core type has nothing to put there. */
static bool has_impl(const Decl *d) {
    if (d->k != D_ABSTRACT)
        return false;
    const bool empty = !d->fields.n && !d->statics.n && !d->ctor && !(d->ast && d->ast->fields.n);
    return !(d->flags & DF_CORE && empty);
}

/* Of the metadata of an abstract its class gets what concerns functions, the last one first. The
 * copy is made once and kept, because scripts may edit it through the returned place. */
Meta **ensure_impl_meta(Compiler *c, Decl *d) {
    static const char *const kept[] = {
        ":using",        ":build",  ":coreApi",    ":allow",     ":access",
        ":enum",         ":dce",    ":native",     ":hlNative",  ":jsRequire",
        ":pythonImport", ":expose", ":deprecated", ":phpGlobal", ":publicFields",
    };
    for (Meta *q = d->impl_metas ? NULL : d->meta; q; q = q->next) {
        for (size_t i = 0; i < sizeof kept / sizeof *kept; i++) {
            if (strcmp(q->name->s, kept[i]))
                continue;
            Meta *copy = ANEW(CA(c), Meta);
            *copy = *q;
            copy->next = d->impl_meta;
            d->impl_meta = copy;
        }
    }
    d->impl_metas = true;
    return &d->impl_meta;
}

/* haxe.macro.Type.Ref<T>: {get, toString} around a handle. The structure behind it is built anew by
 * every get(), so it shows the state of the program at that time. */
static Value ref_value(Mac *m, Handle *h);

API(ref_get) {
    USE;
    *r = ref_value(m, AS(Handle, a[0]));
}

/* A constant given as a type argument is a class named after it: I5, F1.5, Stext or Expr. */
static const char *constant_param_name(Mac *m, const Decl *d) {
    const Expr *e = d->scope; /* such a declaration keeps its expression there */
    char mark = 0;
    if (e->k == E_INT)
        mark = 'I';
    else if (e->k == E_FLOAT)
        mark = 'F';
    else if (e->k == E_STRING)
        mark = 'S';
    return mark ? hx_sprintf(C->k, "%c%s", mark, e->name->s) : "Expr";
}

static const char *ref_text(Mac *m, const Handle *h) {
    switch (h->tag) {
    case H_CLASS: {
        Decl *d = h->p;
        if (d->flags & DF_CONST_PARAM)
            return constant_param_name(m, d);
        return d->k == D_ABSTRACT ? impl_path(C, d) : d->path->s;
    }
    case H_ENUM:
    case H_DEF:
    case H_ABSTRACT:
        return ((Decl *)h->p)->path->s;
    case H_FIELD:
        return ((Field *)h->p)->name->s;
    case H_CTOR:
        return "new";
    case H_ANON:
        return "<anonymous>";
    case H_MONO:
        return "<mono>";
    default:
        return "ref";
    }
}

API(ref_str) {
    USE;
    *r = str(m, ref_text(m, AS(Handle, a[0])));
}

static Value new_ref(Mac *m, HandleTag tag, void *p) {
    Value h = mk_handle(m, tag, p);
    return obj(m, "get", closure(m, ref_get, "get", 0, h),
               "toString", closure(m, ref_str, "toString", 0, h), (char *)NULL);
}

static Value decl_ref(Mac *m, Decl *d) {
    switch (d->k) {
    case D_ENUM: return new_ref(m, H_ENUM, d);
    case D_TYPEDEF: return new_ref(m, H_DEF, d);
    case D_ABSTRACT: return new_ref(m, H_ABSTRACT, d);
    default: return new_ref(m, H_CLASS, d);
    }
}

/* The conversion of syntax for the innermost macro. */
static Cv values(Mac *m) {
    return (Cv){.c = C, .m = m, .mode = CV_VALUE};
}

/* haxe.macro.Type.MetaAccess. Its handle holds the place of the list: edits reach the program. */
static Meta **meta_place(Value access) {
    return AS(Handle, access)->p;
}

API(meta_get) {
    USE;
    Cv x = values(m);
    *r = cv_metas(&x, *meta_place(a[0])).v;
}

API(meta_has_) {
    USE;
    if (!is_obj(a[1], O_STR))
        return;
    *r = BOOLV(meta_find(*meta_place(a[0]), AS(Str, a[1])->s) != NULL);
}

API(meta_extract) {
    USE;
    Cv x = values(m);
    Value all = cv_metas(&x, *meta_place(a[0])).v;
    *r = arr(m);
    Meta *q = *meta_place(a[0]);
    for (int i = 0; q; q = q->next, i++) {
        if (is_obj(a[1], O_STR) && !strcmp(q->name->s, AS(Str, a[1])->s))
            push(m, *r, AS(Arr, all)->v[i]);
    }
}

/* add(name, params, pos) */
API(meta_add) {
    USE;
    Meta **list = meta_place(a[0]), *q = ANEW(CA(C), Meta);
    if (!is_obj(a[1], O_STR))
        FAIL(C, "MACRO_CONTEXT", m->cur->pos, "Invalid metadata name");
    q->name = str_to_atom(m->vm, AS(Str, a[1]));
    q->pos = un_pos(a[3], m->cur->pos);
    if (is_obj(a[2], O_ARR)) {
        for (int i = 0; i < AS(Arr, a[2])->n; i++)
            VPUSH(CA(C), &q->params, un_expr(m, AS(Arr, a[2])->v[i], q->pos));
    }
    q->next = *list;
    *list = q;
}

API(meta_remove) {
    USE;
    if (!is_obj(a[1], O_STR))
        return;
    for (Meta **at = meta_place(a[0]); *at;) {
        if (!strcmp((*at)->name->s, AS(Str, a[1])->s))
            *at = (*at)->next;
        else
            at = &(*at)->next;
    }
}

static Value meta_access(Mac *m, Meta **list) {
    Value h = mk_handle(m, H_META, list);
    return obj(m, "get", closure(m, meta_get, "get", 0, h),
               "extract", closure(m, meta_extract, "extract", 1, h),
               "add", closure(m, meta_add, "add", 3, h),
               "remove", closure(m, meta_remove, "remove", 1, h),
               "has", closure(m, meta_has_, "has", 1, h), (char *)NULL);
}

static Value params_val(Mac *m, TParams *ps) {
    Value l = arr(m);
    for (int i = 0; i < ps->n; i++) {
        TParam *p = &ps->v[i];
        push(m, l, obj(m, "name", str_atom(m->vm, p->d->name), "t", type_val(m, p->t),
                       "defaultType", p->def ? type_val(m, p->def) : NULLV, (char *)NULL));
    }
    return l;
}

static Value types_val(Mac *m, Type **p, int n) {
    Value l = arr(m);
    for (int i = 0; i < n; i++)
        push(m, l, type_val(m, p[i]));
    return l;
}

static Value acc_val(Mac *m, AccKind k) {
    static const char *const names[] = {
        [ACC_NORMAL] = "AccNormal",
        [ACC_NO] = "AccNo",
        [ACC_NEVER] = "AccNever",
        [ACC_CALL] = "AccCall",
        [ACC_INLINE] = "AccInline",
        [ACC_REQUIRE] = "AccNever",
    };
    return mk_enum(m, "Type.VarAccess", names[k], NULL, 0);
}

/* A method of an abstract is a function that gets the value first. */
static Type *impl_field_type(Mac *m, Field *f) {
    Type *t = field_type(C, f), *fn = ty_follow(C, t);
    if (!(f->flags & FF_IMPL) || f->kind == F_VAR || fn->k != TY_FUN)
        return t;
    if (!strcmp(f->name->s, "new"))
        return ty_fun(C, fn->fn.a, fn->fn.n, f->owner->self);
    TArg *args = arena_alloc(CA(C), sizeof *args * (size_t)(fn->fn.n + 1));
    args[0] = (TArg){ATOM(C, "this"), false, f->owner->under ? f->owner->under : f->owner->self};
    memcpy(args + 1, fn->fn.a, sizeof *args * (size_t)fn->fn.n);
    return ty_fun(C, args, fn->fn.n + 1, fn->fn.ret);
}

static Value field_kind_val(Mac *m, Field *f) {
    static const char *const method_kinds[] = {
        [M_NORMAL] = "MethNormal",
        [M_INLINE] = "MethInline",
        [M_DYNAMIC] = "MethDynamic",
        [M_MACRO] = "MethMacro",
    };
    if (f->kind == F_METHOD) {
        Value k = mk_enum(m, "Type.MethodKind", method_kinds[f->meth], NULL, 0);
        return mk_enum(m, "Type.FieldKind", "FMethod", &k, 1);
    }
    Value k[2] = {acc_val(m, f->read), acc_val(m, f->write)};
    /* a final variable of an instance is written by the constructor alone */
    if (f->flags & FF_FINAL && !(f->flags & FF_STATIC) && f->read == ACC_NORMAL && f->owner &&
        f->owner->k == D_CLASS)
        k[1] = mk_enum(m, "Type.VarAccess", "AccCtor", NULL, 0);
    return mk_enum(m, "Type.FieldKind", "FVar", k, 2);
}

enum { MAX_RUNNING = 60 }; /* macros inside each other */

/* To be called before a macro has code typed: a build macro first gets all classes built that still
 * wait. Their macros run inside this one, so near the limit they keep their turn instead. */
static void before_typing(Mac *m) {
    if (m->cur && m->cur->build && m->depth < MAX_RUNNING - 12)
        build_waiting(C);
}

/* Type.TLazy asks for the type when the script calls it. */
API(field_type_now) {
    USE;
    Field *f = AS(Handle, a[0])->p;
    if (!m->following)
        before_typing(m);
    m->following = false;
    if (has_untyped_body(f))
        type_field_body(C, f);
    *r = type_val(m, impl_field_type(m, f));
}

/* The type of a field. While classes are being built, one with a body or a value is handed out as
 * TLazy: typing that code now would be too early. */
static Value field_type_val(Mac *m, Field *f) {
    const bool building = m->cur && m->cur->build;
    const bool built = !f->owner || (!building && C->bodies && f->owner->phase >= PH_CHECKED);
    if (!built && has_untyped_body(f)) {
        Value get = closure(m, field_type_now, "get", 0, mk_handle(m, H_FIELD, f));
        return mk_enum(m, "Type.Type", "TLazy", &get, 1);
    }
    return type_val(m, impl_field_type(m, f));
}

static bool field_expr_val(VM *vm, Value *a, int n, Value *r);

/* haxe.macro.Type.ClassField */
static Value field_val(Mac *m, Field *f) {
    Value kind = field_kind_val(m, f);
    const bool abstract_ctor = f->owner && f->owner->k == D_ABSTRACT && !strcmp(f->name->s, "new");
    return obj(m, "name", abstract_ctor ? str(m, "_new") : str_atom(m->vm, f->name), "type",
               field_type_val(m, f), "isPublic", BOOLV(f->flags & FF_PUBLIC), "isExtern",
               BOOLV(f->ast && f->ast->flags & AC_EXTERN), /* not that its class is */
               "isFinal", BOOLV(f->flags & FF_FINAL), "isAbstract", BOOLV(f->flags & FF_ABSTRACT),
               "params", params_val(m, &f->params), "meta", meta_access(m, &f->meta), "kind", kind,
               "expr", closure(m, field_expr_val, "expr", 0, mk_handle(m, H_FIELD, f)), "pos",
               mk_pos(m, f->pos), "doc", f->doc ? str_atom(m->vm, f->doc) : NULLV, "overloads",
               new_ref(m, H_OVER, f), (char *)NULL);
}

/* BaseType.exclude(): the type is left out of the program as if it were extern. */
static bool ref_exclude(VM *vm, Value *a, int n, Value *r) {
    (void)vm;
    (void)n;
    (void)r;
    Decl *d = AS(Handle, a[0])->p;
    d->flags |= DF_EXTERN;
    d->init = NULL;
    return true;
}

static Value split_pack(Mac *m, const char *s) {
    Value parts = arr(m);
    while (*s) {
        const char *end = strchr(s, '.');
        size_t n = end ? (size_t)(end - s) : strlen(s);
        push(m, parts, OBJV(str_new(m->vm, s, n)));
        s += n + (end != NULL);
    }
    return parts;
}

/* Sets a field of the structure in the local variable `o`; setting it again keeps its place. */
#define SET(k, v) anon_set(m->vm, o, ATOM(m->mc, k), (v))

/* haxe.macro.Type.BaseType, the fields that all declarations share. */
static void set_base_fields(Mac *m, AnonO *o, Decl *d) {
    VM *vm = m->vm;
    Pos pos = d->pos;
    if (d->flags & DF_MODULE_FIELDS)
        pos.hi = pos.lo;
    SET("pack", split_pack(m, d->k == D_PARAM || !d->pack ? "" : d->pack->s));
    SET("name", str_atom(vm, d->name));
    SET("module", d->mod ? str_atom(vm, d->mod->path) : NULLV);
    SET("pos", mk_pos(m, pos));
    SET("isPrivate", BOOLV(d->flags & DF_PRIVATE));
    SET("isExtern", d->k == D_ABSTRACT ? NULLV : BOOLV(d->flags & DF_EXTERN));
    SET("params", params_val(m, &d->params));
    SET("meta", meta_access(m, &d->meta));
    SET("doc", d->ast && d->ast->doc ? str_atom(vm, d->ast->doc) : NULLV);
    SET("exclude", closure(m, ref_exclude, "exclude", 0, mk_handle(m, H_CLASS, d)));
}

/* Build macros look at declarations whose members are not ready yet: a declaration that is being
 * prepared further out is shown as far as it is. */
static void ensure_if_idle(Mac *m, Decl *d, int phase) {
    if (!d->busy)
        ensure(C, d, phase);
}

static Value inst_ref(Mac *m, Type *t) {
    t = ty_follow(C, t);
    return obj(m, "t", decl_ref(m, t->i.d), "params", types_val(m, t->i.p, t->i.d->params.n),
               (char *)NULL);
}

static Value class_kind_val(Mac *m, Decl *d) {
    if (d->flags & DF_CONST_PARAM) {
        Cv x = values(m);
        Value constant = cv_expr(&x, (Expr *)d->scope).v;
        return mk_enum(m, "Type.ClassKind", "KExpr", &constant, 1);
    }
    if (d->k == D_PARAM) {
        Value bounds = types_val(m, d->cons.v, d->cons.n);
        return mk_enum(m, "Type.ClassKind", "KTypeParameter", &bounds, 1);
    }
    if (d->flags & DF_MODULE_FIELDS) {
        Value path = str_atom(m->vm, d->mod->path);
        return mk_enum(m, "Type.ClassKind", "KModuleFields", &path, 1);
    }
    if (d->k == D_ABSTRACT) {
        Value abstract = new_ref(m, H_ABSTRACT, d);
        return mk_enum(m, "Type.ClassKind", "KAbstractImpl", &abstract, 1);
    }
    const char *kind = "KNormal";
    if (d->generic_build)
        kind = "KGenericBuild";
    else if (d->flags & DF_GENERIC)
        kind = "KGeneric";
    return mk_enum(m, "Type.ClassKind", kind, NULL, 0);
}

/* A class without a constructor of its own has one all the same when it inherits one or has variables
 * to initialize. Its own build macros do not see it yet. */
static bool has_implied_ctor(Compiler *c, const Mac *m, Decl *d) {
    if (d->k != D_CLASS || d->flags & DF_EXTERN || d->phase < PH_FIELDS)
        return false;
    for (const MacCtx *x = m ? m->cur : NULL; x; x = x->up) {
        if (x->build == d)
            return false;
    }
    Type *owner;
    return (d->super && find_ctor(c, d->super, &owner)) || has_initializers(c, d);
}

/* Its function: all it does is to hand its arguments on to that of the parent. */
static TExpr *implied_ctor_body(Compiler *c, const Decl *d, const Field *f, bool parent_has_one) {
    const Pos p = d->pos;
    const Type *type = f->type;
    TFunc *fn = ANEW(CA(c), TFunc);
    fn->ret = c->t_void;
    fn->nargs = type->fn.n;
    fn->args = arena_alloc(CA(c), sizeof *fn->args * (size_t)(fn->nargs + 1));
    TExpr **handed_on = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)(fn->nargs + 1));
    for (int i = 0; i < fn->nargs; i++) {
        const TArg *arg = &type->fn.a[i];
        Var *v = new_var(c, arg->name, arg->t, p);
        v->is_arg = true;
        fn->args[i] = (TFunArg){.v = v, .def = arg->opt ? tx_null(c, p) : NULL, .opt = arg->opt};
        handed_on[i] = tx(c, X_LOCAL, v->type, p);
        handed_on[i]->v = v;
    }
    if (parent_has_one) {
        fn->body =
            tx_call(c, tx(c, X_SUPER, d->super, p), handed_on, fn->nargs, c->t_void, p);
        fn->body->flag2 = 1;
    } else {
        fn->body = tx(c, X_BLOCK, c->t_void, p);
    }
    TExpr *e = tx(c, X_FUNC, f->type, p);
    e->fn = fn;
    return e;
}

/* That constructor as macros see it. */
static Field *implied_ctor(Compiler *c, Decl *d) {
    Type *owner = NULL;
    Field *inherited = d->super ? find_ctor(c, d->super, &owner) : NULL;
    Field *f = ANEW(CA(c), Field);
    f->name = ATOM(c, "new");
    f->kind = F_METHOD;
    f->meth = inherited ? inherited->meth : M_NORMAL;
    f->write = ACC_NEVER;
    f->flags = FF_PUBLIC;
    f->pos = f->npos = d->pos;
    f->type = inherited ? field_type_in(c, inherited, owner) : ty_fun(c, NULL, 0, c->t_void);
    f->sig = SIG_READY;
    f->body = BODY_DONE;
    const bool parent_has_one = inherited || (d->super && has_initializers(c, d->super->i.d));
    f->expr = implied_ctor_body(c, d, f, parent_has_one);
    if (!inherited) {
        f->meta = ANEW(CA(c), Meta);
        f->meta->name = ATOM(c, ":compilerGenerated");
        f->meta->pos = d->pos;
    }
    return f;
}

void add_implied_ctor(Compiler *c, Decl *d) {
    if (!d->ctor && has_implied_ctor(c, NULL, d)) {
        d->ctor = implied_ctor(c, d);
        d->ctor->owner = d;
    }
}

/* haxe.macro.Type.ClassType; of an abstract, the class that holds its functions. */
static Value class_val(Mac *m, Decl *d) {
    ensure_if_idle(m, d, PH_FIELDS); /* its own build macros run before anything is told about it */
    AnonO *o = anon_new(m->vm, 24);
    set_base_fields(m, o, d);
    if (d->k == D_ABSTRACT) {
        char *path = hx_sprintf(C->k, "%s", impl_path(C, d)), *dot = strrchr(path, '.');
        if (dot)
            *dot = 0;
        SET("name", str(m, dot ? dot + 1 : path));
        SET("pack", dot ? split_pack(m, path) : arr(m));
        SET("isPrivate", BOOLV(true));
        SET("isExtern", BOOLV(d->flags & DF_EXTERN));
        SET("params", arr(m));
        SET("meta", meta_access(m, ensure_impl_meta(C, d)));
        SET("doc", NULLV);
    }
    if (d->flags & DF_CONST_PARAM) {
        SET("name", str(m, constant_param_name(m, d)));
        SET("module", str_atom(m->vm, C->sc && C->sc->mod ? C->sc->mod->path : d->name));
    }
    SET("kind", class_kind_val(m, d));
    SET("isInterface", BOOLV(d->k == D_INTERFACE));
    SET("isFinal", BOOLV(d->flags & (DF_FINAL | DF_MODULE_FIELDS) || d->k == D_ABSTRACT ||
                         meta_has(d->meta, ":final")));
    SET("isAbstract", BOOLV(d->flags & DF_ABSTRACT));
    SET("superClass", d->super && d->k == D_CLASS ? inst_ref(m, d->super) : NULLV);
    Value interfaces = arr(m);
    for (int i = d->impl.n - 1; i >= 0; i--) /* the last one named comes first */
        push(m, interfaces, inst_ref(m, d->impl.v[i]));
    SET("interfaces", interfaces);
    SET("fields", new_ref(m, H_FIELDS, d));
    SET("statics", new_ref(m, H_STATICS, d));
    if (d->ctor && d->k != D_ABSTRACT)
        SET("constructor", new_ref(m, H_FIELD, d->ctor));
    else
        SET("constructor", has_implied_ctor(C, m, d) ? new_ref(m, H_CTOR, d) : NULLV);
    SET("init", NULLV);
    Value overrides = arr(m);
    for (int i = 0; i < d->fields.n; i++) {
        if (d->fields.v[i]->flags & FF_OVERRIDE)
            push(m, overrides, new_ref(m, H_FIELD, d->fields.v[i]));
    }
    SET("overrides", overrides);
    return OBJV(o);
}

/* haxe.macro.Type.EnumType */
static Value enum_val(Mac *m, Decl *d) {
    VM *vm = m->vm;
    ensure_if_idle(m, d, PH_FIELDS);
    AnonO *o = anon_new(vm, 16);
    set_base_fields(m, o, d);
    Value names = arr(m), map = new_string_map(m), set = map_method(m, map, "set");
    for (int i = 0; i < d->statics.n; i++) {
        Field *f = d->statics.v[i];
        if (f->kind != F_CTOR)
            continue;
        Value entry[2] = {str_atom(vm, f->name), enum_field_val(m, f)};
        push(m, names, entry[0]);
        call_script(m, set, entry, 2);
    }
    SET("names", names);
    SET("constructs", map);
    return OBJV(o);
}

/* haxe.macro.Type.DefType */
static Value typedef_val(Mac *m, Decl *d) {
    ensure_if_idle(m, d, PH_HEADER);
    AnonO *o = anon_new(m->vm, 16);
    set_base_fields(m, o, d);
    SET("type", d->under ? followed_type_val(m, d->under) : NULLV);
    return OBJV(o);
}

/* What a conversion function takes (from), or what it gives (to). */
static Type *cast_side(Mac *m, Field *f, bool to) {
    Type *t = ty_follow(C, field_type(C, f));
    if (t->k != TY_FUN)
        return t;
    if (to)
        return t->fn.ret;
    return t->fn.n ? t->fn.a[0].t : t;
}

static Value casts_val(Mac *m, const AbsCast *casts, int n, bool to) {
    Value l = arr(m);
    for (int i = 0; i < n; i++) {
        const AbsCast *q = &casts[i];
        push(m, l, obj(m, "t", type_val(m, q->t ? q->t : cast_side(m, q->f, to)),
                       "field", q->f ? field_val(m, q->f) : NULLV, (char *)NULL));
    }
    return l;
}

/* haxe.macro.Type.AbstractType */
static Value abstract_val(Mac *m, Decl *d) {
    ensure_if_idle(m, d, PH_HEADER);
    AnonO *o = anon_new(m->vm, 24);
    set_base_fields(m, o, d);
    Value from = casts_val(m, d->from.v, d->from.n, false);
    Value to = casts_val(m, d->to.v, d->to.n, true);
    Value binops = arr(m), unops = arr(m), array = arr(m);
    for (int i = 0; i < d->ops.n; i++) {
        AbsOp *q = &d->ops.v[i];
        Value op = op_val(m, q->op, q->unary), field = field_val(m, q->f);
        if (q->unary)
            push(m, unops, obj(m, "op", op, "postFix", BOOLV(q->postfix), "field", field,
                               (char *)NULL));
        else
            push(m, binops, obj(m, "op", op, "field", field, (char *)NULL));
    }
    for (int i = 0; i < d->arr.n; i++)
        push(m, array, field_val(m, d->arr.v[i]));
    SET("type", d->under ? type_val(m, d->under) : type_val(m, d->self));
    SET("impl", has_impl(d) ? new_ref(m, H_CLASS, d) : NULLV);
    SET("binops", binops);
    SET("unops", unops);
    SET("from", from);
    SET("to", to);
    SET("array", array);
    SET("resolve", d->res_read ? field_val(m, d->res_read) : NULLV);
    SET("resolveWrite", d->res_write ? field_val(m, d->res_write) : NULLV);
    return OBJV(o);
}
#undef SET

static int compare_places(const void *a, const void *b) {
    const Field *x = *(Field *const *)a, *y = *(Field *const *)b;
    if (x->pos.lo == y->pos.lo)
        return 0;
    return x->pos.lo < y->pos.lo ? -1 : 1;
}

/* In the class behind an abstract all functions are static, in the order they are written. */
static Value impl_statics_val(Mac *m, Decl *d) {
    Value l = arr(m);
    Field **v = arena_alloc(CA(C), sizeof *v * (size_t)(d->statics.n + d->fields.n + 1));
    int n = 0;
    for (int i = 0; i < d->statics.n; i++) {
        if (!(d->statics.v[i]->flags & FF_LOCAL_STATIC))
            v[n++] = d->statics.v[i];
    }
    for (int i = 0; i < d->fields.n; i++)
        v[n++] = d->fields.v[i];
    if (d->ctor)
        v[n++] = d->ctor;
    qsort(v, (size_t)n, sizeof *v, compare_places);
    for (int i = 0; i < n; i++) {
        const FieldDecl *q = v[i]->ast;
        if (q && q->kind == FD_FUN && !q->fn->body && meta_has(q->meta, ":op"))
            continue; /* an operator without a body is no function */
        push(m, l, field_val(m, v[i]));
    }
    return l;
}

/* The lists behind ClassType.fields (H_FIELDS) and ClassType.statics (H_STATICS). */
static Value members_val(Mac *m, Decl *d, HandleTag tag) {
    ensure_if_idle(m, d, PH_FIELDS);
    if (d->k == D_ABSTRACT)
        return tag == H_FIELDS ? arr(m) : impl_statics_val(m, d);
    Value l = arr(m);
    if (tag == H_FIELDS) {
        for (int i = 0; i < d->fields.n; i++)
            push(m, l, field_val(m, d->fields.v[i]));
        return l;
    }
    for (int i = 0; i < d->statics.n; i++) {
        if (!(d->statics.v[i]->flags & FF_LOCAL_STATIC))
            push(m, l, field_val(m, d->statics.v[i]));
    }
    return l;
}

static Value anon_status_val(Mac *m, Type *t) {
    const Anon *an = t->an;
    if (an->status >= AS_CLASS) { /* the static side of a declaration */
        const char *kind = "AAbstractStatics";
        Value of = decl_ref(m, an->of);
        if (an->status == AS_CLASS)
            kind = "AClassStatics";
        else if (an->status == AS_ENUM)
            kind = "AEnumStatics";
        else if (has_impl(an->of)) {
            kind = "AClassStatics";
            of = new_ref(m, H_CLASS, an->of);
        }
        return mk_enum(m, "Type.AnonStatus", kind, &of, 1);
    }
    if (an->ext.n) {
        Value extended = new_ref(m, H_EXT, t);
        return mk_enum(m, "Type.AnonStatus", "AExtend", &extended, 1);
    }
    return mk_enum(m, "Type.AnonStatus", an->status == AS_CONST ? "AConst" : "AClosed", NULL, 0);
}

/* haxe.macro.Type.AnonType */
static Value anon_val(Mac *m, Type *t) {
    Value fields = arr(m);
    const Anon *an = t->an;
    Anon statics = {0};
    if (an->status >= AS_CLASS && an->of) { /* its fields stay with the declaration */
        for (int i = 0; i < an->of->statics.n; i++)
            VPUSH(CA(C), &statics.f, an->of->statics.v[i]);
        an = &statics;
    }
    Field **by_name = named_fields(C, an);
    for (int i = 0; i < an->f.n; i++)
        push(m, fields, field_val(m, by_name[i]));
    return obj(m, "fields", fields, "status", anon_status_val(m, t), (char *)NULL);
}

/* What Ref.get() answers. */
static Value ref_value(Mac *m, Handle *h) {
    switch (h->tag) {
    case H_CLASS:
        return class_val(m, h->p);
    case H_ENUM:
        return enum_val(m, h->p);
    case H_DEF:
        return typedef_val(m, h->p);
    case H_ABSTRACT:
        return abstract_val(m, h->p);
    case H_FIELD:
        return field_val(m, h->p);
    case H_CTOR:
        return field_val(m, implied_ctor(C, h->p));
    case H_FIELDS:
    case H_STATICS:
        return members_val(m, h->p, h->tag);
    case H_OVER: {
        Value l = arr(m);
        Field *f = h->p;
        for (int i = 0; i < f->overloads.n; i++)
            push(m, l, field_val(m, f->overloads.v[i]));
        return l;
    }
    case H_ANON:
        return anon_val(m, h->p);
    case H_EXT: {
        Type *t = h->p;
        return types_val(m, t->an->ext.v, t->an->ext.n);
    }
    case H_MONO: {
        Type *t = ty_resolve(h->p);
        return t->k == TY_MONO ? NULLV : type_val(m, t); /* null while it is still unknown */
    }
    default:
        return NULLV;
    }
}

/* Macros know the static side of a declaration as a typedef named Class<X>. */
Decl *statics_typedef(Compiler *c, Type *t) {
    if (t->k != TY_ANON || t->an->status < AS_CLASS || !t->an->of || t->an->of->k == D_PARAM)
        return NULL;
    Decl *of = t->an->of;
    if (of->statics_type)
        return of->statics_type;
    Decl *d = ANEW(CA(c), Decl);
    d->k = D_TYPEDEF;
    d->flags = DF_PRIVATE;
    d->name =
        ATOM(c, has_impl(of) ? hx_sprintf(c->k, "Class<%s>", impl_path(c, of)) : ty_str(c, t));
    d->path = d->name;
    d->pack = ATOM(c, "");
    d->mod = of->mod;
    d->pos = d->npos = of->pos;
    d->phase = PH_TYPED;
    d->id = -1;
    d->under = t;
    d->self = ty_inst(c, d, NULL);
    of->statics_type = d;
    return d;
}

/* The type itself where type_val() would name that typedef. */
static Value followed_type_val(Mac *m, Type *t) {
    t = ty_resolve(t);
    if (t->k != TY_ANON)
        return type_val(m, t);
    Value anon = new_ref(m, H_ANON, t);
    return mk_enum(m, "Type.Type", "TAnonymous", &anon, 1);
}

/* haxe.macro.Type. un_type() is the way back. */
static Value type_val(Mac *m, Type *t) {
    t = ty_resolve(t);
    Decl *named = statics_typedef(C, t);
    if (named)
        t = named->self;
    Value a[2];
    switch (t->k) {
    case TY_MONO:
        a[0] = new_ref(m, H_MONO, t);
        return mk_enum(m, "Type.Type", "TMono", a, 1);
    case TY_DYN:
        a[0] = t->dyn ? type_val(m, t->dyn) : NULLV;
        return mk_enum(m, "Type.Type", "TDynamic", a, 1);
    case TY_ANON:
        return followed_type_val(m, t);
    case TY_FUN:
        a[0] = arr(m);
        for (int i = 0; i < t->fn.n; i++) {
            const TArg *arg = &t->fn.a[i];
            push(m, a[0], obj(m, "name", arg->name ? str_atom(m->vm, arg->name) : str(m, ""),
                              "opt", BOOLV(arg->opt), "t", type_val(m, arg->t), (char *)NULL));
        }
        a[1] = type_val(m, t->fn.ret);
        return mk_enum(m, "Type.Type", "TFun", a, 2);
    case TY_INST: {
        Decl *d = t->i.d;
        const char *kind = "TInst";
        if (d->k == D_ENUM)
            kind = "TEnum";
        else if (d->k == D_TYPEDEF)
            kind = "TType";
        else if (d->k == D_ABSTRACT)
            kind = "TAbstract";
        a[0] = decl_ref(m, d);
        a[1] = types_val(m, t->i.p, d->params.n);
        return mk_enum(m, "Type.Type", kind, a, 2);
    }
    }
    return NULLV;
}

/* haxe.macro.Type.EnumField */
static Value enum_field_val(Mac *m, Field *f) {
    VM *vm = m->vm;
    return obj(m, "name", str_atom(vm, f->name),
               "type", type_val(m, field_type(C, f)),
               "pos", mk_pos(m, f->pos),
               "meta", meta_access(m, &f->meta),
               "index", INTV(f->index),
               "doc", f->doc ? str_atom(vm, f->doc) : NULLV,
               "params", params_val(m, &f->params), (char *)NULL);
}

/* ---- typed trees as values ---- */

/* haxe.macro.Type.TypedExpr. `called`: the expression is the function of a call, so a method is not
 * a closure. The tree is converted back into the shape Haxe has at this point: what this compiler
 * simplified early (tests, switches, type checks) is spelled out again. */
static Value tx_val(Mac *m, TExpr *e, bool called);

static Value tx_opt(Mac *m, TExpr *e) {
    return e ? tx_val(m, e, false) : NULLV;
}

static Value tx_list(Mac *m, TExpr **v, int n) {
    Value l = arr(m);
    for (int i = 0; i < n; i++)
        push(m, l, tx_val(m, v[i], false));
    return l;
}

/* haxe.macro.Type.TVar. type_var_name() finds the Var again through the place of its metadata. */
static Value var_val(Mac *m, Var *v) {
    return obj(m, "id", INTV(v->id),
               "name", str_atom(m->vm, v->name),
               "t", type_val(m, v->type),
               "capture", BOOLV(v->name->s[0] == '`'),
               "extra", NULLV,
               "meta", meta_access(m, &v->meta),
               "isStatic", BOOLV(v->stat != NULL), (char *)NULL);
}

static TExpr *tx_origin(Mac *m, Value v);

/* The handle in the position of a typed expression, NULL for any other value. */
static Handle *typed_handle(Mac *m, Value v) {
    Value pos = is_obj(v, O_ANON) ? fget(m, v, "pos") : NULLV;
    return is_obj(pos, O_HANDLE) && AS(Handle, pos)->typed ? AS(Handle, pos) : NULL;
}

static uint64_t add_bits(uint64_t sum, uint64_t bits) {
    return (sum ^ bits) * 0x100000001b3u + (sum >> 29);
}

/* Adds what a definition consists of to a checksum: numbers and objects by identity, lists and
 * structures with all they hold, down to the typed expressions below. With origins given, those are
 * looked at as well, and *origins becomes false when one of them is no longer what it was. */
static uint64_t add_parts(Mac *m, uint64_t sum, Value v, bool *origins) {
    if (v.t != V_OBJ)
        return add_bits(add_bits(sum, v.t), v.t == V_NULL ? 0 : v.t == V_FLOAT ? (uint64_t)v.u.f
                                                                                 : (uint64_t)v.u.i);
    if (is_obj(v, O_ARR)) {
        const Arr *l = AS(Arr, v);
        sum = add_bits(sum, (uint64_t)l->n);
        for (int i = 0; i < l->n; i++)
            sum = add_parts(m, sum, l->v[i], origins);
        return sum;
    }
    if (is_obj(v, O_ANON) && !typed_handle(m, v)) {
        const AnonO *o = AS(AnonO, v);
        for (int i = 0; i < o->n; i++)
            sum = add_parts(m, sum, o->v[i], origins);
        return sum;
    }
    if (origins && *origins && is_obj(v, O_ANON))
        *origins = tx_origin(m, v) != NULL;
    return add_bits(sum, (uint64_t)(uintptr_t)v.u.o);
}

static uint64_t definition_parts(Mac *m, const EnumV *def, bool *origins) {
    uint64_t sum = 0;
    for (int i = 0; i < def->n; i++)
        sum = add_parts(m, sum, def->a[i], origins);
    return sum;
}

/* {expr: def, pos, t}. The handle of the position remembers the tree together with the definition,
 * so that tx_origin() can take the tree back unchanged. */
static Value tx_wrap(Mac *m, TExpr *e, Value def) {
    Value pos = mk_pos(m, e->pos);
    AS(Handle, pos)->typed = e;
    AS(Handle, pos)->def = def.u.o;
    AS(Handle, pos)->parts = definition_parts(m, AS(EnumV, def), NULL);
    return obj(m, "expr", def, "pos", pos, "t", type_val(m, e->t ? e->t : C->t_void), (char *)NULL);
}

static Value tx_node(Mac *m, TExpr *e, const char *name, Value *a, int n) {
    return tx_wrap(m, e, mk_enum(m, "Type.TypedExprDef", name, a, n));
}
/* TX("TName", argument, ...): the TypedExpr of the local `e`; the arguments are evaluated once, the
 * second copy only stands inside sizeof. */
#define TX(name, ...)                                                                              \
    tx_node(m, e, name, (Value[]){__VA_ARGS__},                                                    \
            (int)(sizeof (Value[]){__VA_ARGS__} / sizeof(Value)))

/* a: the argument of the constant, NULL for those without. */
static Value tx_const(Mac *m, TExpr *e, const char *name, Value *a) {
    Value constant = mk_enum(m, "Type.TConstant", name, a, a ? 1 : 0);
    return TX("TConst", constant);
}

static Value module_type(Mac *m, Decl *d) {
    const char *kind = "TClassDecl";
    if (d->k == D_ENUM)
        kind = "TEnumDecl";
    else if (d->k == D_TYPEDEF)
        kind = "TTypeDecl";
    else if (d->k == D_ABSTRACT)
        kind = "TAbstract";
    Value r = decl_ref(m, d);
    return mk_enum(m, "Type.ModuleType", kind, &r, 1);
}

/* The same for a type in an expression: an abstract is there as the class with its functions. */
static Value type_value_val(Mac *m, Decl *d) {
    if (!has_impl(d))
        return module_type(m, d);
    Value impl = new_ref(m, H_CLASS, d);
    return mk_enum(m, "Type.ModuleType", "TClassDecl", &impl, 1);
}

/* The name of a type in front of a static field, which the typed tree leaves out. */
static Value type_expr_val(Mac *m, TExpr *at, Decl *d) {
    TExpr *e = ANEW(CA(C), TExpr);
    e->k = X_TYPE;
    e->d = d;
    e->pos = at->pos;
    AnonStatus status = AS_CLASS;
    if (d->k == D_ENUM)
        status = AS_ENUM;
    else if (d->k == D_ABSTRACT)
        status = AS_ABSTRACT;
    e->t = ty_anon(C, status);
    e->t->an->of = d;
    return TX("TTypeExpr", type_value_val(m, d));
}

static Value default_val(Mac *m, const TFunArg *arg) {
    if (!arg->def || arg->def->k != X_NULL)
        return tx_opt(m, arg->def);
    TExpr *null = ANEW(CA(C), TExpr); /* the value may come back later */
    *null = *arg->def;
    null->t = arg->v->type;
    return tx_val(m, null, false);
}

static Value func_val(Mac *m, TFunc *f) {
    Value args = arr(m);
    for (int i = 0; i < f->nargs; i++)
        push(m, args,
             obj(m, "v", var_val(m, f->args[i].v), "value", default_val(m, &f->args[i]),
                 (char *)NULL));
    return obj(m, "args", args, "t", type_val(m, f->ret), "expr", tx_val(m, f->body, false),
               (char *)NULL);
}

/* haxe.macro.Type.FieldAccess */
static Value access_val(Mac *m, TExpr *e, bool called) {
    Field *f = e->fld;
    if (!f) {
        Value name = str_atom(m->vm, e->s);
        return mk_enum(m, "Type.FieldAccess", "FDynamic", &name, 1);
    }
    if (f->kind == F_CTOR) {
        Value v[2] = {decl_ref(m, f->owner), enum_field_val(m, f)};
        return mk_enum(m, "Type.FieldAccess", "FEnum", v, 2);
    }
    Value field = new_ref(m, H_FIELD, f);
    if (e->flag == FA_STATIC || f->flags & FF_STATIC) {
        Value v[2] = {new_ref(m, H_CLASS, f->owner), field};
        return mk_enum(m, "Type.FieldAccess", "FStatic", v, 2);
    }

    const bool is_closure = f->kind == F_METHOD && f->meth != M_DYNAMIC && !called;
    Type *host = e->a ? ty_follow(C, e->a->t) : NULL;
    if (!f->owner || !host || host->k != TY_INST) {
        Value v[2] = {NULLV, field};
        if (is_closure)
            return mk_enum(m, "Type.FieldAccess", "FClosure", v, 2);
        return mk_enum(m, "Type.FieldAccess", "FAnon", &field, 1);
    }
    Type *owner = ty_super(C, host, f->owner);
    if (!owner)
        owner = f->owner->self;
    Value c = decl_ref(m, owner->i.d);
    Value params = types_val(m, owner->i.p, owner->i.d->params.n);
    if (is_closure) {
        Value v[2] = {obj(m, "c", c, "params", params, (char *)NULL), field};
        return mk_enum(m, "Type.FieldAccess", "FClosure", v, 2);
    }
    Value v[3] = {c, params, field};
    return mk_enum(m, "Type.FieldAccess", "FInstance", v, 3);
}

static Value binop_val(Mac *m, int op) {
    Cv x = values(m);
    return cv_binop(&x, op, m->cur->pos).v;
}

/* A condition, which stands in parentheses in what generators get. */
static Value condition_val(Mac *m, TExpr *e) {
    Value v = tx_val(m, e, false);
    return m->main->output && e->k != X_PAREN ? TX("TParenthesis", v) : v;
}

/* Branches and loop bodies are blocks in the macro view. */
static Value block_val(Mac *m, TExpr *e);

static Value branch_val(Mac *m, TExpr *e) {
    return e && m->main->output ? tx_val(m, e, false) : block_val(m, e);
}

static Value block_val(Mac *m, TExpr *e) {
    if (!e)
        return NULLV;
    if (e->k == X_BLOCK || e->k == X_NOP || (e->k == X_OBJECT && !e->nargs))
        return tx_val(m, e, false);
    Value l = arr(m);
    push(m, l, tx_val(m, e, false));
    return TX("TBlock", l);
}

/* The constant a plain test compares with; NULL when the test does more. All tests of a switch have
 * to look at the same variable in the same way: the first one sets *subject to a node of its kind
 * with the variable in it. */
static TExpr *plain_test(Compiler *c, TExpr *e, TExpr **subject) {
    while (e->k == X_PAREN)
        e = e->a;
    TExpr *constant, *tested;
    if (e->k == X_ENUM_IS) {
        tested = e->a;
        constant = tx(c, X_INT, c->t_int, e->pos);
        constant->i = e->fld->index;
    } else if (e->k == X_BINOP && e->op == OP_EQ &&
               (e->b->k == X_INT || e->b->k == X_STRING || e->b->k == X_FLOAT)) {
        tested = e->a;
        constant = e->b;
    } else {
        return NULL;
    }
    if (tested->k != X_LOCAL)
        return NULL;
    if (*subject && ((*subject)->a->v != tested->v || (*subject)->k != e->k))
        return NULL;
    if (!*subject) {
        *subject = tx(c, e->k, tested->t, e->pos);
        (*subject)->a = tested;
    }
    return constant;
}

/* Adds the constants of tests joined by || to the list; false when one of them is not plain. */
static bool push_plain_tests(Mac *m, TExpr *e, TExpr **subject, Value out) {
    if (e->k == X_BINOP && e->op == OP_BOOL_OR)
        return push_plain_tests(m, e->a, subject, out) && push_plain_tests(m, e->b, subject, out);
    TExpr *constant = plain_test(C, e, subject);
    if (constant)
        push(m, out, tx_val(m, constant, false));
    return constant != NULL;
}

/* A switch whose cases do more than compare: if (test) body else ..., built from the last case on.
 * vals[0] of a case is its test, vals[1..] declare the variables that its patterns give a value:
 * these go into a block in front of the condition. */
static Value condition_chain_val(Mac *m, TExpr *e) {
    Value r = tx_opt(m, e->c);
    for (int i = e->ncases - 1; i >= 0; i--) {
        TCase *k = &e->cases[i];
        Value body = tx_val(m, k->body, false);
        bool last = i == e->ncases - 1 && !e->c && e->flag && k->n == 1; /* nothing else is left */
        if (last && i)
            r = body;
        else
            r = TX("TIf", condition_val(m, k->vals[0]), body, r);
        if (k->n == 1)
            continue;
        Value block = arr(m);
        for (int j = 1; j < k->n; j++)
            push(m, block, tx_val(m, k->vals[j], false));
        push(m, block, r);
        r = TX("TBlock", block);
    }
    return r.t == V_NULL ? TX("TBlock", arr(m)) : r;
}

/* v, the value of e, below the metadata @name or @name(n). */
static Value noted_val(Mac *m, TExpr *e, const char *name, int n, Value v) {
    Compiler *c = C;
    Meta *note = ANEW(CA(c), Meta);
    note->name = ATOM(c, name);
    note->pos = e->pos;
    if (n) {
        Expr *number = ANEW(CA(c), Expr);
        number->k = E_INT;
        number->pos = e->pos;
        number->name = ATOM(c, hx_sprintf(c->k, "%d", n));
        VPUSH(CA(c), &note->params, number);
    }
    Cv x = values(m);
    return TX("TMeta", AS(Arr, cv_metas(&x, note).v)->v[0], v);
}

/* A decision of shape_switch(). */
static Value shaped_switch_val(Mac *m, TExpr *e) {
    Value cases = arr(m);
    for (int i = 0; i < e->ncases; i++) {
        const TCase *k = &e->cases[i];
        push(m, cases,
             obj(m, "values", tx_list(m, k->vals, k->n), "expr", tx_val(m, k->body, false),
                 (char *)NULL));
    }
    Value tested = tx_val(m, e->a, false);
    if (e->flag)
        tested = noted_val(m, e->a, ":exhaustive", 0, tested);
    if (m->main->output)
        tested = tx_node(m, e->a, "TParenthesis", &tested, 1);
    return TX("TSwitch", tested, cases, tx_opt(m, e->c));
}

/* Several constant cases stay a switch, anything else becomes a chain of conditions. */
static Value switch_val(Mac *m, TExpr *e) {
    Compiler *c = C;
    if (e->flag2)
        return shaped_switch_val(m, e);
    TExpr *subject = NULL;
    Value cases = arr(m);
    bool plain = e->ncases > 1;
    for (int i = 0; i < e->ncases && plain; i++) {
        Value constants = arr(m);
        plain = e->cases[i].n == 1 &&
                push_plain_tests(m, e->cases[i].vals[0], &subject, constants);
        if (plain)
            push(m, cases, obj(m, "values", constants,
                               "expr", tx_val(m, e->cases[i].body, false), (char *)NULL));
    }
    if (!plain)
        return condition_chain_val(m, e);

    TExpr *tested = subject->a;
    if (subject->k == X_ENUM_IS) {
        tested = tx(c, X_ENUM_INDEX, c->t_int, e->pos);
        tested->a = subject->a;
    }
    return TX("TSwitch", condition_val(m, tested), cases, tx_opt(m, e->c));
}

/* A number as it was written; one the compiler worked out always looks like a Float. */
static Value float_text(Mac *m, const TExpr *e) {
    char num[56];
    /* an inline variable has left its name here, the text is with its value */
    Atom *text = e->fld && e->fld->constant ? e->fld->constant->s2 : e->s2;
    if (text)
        return str_atom(m->vm, text);
    hx_fmt_float(e->f, num);
    if (!num[strspn(num, "0123456789-")])
        memcpy(num + strlen(num), ".", 2);
    return str(m, num);
}

static Type *constructor_type(Compiler *c, Type *t) {
    Type *owner;
    t = ty_follow(c, t);
    Field *f = t->k == TY_INST ? find_ctor(c, t, &owner) : NULL;
    return f ? ty_follow(c, field_type_in(c, f, owner)) : NULL;
}

/* The type of the function that is called by e. */
static Type *called_type(Compiler *c, TExpr *e) {
    return e->a->k == X_SUPER ? constructor_type(c, e->a->t) : ty_follow(c, e->a->t);
}

/* What the call e calls. A method of an abstract takes the value it works on as its first argument,
 * `this`, which its type here does not tell. */
static TExpr *with_self(Compiler *c, TExpr *e) {
    const Field *f = e->a->k == X_FIELD ? e->a->fld : NULL;
    Type *t = ty_follow(c, e->a->t);
    if (!f || !(f->flags & FF_IMPL) || f->flags & FF_STATIC || !e->nargs || t->k != TY_FUN)
        return e->a;
    const Type *host = ty_follow(c, e->args[0]->t);
    TArg *args = arena_alloc(CA(c), sizeof *args * (size_t)(t->fn.n + 1));
    memcpy(args + 1, t->fn.a, sizeof *args * (size_t)t->fn.n);
    args[0] = (TArg){.name = ATOM(c, "this"), .t = f->owner->under};
    if (host->k == TY_INST && host->i.d == f->owner)
        args[0].t = ty_apply(c, &f->owner->params, host->i.p, f->owner->under);
    TExpr *callee = ANEW(CA(c), TExpr);
    *callee = *e->a;
    callee->t = ty_fun(c, args, t->fn.n + 1, t->fn.ret);
    return callee;
}

/* The arguments of a call. With a target there is null for every one at the end that was left out.
 */
static Value call_args_val(Mac *m, TExpr *e, Type *f) {
    Compiler *c = C;
    Value args = tx_list(m, e->args, e->nargs);
    if (!f || f->k != TY_FUN || c->cross)
        return args;
    const Field *callee = e->k == X_CALL && e->a->k == X_FIELD ? e->a->fld : NULL;
    /* the value a method of an abstract works on is no part of its type */
    const int self = callee && callee->flags & FF_IMPL && !(callee->flags & FF_STATIC);
    for (int i = e->nargs - self; i < f->fn.n && f->fn.a[i].opt; i++) {
        TExpr *null = tx_null(c, e->pos);
        null->t = ty_null(c, f->fn.a[i].t);
        push(m, args, tx_val(m, null, false));
    }
    return args;
}

/* In a sum that makes a String, and in what is appended to one, an operand that is neither text nor
 * a number is seen as a call of Std.string. */
bool is_made_string(Compiler *c, const TExpr *e, const TExpr *operand) {
    const bool appends = e->op == (OP_ASSIGN_OP | OP_ADD) && operand == e->b;
    if (e->k != X_BINOP || (e->op != OP_ADD && !appends) || operand->k == X_NULL ||
        !ty_is(c, ty_strip_null(c, ty_follow(c, e->t)), c->d_string))
        return false;
    Type *t = ty_under(c, ty_strip_null(c, ty_follow(c, operand->t)));
    return t->k != TY_MONO && !ty_is(c, t, c->d_string) && !ty_is(c, t, c->d_int) &&
           !ty_is(c, t, c->d_float);
}

/* Std.string(operand) */
static TExpr *string_call(Compiler *c, TExpr *operand) {
    Field *f = decl_static(c, std_type(c, "Std"), ATOM(c, "string"));
    TExpr *callee = tx(c, X_FIELD, field_type(c, f), operand->pos);
    callee->fld = f;
    callee->flag = FA_STATIC;
    TExpr *call = tx(c, X_CALL, std_type(c, "String")->self, operand->pos);
    call->a = callee;
    call->args = arena_alloc(CA(c), sizeof(TExpr *));
    call->args[0] = operand;
    call->nargs = 1;
    return call;
}

static Value operand_val(Mac *m, TExpr *e, TExpr *operand) {
    return tx_val(m, is_made_string(C, e, operand) ? string_call(C, operand) : operand, false);
}

/* "value is Type" as the call it stands for: Std.isOfType(value, Type). */
static Value type_check_val(Mac *m, TExpr *e) {
    Compiler *c = C;
    Field *f = decl_static(c, std_type(c, "Std"), ATOM(c, "isOfType"));
    TExpr *args[2] = {e->a, type_type(c, e->d, e->pos)};
    TExpr *call = tx_call(c, tx_static(c, f, e->pos), args, 2, c->t_bool, e->pos);
    return tx_val(m, call, false);
}

/* The test for one constructor, as a comparison of its index. */
static Value ctor_test_val(Mac *m, TExpr *e) {
    Compiler *c = C;
    TExpr *index = tx(c, X_ENUM_INDEX, c->t_int, e->pos);
    TExpr *wanted = tx(c, X_INT, c->t_int, e->pos);
    index->a = e->a;
    wanted->i = e->fld->index;
    return TX("TBinop", binop_val(m, OP_EQ), tx_val(m, index, false), tx_val(m, wanted, false));
}

static Type *literal_type(Compiler *c, const TExpr *e) {
    switch (e->k) {
    case X_INT: return c->t_int;
    case X_FLOAT: return c->t_float;
    case X_BOOL: return c->t_bool;
    default: return c->t_string;
    }
}

/* The value of the inline variable f. When the type of f is Dynamic or an abstract of the program or
 * library, macros see it as a cast from the type of the literal; UInt and null are as they are, but
 * not the null of an enum abstract. */
static TExpr *cast_literal(Compiler *c, TExpr *e, const Field *f) {
    Type *t = ty_follow(c, f->type);
    if (!is_literal(e) || (e->k == X_NULL && !(f->flags & FF_ENUM_VALUE)) ||
        (t->k != TY_DYN && !user_abstract(c, t)) || ty_is(c, t, std_type(c, "UInt")))
        return e;
    TExpr *literal = ANEW(CA(c), TExpr), *cast = ANEW(CA(c), TExpr);
    *literal = *e;
    if (e->k != X_NULL)
        literal->t = literal_type(c, e);
    if (e->k == X_FLOAT && e->fld && e->fld->constant)
        literal->s2 = e->fld->constant->s2; /* an inline variable has left its name here */
    literal->fld = NULL;
    cast->k = X_CAST;
    cast->pos = e->pos;
    cast->a = literal;
    /* An enum abstract read can have fresh type arguments. ClassField.expr() still
     * describes the declaration, while a use carries its own instantiated type. */
    cast->t = e->fld == f && (f->flags & FF_ENUM_VALUE) ? e->t : f->type;
    return cast;
}

/* ---- inline calls as macros see them ---- */

/* The compiler of Haxe has replaced the calls of inline functions by the time macros look at a
 * typed tree. Here they stay calls until code is generated, so the replacement is made for the
 * macro. The call of a function that returns in the middle of something is shown as it is. */
typedef struct Inlining {
    Compiler *c;
    TFunc *fn;
    TExpr *self;   /* what `this` stands for, NULL in a static function */
    TExpr **given; /* what the parameters stand for */
    int *reads;    /* of each parameter, those of `this` are behind them */
    Decl *owner;
    Type **owner_args;
    TParams *params; /* of the function itself */
    Type **param_args;
    Pos pos;
    bool keep_pos;
    bool again;           /* within a loop or function: read there means read many times */
    bool in_function;     /* where a return belongs to that function */
    VEC(Var *) old, made; /* the variables of the body and those of the copy */
    bool places;          /* for copy_for_place() */
    bool ctor, failed;    /* for inlined_ctor() */
} Inlining;

enum { MAX_INLINE_DEPTH = 30 };

static int inlined_param(const Inlining *in, const Var *v) {
    for (int i = 0; i < in->fn->nargs; i++) {
        if (in->fn->args[i].v == v)
            return i;
    }
    return -1;
}

/* Counts the reads of the parameters. False when there is something in e that is not replaced. */
static bool can_inline(Inlining *in, TExpr *e) {
    if (!e)
        return true;
    switch (e->k) {
    case X_THIS:
        in->reads[in->fn->nargs] += in->again ? 2 : 1;
        return in->self != NULL;
    case X_LOCAL: {
        const int param = inlined_param(in, e->v);
        if (param >= 0)
            in->reads[param] += in->again ? 2 : 1;
        return true;
    }
    case X_SUPER:
    case X_RETURN: /* as_inlined_value() has taken away those at the end */
        return in->in_function && e->k == X_RETURN && can_inline(in, e->a);
    case X_CALL:
        if (!in->ctor || in->in_function || e->a->k != X_SUPER)
            break;
        in->reads[in->fn->nargs]++;
        for (int i = 0; i < e->nargs; i++) {
            if (!can_inline(in, e->args[i]))
                return false;
        }
        return true;
    case X_VAR:
        if (e->v->stat || e->v->is_inline || e->v->is_fun)
            return false;
        break;
    case X_FUNC: {
        const bool again = in->again, in_function = in->in_function;
        in->again = in->in_function = true;
        const bool ok = can_inline(in, e->fn->body);
        in->again = again;
        in->in_function = in_function;
        return ok;
    }
    case X_WHILE: {
        const bool again = in->again;
        in->again = true;
        const bool ok = can_inline(in, e->a) && can_inline(in, e->b);
        in->again = again;
        return ok;
    }
    default:
        break;
    }
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (!can_inline(in, iter_children(e, i)))
            return false;
    }
    return true;
}

static bool has_return(TExpr *e) {
    if (!e || e->k == X_FUNC)
        return false;
    if (e->k == X_RETURN)
        return true;
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (has_return(iter_children(e, i)))
            return true;
    }
    return false;
}

/* The body of a function as the value it returns: without the return at its end, and with what
 * follows "if (x) return y;" as the other branch. A return anywhere else is left where it is. */
static TExpr *as_inlined_value(Compiler *c, TExpr *e, Type *t) {
    if (!e)
        return e;
    if (e->k == X_RETURN && e->a)
        return as_inlined_value(c, e->a, t);
    if (!has_return(e))
        return e;
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    copy->t = t;
    if (e->k == X_IF && e->c) {
        copy->b = as_inlined_value(c, e->b, t);
        copy->c = as_inlined_value(c, e->c, t);
    } else if (e->k == X_PAREN) {
        copy->a = as_inlined_value(c, e->a, t);
    } else if (e->k == X_SWITCH) {
        copy->cases = arena_alloc(CA(c), sizeof *copy->cases * (size_t)(e->ncases + 1));
        for (int i = 0; i < e->ncases; i++) {
            copy->cases[i] = e->cases[i];
            copy->cases[i].body = as_inlined_value(c, e->cases[i].body, t);
        }
        copy->c = as_inlined_value(c, e->c, t);
    } else if (e->k == X_BLOCK) {
        copy->args = arena_alloc(CA(c), sizeof *copy->args * (size_t)(e->nargs + 1));
        for (int i = 0; i < e->nargs; i++) {
            TExpr *part = e->args[i];
            copy->args[i] = part;
            if (i == e->nargs - 1) {
                copy->args[i] = as_inlined_value(c, part, t);
            } else if (part->k == X_IF && !part->c && has_return(part->b)) {
                TExpr *choice = ANEW(CA(c), TExpr);
                *choice = *part;
                choice->t = t;
                choice->b = as_inlined_value(c, part->b, t);
                choice->c = as_inlined_value(
                    c, tx_block(c, e->args + i + 1, e->nargs - i - 1, t, part->pos), t);
                copy->args[i] = choice;
                copy->nargs = i + 1;
                break;
            }
        }
        if (copy->nargs == 1 && copy->args[0]->k != X_VAR)
            return copy->args[0];
    }
    return copy;
}

static Type *inlined_type(const Inlining *in, Type *t) {
    if (t && in->owner_args)
        t = ty_apply(in->c, &in->owner->params, in->owner_args, t);
    if (t && in->param_args)
        t = ty_apply(in->c, in->params, in->param_args, t);
    return t;
}

/* A new variable for v and what is copied from now on. */
static Var *copied_var(Inlining *in, Var *v) {
    Var *copy = ANEW(CA(in->c), Var);
    *copy = *v;
    copy->id = new_var(in->c, v->name, v->type, v->pos)->id;
    copy->type = inlined_type(in, v->type);
    VPUSH(CA(in->c), &in->old, v);
    VPUSH(CA(in->c), &in->made, copy);
    return copy;
}

/* The variable that stands for v in this copy of the body. */
static Var *inlined_var(Inlining *in, Var *v) {
    for (int i = in->old.n - 1; i >= 0; i--) {
        if (in->old.v[i] == v)
            return in->made.v[i];
    }
    return in->places ? v : copied_var(in, v);
}

static const TExpr *without_cast(const TExpr *e) {
    while (e->k == X_CAST && !e->flag)
        e = e->a;
    return e;
}

static TExpr *inlined_copy(Inlining *in, TExpr *e);

/* super(...) in an inlined constructor: the constructor of the parent for the same object. */
static TExpr *inlined_super(Inlining *in, TExpr *e) {
    Compiler *c = in->c;
    TExpr *made = tx(c, X_NEW, inlined_type(in, e->a->t), e->pos);
    made->owner = ty_follow(c, made->t)->i.d;
    made->nargs = e->nargs;
    made->args = arena_alloc(CA(c), sizeof *made->args * (size_t)(e->nargs + 1));
    for (int i = 0; i < e->nargs; i++)
        made->args[i] = inlined_copy(in, e->args[i]);
    TExpr *body = inlined_ctor(c, made, in->self);
    if (!body)
        in->failed = true;
    return body ? body : made;
}

static TExpr *inlined_copy(Inlining *in, TExpr *e) {
    if (!e)
        return NULL;
    if (in->ctor && e->k == X_CALL && e->a->k == X_SUPER)
        return inlined_super(in, e);
    if (e->k == X_THIS && !in->places)
        return in->self;
    if (e->k == X_VAR && in->places) {
        if (e->v->is_fun) { /* a named function can call itself */
            TExpr *decl = ANEW(CA(in->c), TExpr);
            *decl = *e;
            decl->v = copied_var(in, e->v);
            decl->a = inlined_copy(in, e->a);
            return decl;
        }
        TExpr *decl = ANEW(CA(in->c), TExpr);
        *decl = *e;
        decl->a = inlined_copy(in, e->a);
        decl->v = copied_var(in, e->v);
        return decl;
    }
    if (e->k == X_LOCAL && inlined_param(in, e->v) >= 0)
        return in->given[inlined_param(in, e->v)];
    Arena *arena = CA(in->c);
    TExpr *copy = ANEW(arena, TExpr);
    *copy = *e;
    copy->t = inlined_type(in, e->t);
    if (!in->keep_pos)
        copy->pos = in->pos;
    copy->a = inlined_copy(in, e->a);
    if (e->k == X_VAR || e->k == X_LOCAL)
        copy->v = inlined_var(in, e->v);
    const bool assigns = (e->k == X_BINOP && (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP)) ||
                         (e->k == X_UNOP && (e->op == OP_INCR || e->op == OP_DECR));
    if (assigns && copy->a->k == X_CAST)
        copy->a = (TExpr *)without_cast(copy->a);
    copy->b = inlined_copy(in, e->b);
    if (e->k == X_BINOP) { /* the types of the declaration decide, not those of the call */
        if (is_made_string(in->c, e, e->a))
            copy->a = string_call(in->c, copy->a);
        if (is_made_string(in->c, e, e->b))
            copy->b = string_call(in->c, copy->b);
    }
    copy->c = inlined_copy(in, e->c);
    copy->args = arena_alloc(arena, sizeof *copy->args * (size_t)(e->nargs + 1));
    for (int i = 0; i < e->nargs; i++)
        copy->args[i] = inlined_copy(in, e->args[i]);
    if (e->k == X_FUNC) {
        TFunc *fn = copy->fn = ANEW(arena, TFunc);
        *fn = *e->fn;
        fn->ret = inlined_type(in, fn->ret);
        fn->args = arena_alloc(arena, sizeof *fn->args * (size_t)(fn->nargs + 1));
        for (int i = 0; i < fn->nargs; i++) {
            fn->args[i] = e->fn->args[i];
            fn->args[i].v =
                in->places ? copied_var(in, fn->args[i].v) : inlined_var(in, fn->args[i].v);
        }
        fn->body = inlined_copy(in, e->fn->body);
    } else if (e->k == X_SWITCH) {
        copy->cases = arena_alloc(arena, sizeof *copy->cases * (size_t)(e->ncases + 1));
        for (int i = 0; i < e->ncases; i++) {
            TCase *k = &copy->cases[i];
            *k = e->cases[i];
            k->vals = arena_alloc(arena, sizeof *k->vals * (size_t)(k->n + 1));
            for (int q = k->n - 1; q >= 0; q--) /* the variables before the test that reads them */
                k->vals[q] = inlined_copy(in, e->cases[i].vals[q]);
            k->body = inlined_copy(in, e->cases[i].body);
        }
    } else if (e->k == X_TRY) {
        copy->catches = arena_alloc(arena, sizeof *copy->catches * (size_t)(e->ncases + 1));
        for (int i = 0; i < e->ncases; i++) {
            copy->catches[i] = e->catches[i];
            copy->catches[i].v =
                in->places ? copied_var(in, e->catches[i].v) : inlined_var(in, e->catches[i].v);
            copy->catches[i].t = inlined_type(in, e->catches[i].t);
            copy->catches[i].body = inlined_copy(in, e->catches[i].body);
        }
    }
    return copy;
}

/* A copy of e with variables of its own, also where e declares one twice. v is replaced by value.
 */
TExpr *copy_for_place(Compiler *c, TExpr *e, Var *v, TExpr *value) {
    TFunArg arg = {.v = v};
    TFunc none = {.nargs = v != NULL, .args = &arg};
    Inlining in = {.c = c, .fn = &none, .given = &value, .keep_pos = true, .places = true};
    return inlined_copy(&in, e);
}

static bool is_defined(const Compiler *c, const char *name) {
    for (const Define *d = c->defs; d; d = d->next) {
        if (!strcmp(d->name->s, name))
            return true;
    }
    return false;
}

static bool same_but_for_null(Compiler *c, Type *a, Type *b) {
    const int mark = trail_mark(c);
    const bool same = ty_eq(c, ty_strip_null(c, ty_resolve(a)), ty_strip_null(c, ty_resolve(b)), EQ_STRICT);
    trail_undo(c, mark);
    return same;
}

static TExpr *unchecked_cast(Compiler *c, TExpr *e, Type *t) {
    TExpr *cast = tx(c, X_CAST, t, e->pos);
    cast->a = e;
    return cast;
}

/* Numbers and Bool, which a target with static types does not let be null. */
bool is_never_null(Compiler *c, Type *t) {
    if (ty_is_null(c, t))
        return false;
    t = ty_under(c, t);
    return ty_is(c, t, c->d_int) || ty_is(c, t, c->d_float) || ty_is(c, t, c->d_bool);
}

/* The function whose body stands for the call e, NULL when the call stays. What is inline in the
 * library is not always so in that of Haxe; the arguments of Rest are what programs meet. */
static TFunc *shown_inline(Compiler *c, const TExpr *e) {
    const Field *f = e->a->k == X_FIELD ? e->a->fld : NULL;
    if (!f || !f->owner || f->flags & (FF_OVERLOAD | FF_GENERIC) ||
        (f->kind != F_METHOD && (f->kind != F_CTOR || f->owner->k != D_ABSTRACT)) ||
        (f->meth != M_INLINE && e->a->flag2 != CALL_INLINE) ||
        (f->owner->flags & DF_STD && f->owner->path != ATOM(c, "haxe.Rest") &&
         (!c->cross || f->owner != c->d_array)) ||
        (e->a->a && e->a->a->k == X_SUPER))
        return NULL;
    if (!(f->flags & FF_EXTERN) && e->a->flag2 != CALL_INLINE && is_defined(c, "no-inline"))
        return NULL;
    type_field_body(c, e->a->fld);
    return f->expr && f->expr->k == X_FUNC ? f->expr->fn : NULL;
}

/* What the type parameters of the function and its class stand for in the call e. */
static bool find_inlined_types(Inlining *in, const TExpr *e) {
    Compiler *c = in->c;
    Field *f = e->a->fld;
    in->owner = f->owner;
    if (in->self && f->owner->params.n) {
        Type *host = ty_follow(c, in->self->t);
        if (f->owner->k != D_ABSTRACT && host->k == TY_INST)
            host = ty_super(c, host, f->owner);
        if (!host || host->k != TY_INST || host->i.d != f->owner)
            return false;
        in->owner_args = host->i.p;
    }
    const Type *made = in->self ? NULL : ty_follow(c, e->t); /* by the constructor of an abstract */
    if (made && f->owner->k == D_ABSTRACT && f->name == ATOM(c, "new") && made->k == TY_INST &&
        made->i.d == f->owner)
        in->owner_args = made->i.p;
    if (f->params.n) {
        Type *own = in->owner_args ? ty_apply(c, &f->owner->params, in->owner_args, f->type)
                                   : f->type;
        in->params = &f->params;
        own = inst_params(c, &f->params, own, &in->param_args);
        if (e->a->t != f->type)
            return ty_unify(c, e->a->t, own);
        /* a conversion that the compiler has put in: only the values have the types */
        for (int i = 0; i < own->fn.n && i < e->nargs; i++) {
            if (!ty_unify(c, e->args[i]->t, own->fn.a[i].t))
                return false;
        }
    }
    return true;
}

/* A field that keeps its value. A constructor still writes the final ones of its object. */
static bool is_read_only(const Field *f) {
    if (!f)
        return false;
    const bool is_final = f->flags & FF_FINAL && !(f->flags & FF_STATIC);
    return f->kind == F_METHOD || (f->write == ACC_NEVER && !is_final);
}

/* Can what else the call does change the value of e, so that e has to be read first? */
static bool reads_place(TExpr *e) {
    if (!e || e->k == X_FUNC)
        return false;
    if (e->k == X_CALL || e->k == X_NEW ||
        (e->k == X_ARRAY && without_cast(e->a)->k != X_LOCAL && without_cast(e->a)->k != X_ARRAY) ||
        (e->k == X_FIELD && !is_read_only(e->fld)))
        return true;
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (reads_place(iter_children(e, i)))
            return true;
    }
    return false;
}

/* Does the function of an abstract assign its `this`, itself or through what it calls? */
static bool changes_self(Compiler *c, const TFunc *fn, TExpr *e, int depth) {
    if (!e || depth > MAX_INLINE_DEPTH)
        return false;
    const TExpr *self = e->k == X_CALL && e->flag && e->nargs ? without_cast(e->args[0]) : NULL;
    if (self && self->k == X_LOCAL && self->v == fn->args[0].v) {
        const TFunc *callee = shown_inline(c, e);
        if (callee && callee->nargs &&
            (callee->args[0].v->mutated || changes_self(c, callee, callee->body, depth + 1)))
            return true;
    }
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (changes_self(c, fn, iter_children(e, i), depth))
            return true;
    }
    return false;
}

/* The variable that holds e from now on. Its declaration is added to out. */
static TExpr *held_value(Compiler *c, TExpr *e, const char *name, TExpr **out, int *nout) {
    TExpr *decl = out[(*nout)++] = tx(c, X_VAR, c->t_void, e->pos);
    decl->v = new_var(c, ATOM(c, name), e->t, e->pos);
    decl->a = e;
    TExpr *read = tx(c, X_LOCAL, e->t, e->pos);
    read->v = decl->v;
    return read;
}

/* What a function that assigns `this` is called on: the place itself, not its value. What leads
 * there is evaluated once, before. NULL when e is no place. */
static TExpr *assigned_place(Compiler *c, TExpr *e, TExpr **out, int *nout) {
    e = (TExpr *)without_cast(e);
    if (e->k == X_LOCAL)
        return e;
    if (e->k != X_ARRAY && (e->k != X_FIELD || is_read_only(e->fld)))
        return NULL;
    TExpr *place = ANEW(CA(c), TExpr);
    *place = *e;
    if (e->a && tx_has_effect(c, e->a))
        place->a = held_value(c, e->a, "_this", out, nout);
    if (e->k == X_ARRAY && tx_has_effect(c, e->b))
        place->b = held_value(c, e->b, "index", out, nout);
    return place;
}

/* The tree that stands for the call e of the function fn, NULL when the call stays. */
static TExpr *expanded_call(Compiler *c, TExpr *e, TFunc *fn, bool is_ctor) {
    const bool splitting = c->splitting;
    c->splitting = false;
    const int hidden = e->flag; /* the receiver of an abstract is the first argument */
    const int n = fn->nargs;
    Inlining in = {.c = c,
                   .fn = fn,
                   .pos = e->pos,
                   .ctor = is_ctor,
                   .keep_pos = is_defined(c, "keep-inline-positions")};
    in.reads = arena_alloc(CA(c), sizeof *in.reads * (size_t)(n + 1));
    memset(in.reads, 0, sizeof *in.reads * (size_t)(n + 1));
    in.given = arena_alloc(CA(c), sizeof *in.given * (size_t)(n + 1));
    if (hidden && (!n || !e->nargs))
        return NULL;
    in.self = hidden ? e->args[0] : e->a->flag == FA_STATIC ? NULL : e->a->a;

    const bool nothing = is_ctor || is_void(c, fn->ret);
    TExpr *body = fn->body;
    if (!nothing) {
        body = as_inlined_value(c, body, fn->ret);
        if (body == fn->body && !dead_end(c, body))
            return NULL;
    }
    const bool list = body->k == X_BLOCK;
    for (int i = 0; i < (list ? body->nargs : 1); i++) {
        if (!can_inline(&in, list ? body->args[i] : body))
            return NULL;
    }
    if (!find_inlined_types(&in, e))
        return NULL;
    bool has_effect = is_ctor || tx_has_effect(c, body);
    for (int i = 0; i < e->nargs; i++)
        has_effect = has_effect || tx_has_effect(c, e->args[i]);

    /* the arguments, and variables for those that must not be repeated or left out */
    const int inits = is_ctor ? in.owner->fields.n : 0;
    int parts = list ? body->nargs : 1;
    for (int i = 0; list && i < body->nargs; i++)
        parts += body->args[i]->nargs;
    TExpr **out = arena_alloc(CA(c), sizeof *out * (size_t)(2 * n + 5 + inits + parts));
    TExpr **tests = arena_alloc(CA(c), sizeof *tests * (size_t)(n + 1));
    int nout = 0, ntests = 0;
    for (int i = hidden ? 0 : -1; i < n; i++) {
        const bool is_self = i < 0 || (hidden && i == 0);
        if (i < 0 && !in.self)
            continue;
        TExpr *arg = i < 0 ? in.self : i < e->nargs ? e->args[i] : NULL;
        TExpr *def = i < 0 ? NULL : fn->args[i].def;
        TExpr *place = NULL;
        if (hidden && i == 0 && (fn->args[0].v->mutated || changes_self(c, fn, fn->body, 0)))
            place = assigned_place(c, arg, out, &nout);
        if (place) {
            in.given[0] = in.self =
                unchecked_cast(c, place, inlined_type(&in, fn->args[0].v->type));
            continue;
        }
        const int reads = in.reads[i < 0 ? n : i];
        if (!is_self && fn->args[i].v->is_rest)
            return NULL;
        const bool missing = !arg || arg->k == X_NULL;
        const bool is_null = missing && (!def || def->k == X_NULL);
        if (is_null) {
            arg = tx_null(c, e->pos);
            arg->t = inlined_type(&in, fn->args[i].v->type);
        } else if (missing) {
            if (!is_literal(def))
                return NULL;
            arg = def;
        }
        const bool has_default = !missing && def && def->k != X_NULL;
        if (has_default && !is_literal(def))
            return NULL;
        for (TExpr *inner; arg->k == X_CALL && (c->inline_depth++, inner = inlined_call(c, arg),
                                                                   c->inline_depth--, inner);)
            arg = inner;
        Type *want = i < 0 ? arg->t : inlined_type(&in, fn->args[i].v->type);
        /* a target where numbers cannot be null needs no test, but a variable of the exact type */
        const bool is_number = c->cross && !is_self && is_never_null(c, want);
        const bool is_left_out = is_number && missing && !is_null;
        const bool may_be_null = has_default && !is_number;
        const bool loses_null = is_number && ty_is_null(c, arg->t);
        if (hidden && i == 0 && arg->k != X_BLOCK)
            arg = unchecked_cast(c, arg, want);
        else if (ty_follow(c, want)->k == TY_DYN && ty_follow(c, arg->t)->k != TY_DYN && !is_null)
            arg = unchecked_cast(c, arg, want);
        const TExpr *plain = arg;
        while (plain->k == X_CAST && !plain->flag)
            plain = plain->a;
        const bool was_field = i >= 0 && plain->k == X_LOCAL && plain->v->is_part;
        const bool simple = is_literal(plain) || plain->k == X_LOCAL || plain->k == X_THIS;
        if ((is_null || is_left_out) && !reads) /* what Haxe leaves of the variable */
            out[nout++] = tx_block(c, NULL, 0, c->t_void, e->pos);
        else if (is_null || tx_has_effect(c, arg) || (reads > 1 && !simple) ||
                 (has_effect && !splitting && (was_field || reads_place(arg))) || is_left_out ||
                 may_be_null || loses_null || (i >= 0 && fn->args[i].v->mutated)) {
            Var *v = new_var(c, i < 0 ? ATOM(c, "_this") : fn->args[i].v->name, want, e->pos);
            out[nout] = tx(c, X_VAR, c->t_void, e->pos);
            out[nout]->v = v;
            out[nout++]->a = hidden && i == 0 ? (TExpr *)plain : arg;
            v->seen_as = hidden && i == 0 && c->cross ? chosen_class(c, plain->t) : NULL;
            arg = tx(c, X_LOCAL, want, e->pos);
            arg->v = v;
            if (may_be_null) { /* if (v == null) v = def; */
                TExpr *test = tx(c, X_IF, c->t_void, e->pos);
                test->flag = 1;
                test->a = tx(c, X_PAREN, c->t_bool, e->pos);
                test->a->a = tx_binop(c, OP_EQ, arg, tx_null(c, e->pos), c->t_bool, e->pos);
                test->b = tx_binop(c, OP_ASSIGN, arg, def, want, e->pos);
                tests[ntests++] = test;
            }
        }
        if (i < 0)
            in.self = arg;
        else
            in.given[i] = arg;
        if (hidden && i == 0)
            in.self = arg;
    }
    while (ntests) /* the last one comes first */
        out[nout++] = tests[--ntests];

    for (int i = 0; i < inits; i++) { /* the values written with the variables come first */
        Field *f = in.owner->fields.v[i];
        if (f->kind == F_METHOD || !f->expr)
            continue;
        TExpr *place = tx(c, X_FIELD, inlined_type(&in, f->type), e->pos);
        place->a = in.self;
        place->fld = f;
        place->owner = f->owner;
        out[nout++] = tx_binop(c, OP_ASSIGN, place, inlined_copy(&in, f->expr), place->t, e->pos);
    }
    if (nothing) {
        for (int i = 0; i < (list ? body->nargs : 1); i++)
            out[nout++] = inlined_copy(&in, list ? body->args[i] : body);
        if (list && !body->nargs && !is_ctor)
            out[nout++] = tx_null(c, e->pos);
        return in.failed ? NULL : tx_block(c, out, nout, e->t, e->pos);
    }
    if (list) { /* its variables and those of the arguments share one block */
        for (int i = 0; i < body->nargs - 1; i++) {
            TExpr *part = body->args[i];
            const bool nested = part->k == X_BLOCK && in.owner->k == D_ABSTRACT &&
                                e->a->fld->name == ATOM(c, "new"); /* see wrap_abstract_ctor() */
            for (int k = 0; k < (nested ? part->nargs : 1); k++)
                out[nout++] = inlined_copy(&in, nested ? part->args[k] : part);
        }
        body = body->args[body->nargs - 1];
    }
    TExpr *value = inlined_copy(&in, body);
    /* a target with static types tells Null<T> from T, and has no type yet for a Null<T> that comes
     * from a type parameter */
    const bool of_param = c->cross && body->k == X_LOCAL && ty_is_null(c, fn->ret) &&
                          ty_follow(c, fn->ret)->k == TY_INST &&
                          ty_follow(c, fn->ret)->i.d->k == D_PARAM;
    const bool is_cast = of_param || !same_but_for_null(c, value->t, e->t) ||
                         (c->cross && ty_is_null(c, value->t) != ty_is_null(c, e->t));
    /* the constructor of an abstract gives its variable that type itself */
    const bool inside = !c->cross || e->a->fld->name == ATOM(c, "new");
    if (is_cast && inside)
        value = unchecked_cast(c, value, e->t);
    if (nout && c->cross && !list && value->k == X_CALL) {
        c->inline_depth++;
        TExpr *inner = inlined_call(c, value);
        c->inline_depth--;
        value = inner ? inner : value;
    }
    if (nout && c->cross && !list && value->k == X_BLOCK && value->nargs) {
        TExpr **all = arena_alloc(CA(c), sizeof *all * (size_t)(nout + value->nargs));
        memcpy(all, out, sizeof *all * (size_t)nout);
        memcpy(all + nout, value->args, sizeof *all * (size_t)value->nargs);
        value = tx_block(c, all, nout + value->nargs, value->t, e->pos);
    } else if (nout) {
        out[nout++] = value;
        value = tx_block(c, out, nout, value->t, e->pos);
    }
    if (is_cast && !inside) {
        value->t = of_param ? ty_strip_null(c, value->t) : value->t;
        value = unchecked_cast(c, value, e->t);
    } else if (nout) {
        value->t = e->t;
    }
    return value;
}

TExpr *inlined_call(Compiler *c, TExpr *e) {
    TFunc *fn = c->inline_depth < MAX_INLINE_DEPTH ? shown_inline(c, e) : NULL;
    return fn && fn->body ? expanded_call(c, e, fn, false) : NULL;
}

TExpr *inlined_ctor(Compiler *c, TExpr *made, TExpr *self) {
    Field *f = made->owner->ctor;
    if (!f || f->owner != made->owner || f->meth != M_INLINE || !f->expr || f->expr->k != X_FUNC ||
        !f->expr->fn->body)
        return NULL;
    TExpr *call = tx(c, X_CALL, c->t_void, made->pos);
    call->args = made->args;
    call->nargs = made->nargs;
    call->a = tx(c, X_FIELD, f->type, made->pos);
    call->a->a = self;
    call->a->fld = f;
    call->a->owner = f->owner;
    return expanded_call(c, call, f->expr->fn, true);
}

static Value tx_val(Mac *m, TExpr *e, bool called);

static Value inlined_val(Mac *m, TExpr *e, bool called) {
    C->inline_depth++;
    Value v = tx_val(m, e, called);
    C->inline_depth--;
    return v;
}

static Value tx_val(Mac *m, TExpr *e, bool called) {
    if (!e)
        return NULLV;
    TExpr *replaced = e->k == X_CALL ? inlined_call(C, e) : NULL;
    if (replaced)
        return inlined_val(m, replaced, called);
    Compiler *c = C;
    if (is_literal(e) && e->fld && e->fld->type)
        e = cast_literal(c, e, e->fld);
    VM *vm = m->vm;
    Value v, r;
    hx_enter(c->k, e->pos);
    switch (e->k) {
    case X_INT:
        v = INTV(e->i);
        r = tx_const(m, e, "TInt", &v);
        break;
    case X_FLOAT:
        v = float_text(m, e);
        r = tx_const(m, e, "TFloat", &v);
        break;
    case X_STRING:
        v = str_atom(vm, e->s);
        r = tx_const(m, e, "TString", &v);
        break;
    case X_BOOL:
        v = BOOLV(e->i);
        r = tx_const(m, e, "TBool", &v);
        break;
    case X_NULL:
        r = tx_const(m, e, "TNull", NULL);
        break;
    case X_THIS:
        r = tx_const(m, e, "TThis", NULL);
        break;
    case X_SUPER:
        r = tx_const(m, e, "TSuper", NULL);
        break;
    case X_LOCAL:
        r = TX("TLocal", var_val(m, e->v));
        break;
    case X_ARRAY:
        r = TX("TArray", tx_val(m, e->a, false), tx_val(m, e->b, false));
        break;
    case X_BINOP:
        r = TX("TBinop", binop_val(m, e->op), operand_val(m, e, e->a), operand_val(m, e, e->b));
        break;
    case X_FIELD:
        if (e->fld && e->fld->local) { /* a static local variable lives in a hidden field */
            r = TX("TLocal", var_val(m, e->fld->local));
            break;
        }
        if (e->a)
            v = tx_val(m, e->a, false);
        else
            v = type_expr_val(m, e, e->owner ? e->owner : e->fld->owner);
        r = TX("TField", v, access_val(m, e, called));
        break;
    case X_TYPE:
        r = TX("TTypeExpr", type_value_val(m, e->d));
        break;
    case X_PAREN:
        v = tx_val(m, e->a, false);
        if (e->annotation) {
            Cv x = values(m);
            Value metas = cv_metas(&x, e->annotation).v;
            r = TX("TMeta", AS(Arr, metas)->v[0], v);
        } else {
            r = TX("TParenthesis", v);
        }
        break;
    case X_OBJECT:
        v = arr(m);
        for (int i = 0; i < e->nargs; i++)
            push(m, v, obj(m, "name", str_atom(vm, e->names[i]),
                           "expr", tx_val(m, e->args[i], false), (char *)NULL));
        r = TX("TObjectDecl", v);
        break;
    case X_ARRAYDECL:
        r = TX("TArrayDecl", tx_list(m, e->args, e->nargs));
        break;
    case X_CALL:
        v = tx_val(m, with_self(c, e), true);
        r = TX("TCall", v, call_args_val(m, e, called_type(c, e)));
        break;
    case X_NEW: {
        Type *t = ty_follow(c, e->t);
        v = decl_ref(m, e->owner);
        r = TX("TNew", v, t->k == TY_INST ? types_val(m, t->i.p, t->i.d->params.n) : arr(m),
               call_args_val(m, e, constructor_type(c, e->t)));
        break;
    }
    case X_UNOP: {
        Cv x = values(m);
        v = cv_unop(&x, e->op, e->pos).v;
        r = TX("TUnop", v, BOOLV(e->flag), tx_val(m, e->a, false));
        break;
    }
    case X_FUNC:
        r = TX("TFunction", func_val(m, e->fn));
        break;
    case X_VAR:
        r = TX("TVar", var_val(m, e->v), tx_opt(m, e->a));
        break;
    case X_BLOCK:
        r = TX("TBlock", tx_list(m, e->args, e->nargs));
        break;
    case X_IF:
        if (e->flag)
            r = TX("TIf", condition_val(m, e->a), tx_val(m, e->b, false), NULLV);
        else
            r = TX("TIf", condition_val(m, e->a), branch_val(m, e->b), branch_val(m, e->c));
        break;
    case X_WHILE:
        r = TX("TWhile", condition_val(m, e->a), branch_val(m, e->b), BOOLV(e->flag));
        if (e->ncases)
            r = noted_val(m, e, ":loopLabel", e->ncases, r);
        break;
    case X_SWITCH:
        r = switch_val(m, e);
        break;
    case X_ISTYPE:
        r = type_check_val(m, e);
        break;
    case X_ENUM_IS:
        r = ctor_test_val(m, e);
        break;
    case X_TRY:
        v = arr(m);
        for (int i = 0; i < e->ncases; i++)
            push(m, v,
                 obj(m, "v", var_val(m, e->catches[i].v), "expr", block_val(m, e->catches[i].body),
                     (char *)NULL));
        r = TX("TTry", block_val(m, e->a), v);
        break;
    case X_RETURN:
        r = TX("TReturn", tx_opt(m, e->a));
        break;
    case X_BREAK:
        r = tx_node(m, e, "TBreak", NULL, 0);
        if (e->ncases)
            r = noted_val(m, e, ":loopLabel", e->ncases, r);
        break;
    case X_CONTINUE:
        r = tx_node(m, e, "TContinue", NULL, 0);
        break;
    case X_THROW:
        r = TX("TThrow", tx_val(m, e->a, false));
        break;
    case X_CAST:
        r = TX("TCast", tx_val(m, e->a, false), e->flag && e->d ? module_type(m, e->d) : NULLV);
        break;
    case X_ENUM_INDEX:
        r = TX("TEnumIndex", tx_val(m, e->a, false));
        break;
    case X_ENUM_PARAM:
        v = tx_val(m, e->a, false);
        r = TX("TEnumParameter", v, e->fld ? enum_field_val(m, e->fld) : NULLV, INTV(e->i));
        break;
    case X_NOP:
        r = TX("TBlock", arr(m));
        break;
    case X_IDENT:
        r = TX("TIdent", str_atom(vm, e->s));
        break;
    default:
        r = TX("TIdent", str(m, "#typed"));
        break;
    }
    hx_leave(c->k);
    return r;
}

/* ClassField.expr(): the initial value or the function, null when there is none. The nodes are
 * copied before they change, the tree of the program stays as it is. */
API(field_expr_val) {
    USE;
    Field *f = AS(Handle, a[0])->p;
    /* fields of structures have no owner and no value */
    if (f->kind == F_CTOR || (!f->owner && !f->expr))
        return;
    before_typing(m);
    type_field_body(C, f);
    TExpr *e = f->expr;
    if (!e)
        return;

    TExpr *copy = ANEW(CA(C), TExpr);
    *copy = *e;
    if (f->kind == F_VAR && f->read == ACC_INLINE && f->constant && is_literal(f->constant) &&
        literal_const(C, f)) {
        *copy = *f->constant; /* worked out already */
        copy->pos = e->pos;
        copy->fld = NULL;
        if (copy->k != X_FLOAT || isfinite(copy->f))
            e = copy;
    }
    if (e->k == X_INT && f->kind == F_VAR && ty_follow(C, f->type)->k == TY_INST &&
        ty_follow(C, f->type)->i.d == C->d_float) {
        /* an Int given to a Float variable; e may be the copy itself */
        char num[48];
        hx_fmt_float(e->i, num);
        const double number = e->i;
        *copy = *e;
        copy->k = X_FLOAT;
        copy->f = number;
        copy->s2 = ATOM(C, num);
        copy->t = f->type;
        e = copy;
    }
    if (f->kind == F_VAR && f->type)
        e = cast_literal(C, e, f);
    *r = tx_val(m, e, false);
}

/* ---- values as typed trees and types ---- */

/* The tree a typed value came from, NULL when the script has replaced its definition or something
 * in it, or made the value itself. */
static TExpr *tx_origin(Mac *m, Value v) {
    if (!is_obj(v, O_ANON))
        FAIL(C, "MACRO_CONTEXT", m->cur->pos, "Invalid expression");
    Value pos = fget(m, v, "pos"), def = fget(m, v, "expr");
    if (!is_obj(pos, O_HANDLE) || !is_obj(def, O_ENUM))
        return NULL;
    Handle *h = AS(Handle, pos);
    if (!h->typed || h->def != def.u.o)
        return NULL;
    bool same = true;
    return definition_parts(m, AS(EnumV, def), &same) == h->parts && same ? h->typed : NULL;
}

/* The compiler object behind a reference made by new_ref() or meta_access(): the receiver that is
 * bound to its function get. */
static Handle *ref_handle(Mac *m, Value v) {
    Value get = fget(m, v, "get");
    if (is_obj(get, O_FUNC) && AS(FuncO, get)->bound && is_obj(AS(FuncO, get)->self, O_HANDLE))
        return AS(Handle, AS(FuncO, get)->self);
    FAIL(C, "MACRO_CONTEXT", m->cur->pos, "Invalid type reference");
}

/* haxe.macro.Type back to a type of the compiler, the inverse of type_val(). */
static Type *un_type(Mac *m, Value v) {
    Compiler *c = C;
    if (!is_obj(v, O_ENUM))
        FAIL(c, "THROW", m->cur->pos, "Null Access");
    EnumV *e = AS(EnumV, v);
    const char *kind = e->c->name->s;
    if (!strcmp(kind, "TMono") || !strcmp(kind, "TAnonymous"))
        return ref_handle(m, e->a[0])->p;
    if (!strcmp(kind, "TDynamic")) {
        if (e->a[0].t == V_NULL)
            return c->t_dyn;
        Type *t = ty_new(c, TY_DYN);
        t->dyn = un_type(m, e->a[0]);
        return t;
    }
    if (!strcmp(kind, "TLazy")) {
        m->following = true; /* see field_type_now() */
        Value now = call_script(m, e->a[0], NULL, 0);
        m->following = false;
        return un_type(m, now);
    }
    if (!strcmp(kind, "TFun")) {
        int n = is_obj(e->a[0], O_ARR) ? AS(Arr, e->a[0])->n : 0;
        TArg *args = arena_alloc(CA(c), sizeof *args * (size_t)(n + 1));
        for (int i = 0; i < n; i++) {
            Value arg = AS(Arr, e->a[0])->v[i];
            Value name = fget(m, arg, "name"), opt = fget(m, arg, "opt");
            args[i] = (TArg){is_obj(name, O_STR) ? str_to_atom(m->vm, AS(Str, name)) : ATOM(c, ""),
                             opt.t == V_BOOL && opt.u.i, un_type(m, fget(m, arg, "t"))};
        }
        return ty_fun(c, args, n, un_type(m, e->a[1]));
    }

    /* TInst, TEnum, TType, TAbstract: a declaration with its arguments */
    Handle *h = ref_handle(m, e->a[0]);
    Decl *d = h->p;
    ensure(c, d, PH_PARAMS);
    if (d->k == D_PARAM || (h->tag == H_CLASS && d->k == D_ABSTRACT))
        return d->self;
    int n = is_obj(e->a[1], O_ARR) ? AS(Arr, e->a[1])->n : 0;
    if (d == m->main->d_dynamic || d == m->mc->d_dynamic) {
        if (!n)
            return c->t_dyn;
        Type *t = ty_new(c, TY_DYN);
        t->dyn = un_type(m, AS(Arr, e->a[1])->v[0]);
        return t;
    }
    if (n != d->params.n)
        FAIL(c, "TYPE_PARAMS", m->cur->pos, "Invalid number of type parameters for %s",
             decl_str(d));
    Type **args = arena_alloc(CA(c), sizeof *args * (size_t)(n + 1));
    for (int i = 0; i < n; i++)
        args[i] = un_type(m, AS(Arr, e->a[1])->v[i]);
    return ty_inst(c, d, args);
}

/* ---- haxe.macro.Context: messages ---- */

static Atom *need_str(Mac *m, Value v) {
    if (!is_obj(v, O_STR))
        FAIL(C, "THROW", m->cur->pos, "Null Access");
    return str_to_atom(m->vm, AS(Str, v));
}

static Pos need_pos(Mac *m, Value v) {
    if (!is_obj(v, O_HANDLE) || AS(Handle, v)->tag != H_POS)
        FAIL(C, "THROW", m->cur->pos, "Invalid expression");
    return un_pos(v, m->cur->pos);
}

/* error(message, ?pos) ends the macro: `hard` makes the exception pass by every handler of the
 * script. Only a surrounding compiler service hands it on as a value. No service itself, since the
 * exception must not be taken for a compiler error of this call. */
static bool ctx_error(VM *vm, Value *a, int n, Value *r) {
    (void)r;
    Mac *m = vm->mac;
    if (!m)
        return vm_throw(vm, "The compiler can only be asked while a macro runs");
    if (a[0].t == V_NULL)
        return vm_throw(vm, "Null Access");
    if (n > 1 && a[1].t == V_NULL)
        return vm_throw(vm, "Invalid expression");
    vm->hard = true;
    bool gc = vm->gc_off;
    vm->gc_off = true;
    Value error;
    if (new_error_object(m, a[0], n > 1 ? a[1] : mk_pos(m, m->cur->pos), &error))
        vm->exc = error;
    vm->gc_off = gc;
    return false;
}

/* reportError(message, pos): the macro goes on, the compilation does not succeed. The first report
 * is kept; inside another macro it works like error(). */
static bool ctx_report_error(VM *vm, Value *a, int n, Value *r) {
    Mac *m = vm->mac;
    if (!m || m->cur->up)
        return ctx_error(vm, a, n, r);
    Core *k = m->cur->c->k;
    if (k->late.set)
        return true;
    Str *s = is_obj(a[0], O_STR) ? AS(Str, a[0]) : NULL;
    k->late = (Diag){.set = true,
                     .code = "MACRO_CONTEXT",
                     .pos = n > 1 ? un_pos(a[1], m->cur->pos) : m->cur->pos,
                     .msg = s ? arena_strndup(&k->arena, s->s, s->len) : (char *)""};
    return true;
}

/* Added every time, unlike the messages of the compiler, which note() shows once. */
static void add_note(Mac *m, Value *a, bool warning) {
    Pos p = need_pos(m, a[1]);
    VPUSH(&C->k->arena, &C->k->notes, ((Note){warning, "", need_str(m, a[0])->s, p}));
}

API(ctx_warning) {
    USE;
    add_note(m, a, true);
}

API(ctx_info) {
    USE;
    add_note(m, a, false);
}

API(ctx_messages) {
    USE;
    *r = arr(m);
    for (int i = 0; i < C->k->notes.n; i++) {
        Note *note = &C->k->notes.v[i];
        Value v[2] = {str(m, note->text), mk_pos(m, note->pos)};
        push(m, *r, mk_enum(m, "Context.Message", note->warning ? "Warning" : "Info", v, 2));
    }
}

/* keepMessages(flags): drops the messages whose flag is not set. */
API(ctx_keep) {
    USE;
    Arr *flags = AS(Arr, a[0]);
    int kept = 0;
    for (int i = 0; i < C->k->notes.n; i++) {
        if (i >= flags->n || truthy(flags->v[i]))
            C->k->notes.v[kept++] = C->k->notes.v[i];
    }
    C->k->notes.n = kept;
}

/* ---- haxe.macro.Context: where the macro is used ---- */

API(ctx_pos) {
    USE;
    *r = mk_pos(m, m->cur->pos);
}

API(ctx_expected) {
    USE;
    if (m->cur->expected)
        *r = type_val(m, m->cur->expected);
}

API(ctx_args) {
    USE;
    const ExprVec *args = m->cur->args;
    if (!args)
        return;
    Cv x = values(m);
    *r = arr(m);
    for (int i = 0; i < args->n; i++)
        push(m, *r, cv_expr(&x, args->v[i]).v);
}

/* The type a @:genericBuild macro has to provide, else the declaration being built, else the class
 * around the call. */
API(ctx_local_type) {
    USE;
    const MacCtx *x = m->cur;
    if (x->local && x->nrest >= 0) {
        Value v[2] = {decl_ref(m, x->local->i.d), types_val(m, x->rest, x->nrest)};
        *r = mk_enum(m, "Type.Type", "TInst", v, 2);
        return;
    }
    if (x->local) {
        *r = type_val(m, x->local);
        return;
    }
    Decl *d = x->build;
    if (!d && C->sc)
        d = C->sc->cls;
    /* A MacroType in a typedef has a module, but no enclosing class. */
    if (!d || (!x->build && d->k == D_TYPEDEF))
        return;
    if (d->k == D_ABSTRACT) { /* the class of its functions */
        Value v[2] = {new_ref(m, H_CLASS, d), arr(m)};
        *r = mk_enum(m, "Type.Type", "TInst", v, 2);
        return;
    }
    *r = type_val(m, d->self);
}

API(ctx_module) {
    USE;
    Module *mod = NULL;
    if (m->cur->build)
        mod = m->cur->build->mod;
    else if (C->sc)
        mod = C->sc->mod;
    *r = mod ? str_atom(m->vm, mod->path) : str(m, "");
}

API(ctx_method) {
    USE;
    if (C->sc && C->sc->field && !m->cur->build)
        *r = str_atom(m->vm, C->sc->field->name);
}

/* The local variables in sight by name, the innermost of each name. Compiler temporaries start with
 * a backquote and are left out. as_vars: the TVar of each, otherwise its type. */
static Value locals_map(Mac *m, bool as_vars) {
    Value map = new_string_map(m);
    Value set = map_method(m, map, "set"), exists = map_method(m, map, "exists");
    for (Local *l = C->locals; l; l = l->up) {
        Value entry[2] = {str_atom(m->vm, l->name), NULLV};
        if (truthy(call_script(m, exists, entry, 1)) || l->name->s[0] == '`')
            continue;
        entry[1] = as_vars ? var_val(m, l->v) : type_val(m, l->v->type);
        call_script(m, set, entry, 2);
    }
    return map;
}

API(ctx_vars) {
    USE;
    *r = locals_map(m, false);
}

API(ctx_tvars) {
    USE;
    *r = locals_map(m, true);
}

/* The positions of all calls that led here: the frames of each macro, then where it was used. */
API(ctx_macro_stack) {
    USE;
    *r = arr(m);
    int top = m->vm->nframes;
    for (MacCtx *x = m->cur; x; x = x->up) {
        Pos p;
        for (; top > x->base; top--) {
            if (vm_span(m->vm, top - 1, &p))
                push(m, *r, mk_pos(m, p));
        }
        if (x->pos.f)
            push(m, *r, mk_pos(m, x->pos));
    }
}

/* ---- haxe.macro.Context: fields of a build macro ---- */

static CType *simple_type_path(Compiler *c, Atom *name, Pos p) {
    CType *t = ANEW(CA(c), CType);
    t->k = CT_PATH;
    t->pos = t->path.pos = p;
    t->path.name = name;
    return t;
}

/* Build macros see the abstract constructor as a function returning the
 * abstract. Keep the source declaration intact if the macro returns null.
 *
 *   new(...) { body }
 * becomes
 *   _new(...):Abstract<...> { @:this var this; body; return cast this; }
 *
 * restore_constructor() is the way back. */
static FieldDecl *build_constructor(Compiler *c, Decl *d, FieldDecl *src) {
    FieldDecl *f = ANEW(CA(c), FieldDecl);
    *f = *src;
    f->fn = ANEW(CA(c), Func);
    *f->fn = *src->fn;
    f->name = ATOM(c, "_new");
    Pos p = src->pos;
    p.hi = p.lo;
    f->meta = ANEW(CA(c), Meta);
    *f->meta = (Meta){.name = ATOM(c, ":noCompletion"), .pos = p, .next = src->meta};
    f->fn->ret = simple_type_path(c, d->name, p);
    for (int i = 0; i < d->ast->params.n; i++) {
        TypeArg arg = {.t = simple_type_path(c, d->ast->params.v[i].name, p)};
        VPUSH(CA(c), &f->fn->ret->path.params, arg);
    }
    if (d->flags & DF_MULTITYPE && !(f->flags & AC_EXTERN)) {
        /* a new list with extern in front, the old one belongs to the source */
        memset(&f->access, 0, sizeof f->access);
        VPUSH(CA(c), &f->access, ((Access){AC_EXTERN, p}));
        for (int i = 0; i < src->access.n; i++)
            VPUSH(CA(c), &f->access, src->access.v[i]);
        f->flags |= AC_EXTERN;
    }

    Expr *original = src->fn->body;
    if (!original)
        return f;
    Expr *body = mk_expr(c->k, E_BLOCK, p);
    Expr *init = mk_expr(c->k, E_VARS, p);
    Meta *tag = ANEW(CA(c), Meta);
    *tag = (Meta){.name = ATOM(c, ":this"), .pos = p};
    VarDecl self = {.name = ATOM(c, "this"), .pos = p, .type = d->ast->type, .meta = tag};
    VPUSH(CA(c), &init->vars, self);
    VPUSH(CA(c), &body->args, init);
    if (original->k == E_BLOCK) {
        for (int i = 0; i < original->args.n; i++)
            VPUSH(CA(c), &body->args, original->args.v[i]);
    } else {
        VPUSH(CA(c), &body->args, original);
    }
    Expr *ret = mk_expr(c->k, E_RETURN, p);
    ret->a = mk_expr(c->k, E_CAST, p);
    ret->a->a = mk_ident(c->k, "this", p);
    VPUSH(CA(c), &body->args, ret);
    f->fn->body = body;
    return f;
}

/* @:this var this; */
static bool declares_receiver(Compiler *c, const Expr *e) {
    return e->k == E_VARS && e->vars.n == 1 && e->vars.v[0].name == ATOM(c, "this") &&
           meta_has(e->vars.v[0].meta, ":this");
}

/* return cast this; */
static bool returns_receiver(Compiler *c, const Expr *e) {
    const Expr *cast = e->k == E_RETURN ? e->a : NULL;
    const Expr *value = cast && cast->k == E_CAST ? cast->a : NULL;
    return value && value->k == E_IDENT && value->name == ATOM(c, "this");
}

/* Normal typing supplies its own receiver and result. Remove just the
 * generated wrappers, preserving edits to the statements between them. */
static void restore_constructor(Compiler *c, FieldDecl *f) {
    f->name = ATOM(c, "new");
    f->fn->ret = NULL;
    if (f->meta && f->meta->name == ATOM(c, ":noCompletion"))
        f->meta = f->meta->next;
    Expr *body = f->fn->body;
    if (!body || body->k != E_BLOCK || body->args.n < 2)
        return;
    if (declares_receiver(c, body->args.v[0]) &&
        returns_receiver(c, body->args.v[body->args.n - 1])) {
        body->args.n -= 2;
        memmove(body->args.v, body->args.v + 1, (size_t)body->args.n * sizeof *body->args.v);
    }
}

/* Macros see the constructors of an enum as fields, ctor_from_field() is the way back. */
static FieldDecl *field_from_ctor(Compiler *c, const EnumCtorDecl *e) {
    FieldDecl *f = ANEW(CA(c), FieldDecl);
    f->name = e->name;
    f->pos = f->npos = e->pos;
    f->meta = e->meta;
    f->doc = e->doc;
    f->kind = e->args.n || e->params.n ? FD_FUN : FD_VAR;
    f->type = e->ret;
    if (f->kind == FD_FUN) {
        f->fn = ANEW(CA(c), Func);
        f->fn->params = e->params;
        f->fn->ret = e->ret;
        for (int i = 0; i < e->args.n; i++)
            VPUSH(CA(c), &f->fn->args, e->args.v[i]);
    }
    return f;
}

API(ctx_fields) {
    USE;
    Decl *d = m->cur->build ? m->cur->build : m->cur->used;
    if (!d)
        return;
    /* a @:genericBuild macro starts from the source, whatever build macros made of the class */
    const TypeDecl *ast = !m->cur->build && d->written ? d->written : d->ast;
    Cv x = values(m);
    if (d->k != D_ENUM && d->k != D_ABSTRACT) {
        *r = cv_fields(&x, ast->fields.v, ast->fields.n).v;
        return;
    }
    VEC(FieldDecl *) shown = {0};
    if (d->k == D_ENUM) {
        for (int i = 0; i < ast->ctors.n; i++)
            VPUSH(CA(C), &shown, field_from_ctor(C, ast->ctors.v[i]));
    } else {
        for (int i = 0; i < ast->fields.n; i++) {
            FieldDecl *f = ast->fields.v[i];
            if (f->kind == FD_FUN && !(f->flags & AC_STATIC) && f->name == ATOM(C, "new"))
                f = build_constructor(C, d, f);
            VPUSH(CA(C), &shown, f);
        }
    }
    *r = cv_fields(&x, shown.v, shown.n).v;
}

/* ---- haxe.macro.Context: conditional compilation ---- */

API(ctx_defined) {
    USE;
    *r = BOOLV(define_get(C->defs, need_str(m, a[0])) != NULL);
}

API(ctx_defined_value) {
    USE;
    Atom *v = define_get(C->defs, need_str(m, a[0]));
    if (v)
        *r = str_atom(m->vm, v);
}

/* Compiler.define(name, ?value) */
API(ctx_define) {
    USE;
    const char *value = n > 1 && is_obj(a[1], O_STR) ? AS(Str, a[1])->s : "1";
    comp_define(m->main, need_str(m, a[0])->s, value);
}

API(ctx_defines) {
    USE;
    Value map = new_string_map(m), set = map_method(m, map, "set");
    for (Define *d = C->defs; d; d = d->next) {
        Value entry[2] = {str_atom(m->vm, d->name), str_atom(m->vm, d->value)};
        call_script(m, set, entry, 2);
    }
    *r = map;
}

/* ---- haxe.macro.Context: finding types and modules ---- */

static bool is_letter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

/* "pack.pack.Module" as the path of a new module. */
static void check_module_name(Mac *m, Atom *path, Pos p) {
    const char *dot = strrchr(path->s, '.');
    const char *name = dot ? dot + 1 : path->s;
    if (!*name)
        FAIL(C, "PARSE_IDENTIFIER", p,
             "Module \"%s\" does not have a valid name. Module name must not be empty.", path->s);
    for (const char *t = path->s; t < name; t++) {
        if (*t != '.' && *t != '_' && !is_letter(*t) && !is_digit(*t))
            FAIL(C, "PARSE_IDENTIFIER", p,
                 "\"%.*s\" is not a valid package name:\nInvalid character: %c",
                 (int)(name - path->s - 1), path->s, *t);
    }

    bool ok = *name == '_' || is_letter(*name);
    for (const char *t = name; *t; t++)
        ok = ok && (*t == '_' || is_letter(*t) || is_digit(*t));
    if (!ok)
        FAIL(C, "PARSE_IDENTIFIER", p,
             "Module \"%s\" does not have a valid name. \"%s\" is not a valid module name.",
             path->s, name);
    if (*name >= 'a' && *name <= 'z')
        FAIL(C, "PARSE_IDENTIFIER", p,
             "Module \"%s\" does not have a valid name. "
             "Module name should start with an uppercase letter: \"%s\"",
             path->s, name);
}

static Type *type_of_decl(Compiler *c, Decl *d) {
    ensure(c, d, PH_PARAMS);
    return d == c->d_dynamic ? c->t_dyn : d->self;
}

/* Adds a declaration to a list of Type (as_type) or ModuleType values, followed by the class that
 * holds its functions when it is an abstract. */
static void push_decl(Mac *m, Value list, Decl *d, bool as_type) {
    Value inst[2] = {decl_ref(m, d), arr(m)}, no_params = arr(m);
    for (int i = 0; i < d->params.n; i++)
        push(m, inst[1], type_val(m, d->params.v[i].t));

    if (!as_type)
        push(m, list, module_type(m, d));
    else if (d == m->main->d_dynamic || d == m->mc->d_dynamic)
        push(m, list, mk_enum(m, "Type.Type", "TAbstract", inst, 2));
    else
        push(m, list, type_val(m, type_of_decl(C, d)));
    if (!has_impl(d) || d->impl_gone)
        return;

    Value impl[2] = {new_ref(m, H_CLASS, d), no_params};
    if (as_type)
        push(m, list, mk_enum(m, "Type.Type", "TInst", impl, 2));
    else
        push(m, list, mk_enum(m, "Type.ModuleType", "TClassDecl", impl, 1));
}

/* Do not let a case-insensitive file reader turn a lowercase identifier
 * into a module. Keep exact names already registered by the compiler. */
static Module *load_context_module(Mac *m, Atom *path, bool required) {
    const char *dot = strrchr(path->s, '.');
    if (lower_ident(dot ? dot + 1 : path->s) && !find_module(C, path)) {
        if (required)
            fail_type_not_found(C, m->cur->pos, path->s);
        return NULL;
    }
    return load_module(C, path, m->cur->pos, required);
}

/* getType(path) looks in this order and takes the first declaration found:
 *   1. a name without a dot, or Module.Type, as it would be written at the place of the macro
 *   2. the module of that path (std.* also without the prefix) and the type of that name in it
 *   3. the root module for a name without a dot, types visible by their path for others */
API(ctx_get_type) {
    USE;
    Compiler *c = C;
    const Pos p = m->cur->pos;
    Atom *full = need_str(m, a[0]);
    /* Only an uppercase penultimate component introduces a subtype. */
    const char *dot = strrchr(full->s, '.'), *before = dot;
    while (before && before > full->s && before[-1] != '.')
        before--;
    bool sub = before && *before >= 'A' && *before <= 'Z';
    if (!full->len || (dot && !dot[1] && !sub))
        FAIL(c, "THROW:PARSE_IDENTIFIER", p, "Empty module name is not allowed");
    Atom *path = sub ? atom_n(c->at, full->s, (size_t)(dot - full->s)) : full;
    Atom *name = dot ? ATOM(c, dot + 1) : full;
    const bool in_module = c->sc && c->sc->mod;

    Module *mod = NULL;
    Decl *d = NULL;
    if (in_module && !dot && !lower_ident(full->s)) {
        d = resolve_name(c, c->sc, full, p);
    } else if (in_module && sub && !strchr(path->s, '.')) {
        Module *near = resolve_module(c, c->sc, path, p);
        d = near ? find_module_type(near, name) : NULL;
    }
    if (!d) {
        mod = load_context_module(m, path, false);
        if (!mod && !strncmp(path->s, "std.", 4))
            mod = load_context_module(m, ATOM(c, path->s + 4), false);
        d = mod ? find_module_type(mod, name) : NULL;
        if (!d && !dot && c->root)
            d = find_module_type(c->root, full);
        if (!d && dot && in_module)
            d = visible_type(c->sc, full);
    }
    if (!d) {
        if (mod)
            FAIL(c, "TYPE_NOT_FOUND", p, "Module %s does not define type %s", mod->path->s,
                 name->s);
        FAIL(c, "THROW:TYPE_NOT_FOUND", p, "Type not found '%s'", full->s);
    }
    ensure(c, d, PH_HEADER);
    *r = type_val(m, inst_params(c, &d->params, d->self, NULL));
}

API(ctx_get_module) {
    USE;
    Module *mod = load_context_module(m, need_str(m, a[0]), true);
    *r = arr(m);
    for (int i = 0; i < mod->types.n; i++)
        push_decl(m, *r, mod->types.v[i], true);
    if (mod->statics)
        push_decl(m, *r, mod->statics, true);
}

/* The class holding an abstract's methods shares its declaration with the
 * abstract. Keep the class reference where un_type would erase the distinction. */
static Decl *abstract_impl_ref(Mac *m, Value v) {
    if (!is_obj(v, O_ENUM) || strcmp(AS(EnumV, v)->c->name->s, "TInst"))
        return NULL;
    const Handle *h = ref_handle(m, AS(EnumV, v)->a[0]);
    return h->tag == H_CLASS && ((Decl *)h->p)->k == D_ABSTRACT ? h->p : NULL;
}

/* TypeTools.toModuleType(type) */
API(type_module) {
    USE;
    if (abstract_impl_ref(m, a[0])) {
        *r = mk_enum(m, "Type.ModuleType", "TClassDecl", AS(EnumV, a[0])->a, 1);
        return;
    }
    Type *t = ty_resolve(un_type(m, a[0]));
    if (t->k == TY_DYN) {
        *r = module_type(m, C->d_dynamic);
        return;
    }
    if (t->k != TY_INST || t->i.d->k == D_PARAM)
        FAIL(C, "MACRO_CONTEXT", m->cur->pos, "Cannot convert this type to a module type");
    *r = module_type(m, t->i.d);
}

/* The declarations of the program from number `from` on, as far as their header is known. For
 * onGenerate() they come as types, in the order in which the program sets them up. */
static Value all_types(Mac *m, bool as_type, int from) {
    Compiler *c = m->main;
    Value list = arr(m);
    int n = c->decls.n;
    Decl **all = as_type ? decl_order(c, &n) : c->decls.v;
    for (int i = from; i < n; i++) {
        Decl *d = all[i];
        /* the class with the fields of a module comes after the types of that module */
        Decl *fields = !as_type && d->mod ? d->mod->statics : NULL;
        const int ntypes = fields ? d->mod->types.n : 0;
        if (d->k != D_PARAM && d->phase >= PH_HEADER && (d != fields || !ntypes))
            push_decl(m, list, d, as_type);
        if (ntypes && d == d->mod->types.v[ntypes - 1] && fields->phase >= PH_HEADER)
            push_decl(m, list, fields, as_type);
    }
    return list;
}

API(ctx_all_types) {
    USE;
    *r = all_types(m, false, 0);
}

/* ---- haxe.macro.Context: parsing and typing ---- */

/* parse(text, pos) puts the whole tree at pos. parseInlineString (within) says that the text stands
 * at pos in the file, so positions in the tree count from there. */
static Value parse_text(Mac *m, Value *a, bool within) {
    Atom *text = need_str(m, a[0]);
    Pos p = need_pos(m, a[1]);
    if (!text->len)
        FAIL(C, "THROW", p, "Invalid expression");
    SrcFile *f = src_new(CA(C), p.f ? p.f->path : "?", text->s, text->len);
    if (within && p.f && p.f->blank) {
        /* the lines of an unknown file are those read here: fill its text up to them */
        char *filled = arena_alloc(CA(C), (size_t)p.lo + text->len + 1);
        memset(filled, ' ', (size_t)p.lo);
        memcpy(filled + p.lo, text->s, text->len + 1);
        p.f = src_new(CA(C), p.f->path, filled, (size_t)p.lo + text->len);
    }
    f->outer = p.f;
    f->within = within;
    f->shift = p.lo;
    f->span = p.hi - p.lo;
    Cv x = values(m);
    x.fix = &p;
    x.within = within;
    return cv_expr(&x, parse_expr_string(C->k, f, C->defs, 0, false)).v;
}

API(ctx_parse) {
    USE;
    *r = parse_text(m, a, false);
}

API(ctx_parse_inline) {
    USE;
    *r = parse_text(m, a, true);
}

/* MacroStringTools.formatString(text, pos): 'like $this' */
API(ctx_format) {
    USE;
    Expr *e = mk_expr(C->k, E_STRING, un_pos(a[1], m->cur->pos));
    e->name = need_str(m, a[0]);
    e->flag = 1; /* in single quotes */
    Cv x = values(m);
    *r = cv_expr(&x, format_string(C, e)).v;
}

/* Types an expression at the place of the macro, with its local variables in sight. Outside of any
 * function it is typed as in a static function of the module. The typing state is put back on both
 * ways out; new locals of the expression end with it. */
static TExpr *type_in_context(Mac *m, Value v) {
    Compiler *c = C;
    before_typing(m);
    FnCtx *outer = c->fn, here = {.is_static = true, .depth = 1};
    TFunc holder = {0};
    here.fn = &holder;
    here.ret = c->t_dyn;
    if (!outer)
        c->fn = &here;
    if (!c->sc)
        c->sc = m->cur->build ? m->cur->build->mod->scope : c->root->scope;
    Local *locals = c->locals;
    Expr *syntax = un_expr(m, v, m->cur->pos);
    bool reflect = c->reflect_expr;
    bool caught = c->k->caught;

    ErrFrame fr;
    TRY_BEGIN(c, fr);
    if (mem_setjmp(fr.jb)) {
        TRY_END(c, fr);
        c->k->caught = caught;
        c->reflect_expr = reflect;
        c->locals = locals;
        c->fn = outer;
        hx_rethrow(c->k);
    }
    c->k->caught = true; /* the script may catch the error */
    c->reflect_expr = true;
    const int values = c->type_values.n;
    TExpr *e = type_expr(c, syntax, WVAL);
    c->type_values.n = values; /* a script may look at an abstract as a value */
    TRY_END(c, fr);
    c->reflect_expr = reflect;
    c->k->caught = caught;
    c->locals = locals;
    c->fn = outer;
    return e;
}

API(ctx_typeof) {
    USE;
    *r = type_val(m, type_in_context(m, a[0])->t);
}

API(ctx_type_expr) {
    USE;
    *r = tx_val(m, type_in_context(m, a[0]), false);
}

/* Typed code as an expression of a macro: a number in Mac.stored, see cv_expr(). */
static Value stored_expr_val(Mac *m, TExpr *t) {
    Expr *e = mk_expr(C->k, E_TYPED, t->pos);
    e->typed = t;
    Cv x = values(m);
    return cv_expr(&x, e).v;
}

/* storeExpr(expr) */
API(ctx_store) {
    USE;
    *r = stored_expr_val(m, type_in_context(m, a[0]));
}

/* rawTyped(typed): the tree a TypedExpr was made from, null when the script has changed it. */
API(ctx_raw) {
    USE;
    TExpr *t = tx_origin(m, a[0]);
    if (t)
        *r = stored_expr_val(m, t);
}

/* storedVar(v, declared, pos): a use of the variable, or its declaration without a value. It is the
 * same variable wherever the script puts it. null for one that the script has made itself. */
API(ctx_stored_var) {
    USE;
    Compiler *c = C;
    Value meta = fget(m, a[0], "meta"), get = fget(m, meta, "get"), id = fget(m, a[0], "id");
    if (!is_obj(get, O_FUNC) || !AS(FuncO, get)->bound || !is_obj(AS(FuncO, get)->self, O_HANDLE))
        return;
    Handle *h = AS(Handle, AS(FuncO, get)->self);
    Var *v = (void *)((char *)h->p - offsetof(Var, meta));
    if (h->tag != H_META || id.t != V_INT || v->id != id.u.i)
        return;
    v->captured = true; /* it may end up in another function than its declaration */
    v->no_write = v->is_final = false; /* the script may split a declaration from its value */
    TExpr *e = tx(c, a[1].u.i ? X_VAR : X_LOCAL, a[1].u.i ? c->t_void : v->type, un_pos(a[2], m->cur->pos));
    e->v = v;
    *r = stored_expr_val(m, e);
}

/* takesThis(field): an instance method of an abstract, a call names its value as first argument */
API(ctx_takes_this) {
    USE;
    const Handle *h = ref_handle(m, a[0]);
    const Field *f = h->p;
    *r = BOOLV(h->tag == H_FIELD && f->flags & FF_IMPL && !(f->flags & FF_STATIC));
}

API(ctx_declares_final) {
    USE;
    TExpr *e = tx_origin(m, a[0]);
    *r = BOOLV(e && e->k == X_VAR && e->v && e->v->is_final);
}

/* TypeTools.setVarName(tvar, name) */
API(type_var_name) {
    USE;
    if (!is_obj(a[0], O_ANON))
        FAIL(C, "THROW", m->cur->pos, "Null Access");
    /* the metadata lies in the variable itself, so its place leads there */
    Handle *h = ref_handle(m, fget(m, a[0], "meta"));
    Var *v = (void *)((char *)h->p - offsetof(Var, meta));
    v->name = need_str(m, a[1]);
}

/* The path under which a quotation names the enum class a[0] of the macro side. */
API(reify_enum_path) {
    USE;
    Compiler *mc = m->mc;
    if (!is_obj(a[0], O_CLASS))
        return;
    for (int i = 0; i < mc->decls.n; i++) {
        Decl *d = mc->decls.v[i];
        if (d->k != D_ENUM || d->rt != AS(Class, a[0]))
            continue;
        const bool main_type = d->name == d->mod->name;
        *r = str_atom(m->vm, main_type ? d->mod->path : atom_join(mc, d->mod->path, ".", d->name));
        return;
    }
}

/* ---- haxe.macro.Context: imports ---- */

static Module *local_imports(Mac *m) {
    Decl *d = m->cur->build;
    if (d)
        return d->import_mod ? d->import_mod : d->mod;
    return C->sc ? scope_imports(C->sc) : NULL;
}

static Value import_mode_val(Mac *m, const TypeDecl *d) {
    if (d->alias) {
        Value alias = str_atom(m->vm, d->alias);
        return mk_enum(m, "ImportMode", "IAsName", &alias, 1);
    }
    return mk_enum(m, "ImportMode", d->import_all ? "IAll" : "INormal", NULL, 0);
}

/* The last one goes first, as in Haxe. */
API(ctx_imports) {
    USE;
    Module *mod = local_imports(m);
    *r = arr(m);
    if (!mod || !mod->ast)
        return;
    for (int i = mod->ast->decls.n - 1; i >= 0; i--) {
        TypeDecl *d = mod->ast->decls.v[i];
        if (d->k != TD_IMPORT)
            continue;
        Value path = arr(m);
        for (int k = 0; k < d->import.n; k++) {
            const PathPart *part = &d->import.v[k];
            push(m, path, obj(m, "pos", mk_pos(m, part->pos),
                              "name", str_atom(m->vm, part->name), (char *)NULL));
        }
        push(m, *r, obj(m, "path", path, "mode", import_mode_val(m, d), (char *)NULL));
    }
}

API(ctx_usings) {
    USE;
    Module *mod = local_imports(m);
    *r = arr(m);
    for (int i = mod ? mod->usings.n - 1 : -1; i >= 0; i--)
        push(m, *r, new_ref(m, H_CLASS, mod->usings.v[i]));
}

/* The module whose imports beginImports() extends and endImports() cuts back. */
static Module *current_import_module(Compiler *c) {
    return c->sc ? scope_imports(c->sc) : c->root;
}

/* beginImports(imports, usings) answers how many there were before; endImports() takes that. */
API(ctx_begin_imports) {
    USE;
    Compiler *c = C;
    Module *mod = current_import_module(c);
    ModuleDecl *md = ANEW(CA(c), ModuleDecl);
    const char *path = m->cur->pos.f ? m->cur->pos.f->path : "?";
    for (int s = 0; s < 2; s++) {
        const char *keyword = s ? "using" : "import";
        Arr *names = is_obj(a[s], O_ARR) ? AS(Arr, a[s]) : NULL;
        for (int i = 0; names && i < names->n; i++) {
            const char *text = hx_sprintf(c->k, "%s %s;", keyword, need_str(m, names->v[i])->s);
            ModuleDecl *one =
                parse_module(c->k, src_new(CA(c), path, text, strlen(text)), c->defs);
            for (int k = 0; k < one->decls.n; k++)
                VPUSH(CA(c), &md->decls, one->decls.v[k]);
        }
    }
    *r = obj(m, "a", INTV(mod->imports.n), "b", INTV(mod->usings.n), (char *)NULL);
    for (int i = 0; i < md->decls.n; i++)
        module_import(c, mod, md->decls.v[i]);
}

API(ctx_end_imports) {
    USE;
    Module *mod = current_import_module(C);
    mod->imports.n = fget(m, a[0], "a").u.i;
    mod->usings.n = fget(m, a[0], "b").u.i;
}

/* ---- haxe.macro.Context: operations on types ---- */

/* resolveType(complexType, pos) */
API(ctx_resolve) {
    USE;
    if (a[0].t == V_NULL)
        FAIL(C, "THROW", m->cur->pos, "Null Access");
    Pos p = need_pos(m, a[1]);
    CType *t = un_ctype(m, a[0], p);
    Scope *s = C->sc;
    if (!s)
        s = m->cur->build ? m->cur->build->mod->scope : C->root->scope;
    *r = type_val(m, t ? load_ctype(C, s, t) : ty_mono(C));
}

API(ctx_complex) {
    USE;
    Cv x = values(m);
    CType *t = ctype_of(C, un_type(m, a[0]), m->cur->pos);
    if (t)
        *r = cv_ctype(&x, t).v;
}

/* Whether an abstract declares "to y" for exactly this type, without a function. */
static bool declares_cast_to(Compiler *c, Type *from, Type *to) {
    from = ty_follow(c, from);
    if (from->k != TY_INST || from->i.d->k != D_ABSTRACT || from->i.d->flags & DF_CORE)
        return false;
    Decl *d = from->i.d;
    ensure(c, d, PH_HEADER);
    for (int i = 0; i < d->to.n; i++) {
        const AbsCast *q = &d->to.v[i];
        if (!q->f && ty_eq(c, ty_apply(c, &d->params, from->i.p, q->t), to, EQ_STRICT))
            return true;
    }
    return false;
}

/* unify(from, to). An exact declared conversion settles more than the general rules do; those come
 * second, implicit casts last. */
API(ctx_unify) {
    USE;
    Compiler *c = C;
    before_typing(m);
    Type *to = un_type(m, a[1]), *from = un_type(m, a[0]);
    if (declares_cast_to(c, from, to) || ty_unify_quiet(c, from, to)) {
        *r = BOOLV(1);
        return;
    }
    TExpr *ignored;
    TExpr *value = cast_expr(c, tx_null(c, m->cur->pos), from, m->cur->pos);
    *r = BOOLV(can_coerce(c, value, to, &ignored));
}

/* follow(type, ?once) */
API(ctx_follow) {
    USE;
    if (abstract_impl_ref(m, a[0])) {
        *r = a[0];
        return;
    }
    const bool once = n > 1 && truthy(a[1]);
    Type *t = ty_resolve(un_type(m, a[0]));
    if (!once)
        t = ty_follow(C, t);
    else if (t->k == TY_INST && t->i.d->k == D_TYPEDEF)
        t = ty_resolve(ty_expand_typedef(C, t));
    *r = followed_type_val(m, t);
}

/* followWithAbstracts(type, ?once): once looks through one typedef or one abstract. */
API(ctx_follow_abs) {
    USE;
    if (abstract_impl_ref(m, a[0])) {
        *r = a[0];
        return;
    }
    const bool once = n > 1 && truthy(a[1]);
    Type *t = ty_resolve(un_type(m, a[0]));
    if (t->k == TY_INST && t->i.d->k == D_TYPEDEF) {
        if (once) {
            *r = followed_type_val(m, ty_expand_typedef(C, t));
            return;
        }
        t = ty_follow(C, t);
    }
    if (t->k == TY_INST && t->i.d->flags & DF_MULTITYPE) {
        Type *chosen = multi_type(C, t, NULL);
        if (chosen) {
            *r = followed_type_val(m, once ? chosen : ty_under(C, chosen));
            return;
        }
    }
    if (!once)
        t = ty_under(C, t);
    else if (t->k == TY_INST && t->i.d->k == D_ABSTRACT && !(t->i.d->flags & DF_CORE))
        t = ty_apply(C, &t->i.d->params, t->i.p, t->i.d->under);
    *r = followed_type_val(m, t);
}

/* applyTypeParameters(type, [params], [types]) */
API(ctx_apply) {
    USE;
    Compiler *c = C;
    Type *t = un_type(m, a[0]);
    TParams params = {0};
    Arr *from = is_obj(a[1], O_ARR) ? AS(Arr, a[1]) : NULL;
    Arr *to = is_obj(a[2], O_ARR) ? AS(Arr, a[2]) : NULL;
    if (!from || !to || from->n != to->n)
        FAIL(c, "MACRO_CONTEXT", m->cur->pos, "%s is not applicable", "Type parameters");
    Type **types = arena_alloc(CA(c), sizeof *types * (size_t)(from->n + 1));
    for (int i = 0; i < from->n; i++) {
        TParam param = {0};
        param.t = un_type(m, fget(m, from->v[i], "t"));
        param.d = param.t->i.d;
        VPUSH(CA(c), &params, param);
        types[i] = un_type(m, to->v[i]);
    }
    *r = type_val(m, ty_apply(c, &params, types, t));
}

/* TypeTools.toString(type) */
API(ctx_type_str) {
    USE;
    Decl *impl = abstract_impl_ref(m, a[0]);
    if (impl) {
        *r = str(m, impl_path(C, impl));
        return;
    }
    Type *t = ty_resolve(un_type(m, a[0]));
    C->pr_monos.n = 0;
    if (t->k == TY_INST && t->i.d->k == D_TYPEDEF && t->i.d->under) {
        Type *statics = ty_resolve(t->i.d->under);
        if (statics->k == TY_ANON && statics->an->status == AS_ABSTRACT)
            t = statics->an->of->statics_type == t->i.d ? statics : t;
        if (t == statics) {
            *r = str(m, ty_str(C, statics));
            return;
        }
    }
    /* the typedef Class<X> has its name, what stands behind it does not */
    if (t->k == TY_ANON && t->an->status >= AS_CLASS && t->an->of && t->an->of->k != D_PARAM) {
        const char *kind = "AbstractStatics";
        if (t->an->status == AS_CLASS)
            kind = "Statics";
        else if (t->an->status == AS_ENUM)
            kind = "EnumStatics";
        *r = str(m, hx_sprintf(C->k, "{ %s %s }", kind, t->an->of->path->s));
        return;
    }
    *r = str(m, ty_str(C, t));
}

API(ctx_mono) {
    USE;
    *r = type_val(m, ty_mono(C));
}

/* ---- haxe.macro.Context: positions and files ---- */

/* Offsets are bytes in the compiler and characters in {min, max, file}. */
API(ctx_infos) {
    USE;
    Pos p = need_pos(m, a[0]);
    int min = p.f && p.lo <= (int)p.f->len ? src_chars(p.f, p.lo) : p.lo;
    int max = p.f && p.hi <= (int)p.f->len ? src_chars(p.f, p.hi) : p.hi;
    *r = obj(m, "min", INTV(min), "max", INTV(max), "file", str(m, p.f ? p.f->path : "?"),
             (char *)NULL);
}

/* The file of a path: one that a module came from, one seen here before, or read now. Of a file
 * that cannot be read nothing is known: it becomes one line of min_len blanks, long enough for the
 * offsets asked for. */
static SrcFile *ensure_known_file(Mac *m, const char *path, int min_len) {
    for (int s = 0; s < 2; s++) {
        Compiler *c = s ? m->mc : m->main;
        for (int i = 0; i < c->modlist.n; i++) {
            SrcFile *f = c->modlist.v[i]->file; /* NULL for one made by a hook */
            if (f && !strcmp(f->path, path))
                return f;
        }
    }
    for (int i = 0; i < m->files.n; i++) {
        if (!strcmp(m->files.v[i]->path, path) && (int)m->files.v[i]->len >= min_len)
            return m->files.v[i];
    }

    const char *text;
    size_t len;
    Compiler *c = m->main;
    bool known;
    if (lists_folders(c))
        known = c->loader.open(c->loader.ud, c, path, &text, &len);
    else
        known = load_file(c, path, &text, &len);
    if (!known) {
        char *blank = arena_alloc(CA(m->mc), (size_t)min_len + 1);
        memset(blank, ' ', (size_t)min_len);
        text = blank;
        len = (size_t)min_len;
    }
    SrcFile *f = src_new(CA(m->mc), hx_sprintf(m->mc->k, "%s", path), text, len);
    f->blank = !known;
    VPUSH(CA(m->mc), &m->files, f);
    return f;
}

/* PositionTools: [first line, column, last line, column] in the outermost file. */
API(pos_lines) {
    USE;
    Pos p = un_pos(a[0], m->cur->pos);
    int ends[2] = {p.lo, p.hi};
    *r = arr(m);
    for (int i = 0; i < 2; i++) {
        SrcFile *f = p.f;
        int offset = ends[i];
        while (f && f->outer) {
            offset = f->shift + (f->within ? offset : 0);
            f = f->outer;
        }
        push(m, *r, INTV(f ? src_line(f, offset) : 0));
        push(m, *r, INTV(f ? src_col(f, offset) : 0));
    }
}

/* makePosition({min, max, file}). Offsets outside of the file end up at its end. */
API(ctx_make_pos) {
    USE;
    Value min = fget(m, a[0], "min"), max = fget(m, a[0], "max");
    int min_len = max.t == V_INT && max.u.i > 0 && max.u.i < 1 << 24 ? max.u.i : 0;
    SrcFile *f = ensure_known_file(m, need_str(m, fget(m, a[0], "file"))->s, min_len);
    int len = (int)f->len;
    int lo = min.t == V_INT && min.u.i >= 0 ? skip_chars(f, 0, min.u.i) : -1;
    int hi = max.t == V_INT ? skip_chars(f, 0, max.u.i) : 0;
    if (lo < 0 || lo > len)
        lo = len;
    if (hi < lo || hi > len)
        hi = len;
    *r = mk_pos(m, (Pos){f, lo, hi});
}

/* Reify.pos(file id, path, min, max), written into quotations by pos_node() in macro.c. */
API(reify_pos) {
    USE;
    int id = a[0].u.i;
    SrcFile *f = id >= 0 && id < m->files.n ? m->files.v[id] : NULL;
    *r = mk_pos(m, (Pos){f, a[2].u.i, a[3].u.i});
}

API(ctx_resolve_path) {
    USE;
    Atom *name = need_str(m, a[0]);
    const char *text;
    size_t len;
    if (lists_folders(C)) {
        FoundFile found;
        if (strlen(name->s) == name->len && find_file(C, name->s, &found)) {
            *r = str(m, found.path);
            return;
        }
    } else if (load_file(C, name->s, &text, &len)) {
        *r = str(m, C->found_at ? C->found_at : name->s);
        return;
    }
    FAIL(C, "THROW", m->cur->pos, "File not found '%s'", name->s);
}

/* The folders searched for modules, the one searched first at the front. */
API(ctx_paths) {
    USE;
    *r = arr(m);
    for (int i = m->main->folders.n - 1; i >= 0; i--)
        push(m, *r, str(m, m->main->folders.v[i]));
    for (int i = C->loader.ndirs - 1; i >= 0; i--)
        push(m, *r, str(m, folder_name(C, C->loader.dirs[i])));
    push(m, *r, str(m, ""));
    if (C->library)
        push(m, *r, str(m, folder_name(C, C->library)));
}

API(comp_library) {
    USE;
    *r = C->library ? str(m, folder_name(C, C->library)) : NULLV;
}

/* ---- haxe.macro.Context: new types ---- */

static bool declares_macros(const ModuleDecl *md) {
    for (int i = 0; i < md->decls.n; i++) {
        const TypeDecl *d = md->decls.v[i];
        for (int k = 0; d->k == TD_CLASS && k < d->fields.n; k++) {
            if (d->fields.v[k]->flags & AC_MACRO)
                return true;
        }
    }
    return false;
}

/* What the values read next should be. A value of the wrong type is then reported with all of v. */
static void set_expected_result(Mac *m, const char *what, Value v) {
    m->want = what;
    m->whole = v;
}

/* Adds TypeDefinition values as a module of the program.
 * path: of the module, NULL to take package and name of the first definition.
 * scope: NULL, or two values with the imports and usings of the module. */
static void define_types(Mac *m, Atom *path, Value *defs, int n, Pos p, Value *scope) {
    Compiler *c = C;
    ModuleDecl *md = ANEW(CA(c), ModuleDecl);
    for (int i = 0; i < n; i++) {
        Atom *pack;
        set_expected_result(m, "TypeDefinition", defs[i]);
        TypeDecl *d = un_typedef(m, defs[i], p, &pack);
        m->want = NULL;
        if (i == 0) {
            p = d->pos;
            if (!path)
                path = atom_join(c, pack, ".", d->name);
            check_module_name(m, path, p);
            if (scope)
                un_module_scope(m, md, scope[0], scope[1], p);
        }
        VPUSH(CA(c), &md->decls, d);
    }
    if (n)
        add_types(c, path, p.f, md, p, scope != NULL);
    if (c == m->mc || !declares_macros(md))
        return;

    /* a class with macro functions has to exist on the macro side as well. The values are read a
     * second time: the two compilers must not share the trees, both change them */
    ModuleDecl *twin = ANEW(CA(m->mc), ModuleDecl);
    if (scope)
        un_module_scope(m, twin, scope[0], scope[1], p);
    for (int i = 0; i < n; i++) {
        Atom *pack;
        VPUSH(CA(m->mc), &twin->decls, un_typedef(m, defs[i], p, &pack));
    }
    add_types(m->mc, path, p.f, twin, p, scope != NULL);
}

API(ctx_define_type) {
    USE;
    define_types(m, NULL, a, 1, m->cur->pos, NULL);
}

/* defineModule(path, types, imports, usings) */
API(ctx_define_module) {
    USE;
    Arr *types = is_obj(a[1], O_ARR) ? AS(Arr, a[1]) : NULL;
    if (types)
        define_types(m, need_str(m, a[0]), types->v, types->n, m->cur->pos, a + 2);
}

/* ---- haxe.macro.Context: events and data ---- */

/* Context.hooked(event), see ORDER MACRO_EVENT. Registering again changes nothing. */
API(ctx_hooked) {
    USE;
    int event = a[0].u.i;
    m->main->hooks |= 1 << event;
}

API(ctx_init_done) {
    USE;
    *r = BOOLV(m->main->init_done);
}

/* getMainExpr(): the call of main, known once everything is typed. A module-level main counts when
 * the type of that name has none. */
API(ctx_main_expr) {
    USE;
    Compiler *c = m->main;
    Field *f = c->entry;
    if (!f) {
        Module *mod = c->main_name ? find_module(c, ATOM(c, c->main_name)) : NULL;
        if (!mod || !m->typed)
            return;
        Atom *name = ATOM(c, "main");
        Decl *d = find_module_type(mod, mod->name);
        if (!d || !decl_static(c, d, name))
            d = mod->statics;
        f = d ? decl_static(c, d, name) : NULL;
    }
    if (f)
        *r = tx_val(m, tx_call(c, tx_static(c, f, (Pos){0}), NULL, 0, c->t_void, (Pos){0}), false);
}

/* Resources go into the machine of the program at once. */
API(ctx_add_resource) {
    USE;
    Atom *name = need_str(m, a[0]);
    BytesO *data = is_obj(a[1], O_BYTES) ? AS(BytesO, a[1]) : NULL;
    if (!data)
        FAIL(C, "MACRO_CONTEXT", m->cur->pos, "Invalid resource data");
    resource_store(m->main->vm, name->s, data->b, data->n);
}

API(ctx_resource_names) {
    USE;
    *r = resource_names(m->main->vm, m->vm);
}

API(ctx_resource) {
    USE;
    *r = resource_data(m->main->vm, m->vm, need_str(m, a[0])->s);
}

/* Text that is the same for values of the same structure, for Context.signature(). Every value
 * starts with a letter for its kind; objects met before are named by their number, which ends
 * cycles. */
typedef struct Description {
    Mac *m;
    Buf b;
    VEC(Obj *) seen;
} Description;

static void describe_value(Description *d, Value v);

static void describe_items(Description *d, const Value *v, int n) {
    for (int i = 0; i < n; i++) {
        describe_value(d, v[i]);
        buf_putc(&d->b, ',');
    }
}

static void describe_scalar(Buf *b, Value v) {
    if (v.t == V_NULL) {
        buf_putc(b, 'n');
    } else if (v.t == V_FLOAT) {
        char num[48];
        hx_digits(v.u.f, 17, num);
        buf_printf(b, "d%s", num);
    } else {
        buf_printf(b, "%c%d", v.t == V_BOOL ? 'b' : 'i', (int)v.u.i);
    }
}

static void describe_value(Description *d, Value v) {
    if (v.t != V_OBJ) {
        describe_scalar(&d->b, v);
        return;
    }
    Obj *o = v.u.o;
    if (o->kind == O_STR) {
        const Str *s = (Str *)o;
        buf_printf(&d->b, "s%d:", (int)s->len);
        buf_put(&d->b, s->s, s->len);
        return;
    }
    for (int i = 0; i < d->seen.n; i++) {
        if (d->seen.v[i] == o) {
            buf_printf(&d->b, "r%d", i);
            return;
        }
    }
    VPUSH(CA(d->m->main), &d->seen, o);
    hx_enter(d->m->main->k, d->m->cur->pos);
    switch (o->kind) {
    case O_ARR: {
        const Arr *list = (Arr *)o;
        buf_putc(&d->b, '[');
        describe_items(d, list->v, list->n);
        buf_putc(&d->b, ']');
        break;
    }
    case O_ANON: {
        const AnonO *anon = (AnonO *)o;
        buf_putc(&d->b, '{');
        for (int i = 0; i < anon->n; i++) {
            buf_printf(&d->b, "%s=", anon->k[i]->s);
            describe_value(d, anon->v[i]);
            buf_putc(&d->b, ',');
        }
        buf_putc(&d->b, '}');
        break;
    }
    case O_ENUM: {
        const EnumV *e = (EnumV *)o;
        buf_printf(&d->b, "%s.%s(", e->c->en->name->s, e->c->name->s);
        describe_items(d, e->a, e->n);
        buf_putc(&d->b, ')');
        break;
    }
    case O_INST: {
        const Inst *inst = (Inst *)o;
        buf_printf(&d->b, "c%s{", inst->cls->name->s);
        describe_items(d, inst->f, inst->cls->nfields);
        buf_putc(&d->b, '}');
        break;
    }
    case O_MAP: {
        const MapO *map = (MapO *)o;
        buf_putc(&d->b, 'm');
        for (int i = 0; i < map->used; i++) {
            if (!map->e[i].live)
                continue;
            describe_value(d, map->e[i].k);
            buf_putc(&d->b, '>');
            describe_value(d, map->e[i].v);
            buf_putc(&d->b, ',');
        }
        break;
    }
    case O_FUNC: {
        const FuncO *fn = (FuncO *)o;
        buf_printf(&d->b, "f%s", fn->p->name ? fn->p->name->s : "");
        describe_value(d, fn->self);
        break;
    }
    default: {
        const Handle *h = o->kind == O_HANDLE ? (Handle *)o : NULL;
        if (h && h->tag == H_POS)
            buf_printf(&d->b, "p%s:%d-%d", h->p ? ((SrcFile *)h->p)->path : "?", h->lo, h->hi);
        else if (h && h->tag >= H_CLASS && h->tag <= H_ABSTRACT)
            buf_printf(&d->b, "t%s", ((Decl *)h->p)->path->s);
        else
            buf_printf(&d->b, "k%d", (int)o->kind);
    }
    }
    hx_leave(d->m->main->k);
}

API(ctx_describe) {
    USE;
    Description d = {.m = m};
    buf_init(&d.b, &m->vm->mem);
    describe_value(&d, a[0]);
    *r = OBJV(str_new(m->vm, d.b.n ? d.b.s : "", d.b.n));
    buf_free(&d.b);
}

/* ---- haxe.macro.Compiler ---- */

/* addGlobalMetadata(filter, meta, recursive, to types, to fields). The text is read as the metadata
 * of a class. */
API(ctx_global_meta) {
    USE;
    const char *text = hx_sprintf(C->k, "%s class X {}", need_str(m, a[1])->s);
    ModuleDecl *md = parse_module(C->k, src_new(CA(C), "--macro", text, strlen(text)), C->defs);
    GlobalMeta g = {need_str(m, a[0])->s, md->decls.n ? md->decls.v[0]->meta : NULL, truthy(a[2]),
                    truthy(a[3]), a[4].u.i};
    VPUSH(CA(m->main), &m->main->gmetas, g);
}

/* patchField(type, field, static, type of the field or null to remove it) */
API(comp_patch) {
    USE;
    Patch p = {need_str(m, a[0])->s, need_str(m, a[1])->s, truthy(a[2]), NULL};
    if (a[3].t != V_NULL) {
        const char *text = hx_sprintf(C->k, "typedef X = %s;", need_str(m, a[3])->s);
        ModuleDecl *md = parse_module(C->k, src_new(CA(C), "--macro", text, strlen(text)), C->defs);
        p.type = md->decls.v[0]->type;
    }
    VPUSH(CA(m->main), &m->main->patches, p);
}

/* Both compilers forget which files they have seen in the folders. */
static void forget_seen_folders(Mac *m) {
    m->main->seen.n = m->mc->seen.n = 0;
    memset(m->main->seen_first, 0, sizeof m->main->seen_first);
    memset(m->mc->seen_first, 0, sizeof m->mc->seen_first);
}

API(comp_add_path) {
    USE;
    VPUSH(CA(m->main), &m->main->folders, folder_name(C, need_str(m, a[0])->s));
    forget_seen_folders(m);
}

API(comp_flush) {
    USE;
    forget_seen_folders(m);
}

/* builtIn(package): the modules of the embedded library in it, then its packages as "name.". The
 * paths are sorted, so equal names follow each other. */
API(comp_built_in) {
    USE;
    *r = arr(m);
    char *folder = hx_sprintf(C->k, "%s", need_str(m, a[0])->s);
    for (char *s = folder; *s; s++) {
        if (*s == '.')
            *s = '/';
    }
    const size_t len = strlen(folder);
    for (int packages = 0; packages < 2; packages++) {
        const char *last = "", *path;
        for (size_t i = 0; (path = std_path(i)); i++) {
            if (len && (strncmp(path, folder, len) || path[len] != '/'))
                continue;
            const char *name = path + (len ? len + 1 : 0), *slash = strchr(name, '/');
            if (packages != (slash != NULL))
                continue;
            size_t length = packages ? (size_t)(slash - name) : strlen(name) - strlen(".hx");
            const char *item =
                hx_sprintf(C->k, "%.*s%s", (int)length, name, packages ? "." : "");
            if (strcmp(item, last))
                push(m, *r, str(m, item));
            last = item;
        }
    }
}

API(comp_lists) {
    USE;
    *r = BOOLV(lists_folders(C));
}

/* The entry point is independent of where --main appeared in an HXML file. */
API(comp_main) {
    USE;
    Compiler *c = m->main;
    if (c->main_name)
        *r = str(m, c->main_name);
}

static void push_all(Mac *m, Value list, const char *const *texts, int n) {
    for (int i = 0; i < n; i++)
        push(m, list, str(m, texts[i]));
}

static void push_pair(Mac *m, Value list, const char *flag, const char *value) {
    push(m, list, str(m, flag));
    push(m, list, str(m, value));
}

/* The build in the words of a Haxe command line. */
API(comp_args) {
    USE;
    *r = arr(m);
    const BuildOptions *o = m->main->opt;
    if (o && o->project_args) {
        push_all(m, *r, (const char *const *)o->cli_args, o->ncli_args);
        return;
    }
    if (o && o->cli_args) {
        /* Expose the equivalent interpreter command. Keep flag order, aliases
         * and spelling, without the inferred source root or script arguments. */
        push_pair(m, *r, "-main", m->main->main_name);
        push(m, *r, str(m, "--interp"));
        push_all(m, *r, (const char *const *)o->cli_args, o->ncli_args);
        if (o->check_only)
            push(m, *r, str(m, "--no-output"));
        return;
    }
    push_pair(m, *r, "--main", m->main->main_name);
    for (int i = 0; i < C->loader.ndirs; i++)
        push_pair(m, *r, "-cp", C->loader.dirs[i]);
    for (int i = 0; o && i < o->ndefines; i++)
        push_pair(m, *r, "-D", o->defines[i]);
    for (int i = 0; o && i < o->nmacros; i++)
        push_pair(m, *r, "--macro", o->macros[i]);
    push(m, *r, str(m, "--interp"));
}

/* ---- table of services ---- */

/* The native behind an extern function of haxe.macro.*, NULL when there is none. The names are
 * those of the declarations in src/std/haxe/macro. */
Native macro_native(const char *name) {
    static const struct {
        const char *name;       /* without "haxe.macro." */
        Native fn;
    } table[] = {
        {"Context.error", ctx_error},
        {"Context.reportError", ctx_report_error},
        {"Context.warning", ctx_warning},
        {"Context.info", ctx_info},
        {"Context.currentPos", ctx_pos},
        {"Context.getExpectedType", ctx_expected},
        {"Context.getCallArguments", ctx_args},
        {"Context.getLocalType", ctx_local_type},
        {"Context.getLocalModule", ctx_module},
        {"Context.getLocalMethod", ctx_method},
        {"Context.getLocalVars", ctx_vars},
        {"Context.getBuildFields", ctx_fields},
        {"Context.defined", ctx_defined},
        {"Context.definedValue", ctx_defined_value},
        {"Context.getDefines", ctx_defines},
        {"Context.getType", ctx_get_type},
        {"Context.getModule", ctx_get_module},
        {"Context.parse", ctx_parse},
        {"Context.parseInlineString", ctx_parse_inline},
        {"Context.typeof", ctx_typeof},
        {"Context.typeExpr", ctx_type_expr},
        {"Context.rawTyped", ctx_raw},
        {"Context.storedVar", ctx_stored_var},
        {"Context.takesThis", ctx_takes_this},
        {"Context.declaresFinal", ctx_declares_final},
        {"Context.getLocalImports", ctx_imports},
        {"Context.getLocalUsing", ctx_usings},
        {"Context.beginImports", ctx_begin_imports},
        {"Context.endImports", ctx_end_imports},
        {"Context.resolveType", ctx_resolve},
        {"Context.toComplexType", ctx_complex},
        {"Context.unify", ctx_unify},
        {"Context.follow", ctx_follow},
        {"Context.followWithAbstracts", ctx_follow_abs},
        {"Context.getPosInfos", ctx_infos},
        {"Context.makePosition", ctx_make_pos},
        {"Context.defineType", ctx_define_type},
        {"Context.defineModule", ctx_define_module},
        {"Context.makeMonomorph", ctx_mono},
        {"Context.storeExpr", ctx_store},
        {"Context.hooked", ctx_hooked},
        {"Context.initMacrosDone", ctx_init_done},
        {"Context.getMainExpr", ctx_main_expr},
        {"Context.getMessages", ctx_messages},
        {"Context.getAllModuleTypes", ctx_all_types},
        {"Context.addData", ctx_add_resource},
        {"Context.resourceNames", ctx_resource_names},
        {"Context.resource", ctx_resource},
        {"Context.describe", ctx_describe},
        {"Context.resolvePath", ctx_resolve_path},
        {"Context.getMacroStack", ctx_macro_stack},
        {"Context.getLocalTVars", ctx_tvars},
        {"Context.getClassPath", ctx_paths},
        {"Context.keepMessages", ctx_keep},

        {"Reify.enumPath", reify_enum_path},
        {"Reify.pos", reify_pos},

        {"TypeTools.applyTypeParameters", ctx_apply},
        {"TypeTools.toString", ctx_type_str},
        {"TypeTools.toModuleType", type_module},
        {"TypeTools.setVarName", type_var_name},

        {"Compiler.setDefine", ctx_define},
        {"Compiler.globalMetadata", ctx_global_meta},
        {"Compiler.patchField", comp_patch},
        {"Compiler.addFolder", comp_add_path},
        {"Compiler.builtIn", comp_built_in},
        {"Compiler.listsFolders", comp_lists},
        {"Compiler.flushDiskCache", comp_flush},
        {"Compiler.arguments", comp_args},
        {"Compiler.entryPoint", comp_main},
        {"Compiler.libraryPath", comp_library},

        {"MacroStringTools.formatString", ctx_format},

        {"PositionTools.lines", pos_lines},
    };
    static const char prefix[] = "haxe.macro.";
    const size_t prefix_len = sizeof prefix - 1;
    if (strncmp(name, prefix, prefix_len))
        return NULL;
    for (size_t i = 0; i < sizeof table / sizeof *table; i++) {
        if (!strcmp(table[i].name, name + prefix_len))
            return table[i].fn;
    }
    return NULL;
}

/* ---- arguments of a macro ---- */

/* Whether a parameter takes syntax: Expr, Dynamic, something unknown or an EitherType with one of
 * them, also behind Null<T> and typedefs. */
static bool is_expr_type(Compiler *mc, Type *t) {
    for (int i = 0; i < 20; i++) {
        t = ty_resolve(t);
        if (t->k == TY_DYN || t->k == TY_MONO)
            return true;
        if (t->k != TY_INST)
            return false;
        if (same_type_path(t->i.d, "haxe.macro.Expr"))
            return true;
        if (same_type_path(t->i.d, "haxe.extern.EitherType"))
            return is_expr_type(mc, t->i.p[0]) || is_expr_type(mc, t->i.p[1]);
        if (t->i.d == mc->d_null)
            t = t->i.p[0];
        else if (t->i.d->k == D_TYPEDEF)
            t = ty_expand_typedef(mc, t);
        else
            return false;
    }
    return false;
}

/* The value of constant syntax, for parameters that are not expressions. False when e is not
 * constant. */
static bool constant_value(Mac *m, Expr *e, Value *out) {
    VM *vm = m->vm;
    switch (e->k) {
    /* The parser already includes a numeric sign in a literal. A unary
     * expression or explicit type check is syntax for the macro, not data. */
    case E_INT:
    case E_FLOAT: {
        TExpr *t = fold_const(m->mc, type_expr(m->mc, e, WVAL));
        if (!t || (t->k != X_INT && t->k != X_FLOAT))
            return false;
        *out = t->k == X_FLOAT ? FLOATV(t->f) : INTV(t->i);
        return true;
    }
    case E_STRING:
        *out = str_atom(vm, e->name);
        return true;
    case E_IDENT:
        if (!strcmp(e->name->s, "true") || !strcmp(e->name->s, "false"))
            *out = BOOLV(e->name->s[0] == 't');
        else if (!strcmp(e->name->s, "null"))
            *out = NULLV;
        else
            return false;
        return true;
    case E_PAREN:
        return constant_value(m, e->a, out);
    case E_ARRAYDECL:
        *out = arr(m);
        for (int i = 0; i < e->args.n; i++) {
            Value v;
            if (!constant_value(m, e->args.v[i], &v))
                return false;
            push(m, *out, v);
        }
        return true;
    case E_OBJECT:
        *out = OBJV(anon_new(vm, e->fields.n));
        for (int i = 0; i < e->fields.n; i++) {
            Value v;
            if (!constant_value(m, e->fields.v[i].e, &v))
                return false;
            anon_set(vm, AS(AnonO, *out), e->fields.v[i].name, v);
        }
        return true;
    default:
        return false;
    }
}

/* Constant syntax without interpolation; typed constants turn back into syntax. */
static Expr *plain_literal(Compiler *c, Expr *e) {
    Expr *r = ANEW(CA(c), Expr);
    *r = *e;
    switch (e->k) {
    case E_STRING:
        r->flag = 0;
        break;
    case E_PAREN:
        r->a = plain_literal(c, e->a);
        break;
    case E_ARRAYDECL:
        r->args.v = arena_alloc(CA(c), sizeof *r->args.v * (size_t)(e->args.n + 1));
        for (int i = 0; i < e->args.n; i++)
            r->args.v[i] = plain_literal(c, e->args.v[i]);
        break;
    case E_OBJECT:
        r->fields.v = arena_alloc(CA(c), sizeof *r->fields.v * (size_t)(e->fields.n + 1));
        for (int i = 0; i < e->fields.n; i++) {
            r->fields.v[i] = e->fields.v[i];
            r->fields.v[i].e = plain_literal(c, e->fields.v[i].e);
        }
        break;
    case E_TYPED: {
        Expr *literal = typed_literal(c, e->typed);
        if (literal)
            r = literal;
        break;
    }
    default:
        break;
    }
    return r;
}

static bool is_constant_syntax(Expr *e) {
    switch (e->k) {
    case E_INT:
    case E_FLOAT:
    case E_STRING:
        return true;
    case E_IDENT:
        return !strcmp(e->name->s, "true") || !strcmp(e->name->s, "false") ||
               !strcmp(e->name->s, "null");
    case E_PAREN:
        return is_constant_syntax(e->a);
    case E_ARRAYDECL:
        for (int i = 0; i < e->args.n; i++) {
            if (!is_constant_syntax(e->args.v[i]))
                return false;
        }
        return true;
    case E_OBJECT:
        for (int i = 0; i < e->fields.n; i++) {
            if (!is_constant_syntax(e->fields.v[i].e))
                return false;
        }
        return true;
    default:
        return false;
    }
}

/* An argument that the macro gets as syntax. */
static Value convert_syntax(Mac *m, Compiler *c, const TArg *param, Expr *e, Pos p) {
    if (param->name && (e->k == E_ARRAYDECL || e->k == E_OBJECT) && is_constant_syntax(e)) {
        /* a constant has to be a well typed value of its own */
        Atom *outer = c->arg_name;
        c->arg_name = param->name;
        type_expr(c, plain_literal(c, e), WVAL);
        c->arg_name = outer;
    }
    /* a context for the conversion alone, enter_macro() comes later */
    MacCtx x = {.up = m->cur, .c = c, .pos = p, .base = m->vm->nframes};
    m->cur = &x;
    Cv cv = {.c = c, .m = m, .mode = CV_VALUE};
    Value v = cv_expr(&cv, e).v;
    m->cur = x.up;
    return v;
}

/* Types a constant on the macro side against its parameter, as in a static function. */
static void check_constant(Compiler *mc, Expr *e, Type *expected) {
    Scope *sc = mc->sc;
    FnCtx *fn = mc->fn, here = {.is_static = true, .depth = 1};
    TFunc holder = {0};
    here.fn = &holder;
    here.ret = mc->t_dyn;
    mc->fn = &here;
    if (!sc)
        mc->sc = mc->root->scope;
    TExpr *t = type_expr(mc, e, WTYPE(expected));
    coerce(mc, t, expected, e->pos);
    mc->fn = fn;
    mc->sc = sc;
}

/* An argument that the macro gets as plain data: a constant, or a name of an enum abstract. */
static Value convert_constant(Mac *m, Compiler *c, const TArg *param, Expr *e) {
    Compiler *mc = m->mc;
    e = plain_literal(c, e);
    Type *expected = ty_follow(mc, param->t);
    if (e->k == E_IDENT && expected->k == TY_INST && expected->i.d->flags & DF_ENUM_ABSTRACT) {
        /* a member of the expected enum abstract */
        ensure(mc, expected->i.d, PH_FIELDS);
        Field *f = decl_static(mc, expected->i.d, e->name);
        TExpr *member = f && f->flags & FF_ENUM_VALUE ? const_of(mc, f, e->pos) : NULL;
        if (member && member->k == X_STRING)
            return str(m, member->s->s);
        if (member && member->k == X_INT)
            return INTV(member->i);
    }
    Value v;
    if (!constant_value(m, e, &v)) {
        if (expected->k == TY_INST && expected->i.d == mc->d_any)
            return NULLV; /* as in Haxe */
        FAIL(c, "TYPE_MISMATCH", e->pos, "haxe.macro.Expr should be %s\nFor function argument '%s'",
             ty_str(mc, param->t), param->name ? param->name->s : "");
    }
    check_constant(mc, e, param->t);
    return v;
}

static bool is_function_literal(const Expr *e) {
    while (e->k == E_PAREN || e->k == E_META)
        e = e->a;
    return e->k == E_FUNCTION;
}

/* A function written as an argument for a parameter that takes a function. The macro gets it ready to
 * be called: it becomes the result of a function in a module of its own on the macro side, so it
 * knows nothing of the code around the call. */
static Value convert_function(Mac *m, Compiler *c, const TArg *param, Expr *e, Pos p) {
    Compiler *mc = m->mc;
    /* the two compilers must not share the tree */
    Value syntax = convert_syntax(m, c, param, e, p);
    MacCtx x = {.up = m->cur, .c = c, .pos = p, .base = m->vm->nframes};
    m->cur = &x;
    Expr *copy = un_expr(m, syntax, e->pos);
    m->cur = x.up;

    FieldDecl *fd = ANEW(CA(mc), FieldDecl);
    fd->name = ATOM(mc, "make");
    fd->kind = FD_FUN;
    fd->flags = AC_STATIC | AC_PUBLIC;
    fd->pos = fd->npos = e->pos;
    fd->fn = ANEW(CA(mc), Func);
    fd->fn->body = mk_expr(mc->k, E_RETURN, e->pos);
    fd->fn->body->a = copy;
    TypeDecl *td = ANEW(CA(mc), TypeDecl);
    td->k = TD_CLASS;
    td->name = ATOM(mc, hx_sprintf(mc->k, "MacroArgument_%d", mc->modlist.n));
    td->pos = td->npos = e->pos;
    VPUSH(CA(mc), &td->fields, fd);
    ModuleDecl *md = ANEW(CA(mc), ModuleDecl);
    VPUSH(CA(mc), &md->decls, td);

    Decl *d = find_module_type(add_types(mc, td->name, e->pos.f, md, e->pos, true), td->name);
    ensure(mc, d, PH_FIELDS);
    Field *make = decl_static(mc, d, fd->name);
    make->type = ty_fun(mc, NULL, 0, ty_under(mc, param->t));
    make->sig = SIG_READY;
    make->incomplete = false;
    Proto *run = code_add(mc, m->vm, make);
    Value r = NULLV;
    if (!run || !vm_call_proto(m->vm, run, NULL, 0, &r))
        raise_exc(m, c, p);
    return r;
}

/* data: a call after --macro, its arguments are constants whatever the parameter is. */
static Value convert_argument(Mac *m, Compiler *c, const TArg *param, Expr *e, bool data, Pos p) {
    if (data) {
        Value v;
        const Type *t = ty_follow(m->mc, param->t);
        const bool may_name = t->k == TY_INST && t->i.d->flags & DF_ENUM_ABSTRACT;
        if (may_name || constant_value(m, plain_literal(c, e), &v))
            return convert_constant(m, c, param, e);
        if (e->k == E_IDENT)
            FAIL(c, "NAME_UNKNOWN", e->pos, "Unknown identifier : %s", e->name->s);
        FAIL(c, "MACRO_CONTEXT", e->pos, "Argument should be a constant");
    }
    if (is_expr_type(m->mc, param->t))
        return convert_syntax(m, c, param, e, p);
    if (is_function_literal(e) && ty_under(m->mc, param->t)->k == TY_FUN)
        return convert_function(m, c, param, e, p);
    return convert_constant(m, c, param, e);
}

typedef struct ArgumentTry {
    Mac *m;
    Compiler *c;
    const TArg *param;
    Expr *e;
    bool data;
    Pos p;
    Value r;
} ArgumentTry;

static void try_convert_argument(Compiler *mc, void *ud) {
    (void)mc;
    ArgumentTry *q = ud;
    q->r = convert_argument(q->m, q->c, q->param, q->e, q->data, q->p);
}

/* The values for the parameters of the macro function f, in the arena of c; *count of them.
 * Collection has to be off, nothing else refers to them.
 * this_e: the value in front of an extension call, it becomes the first argument.
 * data: see convert_argument().
 * An optional parameter is passed over when its argument fits a later one; an Array<Expr> or
 * Rest<Expr> at the end takes everything that is left. */
static Value *convert_arguments(Mac *m, Compiler *c, Field *f, ExprVec *args, TExpr *this_e,
                                bool data, int *count, Pos p) {
    Compiler *mc = m->mc;
    Type *type = ty_follow(mc, field_type(mc, f));
    const int n = type->fn.n;
    Value *v = arena_alloc(CA(c), sizeof *v * (size_t)(n + 1));
    ExprVec all = {0};
    if (this_e)
        VPUSH(CA(c), &all, typed_code(c, this_e));
    for (int i = 0; i < args->n; i++)
        VPUSH(CA(c), &all, args->v[i]);

    int next = 0; /* the first argument that is not used yet */
    for (int i = 0; i < n; i++) {
        const TArg *param = &type->fn.a[i];
        Type *t = ty_follow(mc, param->t);
        bool rest = t->k == TY_INST && same_type_path(t->i.d, "haxe.Rest");
        if (!data && i == n - 1 && t->k == TY_INST && (t->i.d == mc->d_array || rest) &&
            is_expr_type(mc, t->i.p[0])) {
            v[i] = arr(m);
            const TArg element = {NULL, false, t->i.p[0]};
            for (; next < all.n; next++)
                push(m, v[i], convert_argument(m, c, &element, all.v[next], data, p));
            break;
        }

        if (next < all.n) {
            const bool may_skip = param->opt && all.n - next < n - i;
            if (!may_skip) {
                v[i] = convert_argument(m, c, param, all.v[next++], data, p);
                continue;
            }
            ArgumentTry q = {m, c, param, all.v[next], data, p, NULLV};
            if (attempt(mc, try_convert_argument, &q)) {
                v[i] = q.r;
                next++;
                continue;
            }
        }
        const bool wants_syntax = !data && is_expr_type(mc, param->t);
        if (!param->opt)
            FAIL(c, "CALL_ARITY", p, "Not enough arguments, expected %s:%s",
                 param->name ? param->name->s : "",
                 wants_syntax ? "Dynamic" : ty_str(mc, param->t));
        if (wants_syntax)
            v[i] = convert_argument(m, c, param, mk_ident(c->k, "null", p), data, p);
        else
            v[i] = NULLV;
    }
    if (next < all.n)
        FAIL(c, "CALL_ARITY", all.v[next]->pos, "Too many arguments");
    *count = n;
    return v;
}

/* ---- calls ---- */

static void leave_macro(Mac *m, MacCtx *x, bool gc) {
    m->cur = x->up;
    m->depth--;
    m->vm->gc_off = gc;
}

/* Runs the macro function f of the macro side with the context x. Callers switch collection off
 * before they make the arguments and remember its state in their own `gc`.
 * Success: the context is still in place and collection is off, so that the caller can read the
 * result; then it calls leave_macro(m, x, gc). Failure: the context is popped here and the error
 * goes on to the caller's caller.
 * Only the outermost macro collects while it runs: around an inner one, C code of the compiler
 * holds values in its locals. */
static Value enter_macro(Mac *m, MacCtx *x, Field *f, Value *a, int n) {
    VM *vm = m->vm;
    if (m->depth > MAX_RUNNING)
        FAIL(x->c, "LIMIT", x->pos, "Too many nested macro calls");
    /* the module of the macro is complete before anything in it runs */
    if (f->owner && !(f->owner->flags & DF_STD)) {
        for (int i = 0; i < f->owner->mod->types.n; i++)
            ensure(m->mc, f->owner->mod->types.v[i], PH_FIELDS);
    }

    /* pushed before code_add(): what new modules set up may ask the compiler as well */
    m->depth++;
    x->up = m->cur;
    x->base = vm->nframes;
    m->cur = x;
    bool gc = vm->gc_off;
    ErrFrame fr;
    TRY_BEGIN(x->c, fr);
    if (mem_setjmp(fr.jb) != 0) {
        TRY_END(x->c, fr);
        leave_macro(m, x, gc);
        hx_rethrow(x->c->k);
    }
    Proto *p = code_add(m->mc, vm, f);
    Value r = NULLV;
    if (m->depth == 1)
        vm->gc_off = false;
    bool ok = p && vm_call_proto(vm, p, a, n, &r);
    vm->gc_off = true; /* r is no root */
    /* Formatting an uncaught value may itself call a macro reference's
     * toString. Keep the active context until the diagnostic is complete. */
    if (!ok)
        raise_exc(m, x->c, x->pos);
    TRY_END(x->c, fr);
    return r;
}

/* The argument of the fire* function of an event, NULLV for those that take none. */
static Value event_argument(Mac *m, Compiler *c, MacroEvent event, Atom *name) {
    switch (event) {
    case MACRO_AFTER_TYPING:
        return all_types(m, false, c->announced);
    case MACRO_GENERATE:
        return all_types(m, true, 0);
    case MACRO_TYPE_NOT_FOUND:
        return str_atom(m->vm, name);
    case MACRO_NULL_SAFETY: {
        Value errors = arr(m);
        for (int i = 0; i < c->ns_errors.n; i++) {
            const NsError *error = &c->ns_errors.v[i];
            push(m, errors,
                 obj(m, "msg", str(m, error->msg), "pos", mk_pos(m, error->p), (char *)NULL));
        }
        return errors;
    }
    case MACRO_AFTER_GENERATE:
    case MACRO_AFTER_INIT:
        break;
    }
    return NULLV;
}

/* Tells the listeners of one event. True only when a listener has provided the missing type `name`.
 * Collection stays off while the argument is built: nothing roots it before enter_macro() takes
 * it. */
bool macro_hook(Compiler *c, MacroEvent event, Atom *name) {
    if (c->is_macro || !macro_listens(c, event))
        return false;

    /* ORDER MACRO_EVENT */
    static const char *const fire_names[] = {
        [MACRO_AFTER_TYPING] = "fireTyped",
        [MACRO_GENERATE] = "fireGenerating",
        [MACRO_AFTER_GENERATE] = "fireGenerated",
        [MACRO_TYPE_NOT_FOUND] = "fireMissing",
        [MACRO_AFTER_INIT] = "fireInit",
        [MACRO_NULL_SAFETY] = "fireNullSafety",
    };
    Mac *m = mac_get(c);
    if (event == MACRO_GENERATE || event == MACRO_AFTER_GENERATE)
        m->typed = true;
    Decl *context = std_type(m->mc, "haxe.macro.Context");
    ensure(m->mc, context, PH_FIELDS);
    Field *fire = decl_static(m->mc, context, ATOM(m->mc, fire_names[event]));
    type_class(m->mc, context);

    bool gc = m->vm->gc_off;
    m->vm->gc_off = true;
    MacCtx x = {.c = c, .pos = {0}};
    MacCtx *outer = m->cur;
    m->cur = &x; /* values refer to the program while the argument is built */
    Value argument = event_argument(m, c, event, name);
    m->cur = outer;

    int nargs = event == MACRO_AFTER_GENERATE || event == MACRO_AFTER_INIT ? 0 : 1;
    Value answer = enter_macro(m, &x, fire, &argument, nargs);
    bool provided = event == MACRO_TYPE_NOT_FOUND && answer.t != V_NULL;
    if (provided)
        define_types(m, name, &answer, 1, (Pos){0}, NULL);
    leave_macro(m, &x, gc);
    return provided;
}

/* The twin of a declaration of the program: what the macro side made of the same source. Loads the
 * module there when it is new; NULL when the macro side does not have the declaration. */
static Decl *load_macro_twin(Mac *m, Decl *d, Pos p) {
    if (d->mod == NULL)
        return NULL;
    Module *mod = load_module(m->mc, d->mod->path, p, false);
    if (!mod)
        return NULL;
    if (d->flags & DF_MODULE_FIELDS)
        return mod->statics;
    for (int i = 0; i < mod->types.n; i++) {
        if (mod->types.v[i]->name == d->name)
            return mod->types.v[i];
    }
    return NULL;
}

/* Whether the macro side has a body for a function without one here: `#if macro` may hide it from
 * the program. */
bool macro_has_body(Compiler *c, Decl *d, const Field *f) {
    Mac *m = mac_get(c);
    Decl *twin = load_macro_twin(m, d, f->pos);
    if (!twin || !twin->ast)
        return false;
    for (int i = 0; i < twin->ast->fields.n; i++) {
        const FieldDecl *q = twin->ast->fields.v[i];
        if (q->name == f->name && q->kind == FD_FUN)
            return q->fn->body != NULL;
    }
    return false;
}

/* A module with macros has to be valid for the macro context even if nobody calls them. */
void macro_require(Compiler *c, Decl *d, Pos p) {
    Mac *m = mac_get(c);
    Decl *twin = load_macro_twin(m, d, p);
    if (!twin)
        return;
    for (int i = 0; i < twin->mod->types.n; i++) {
        Decl *q = twin->mod->types.v[i];
        if (q->k == D_CLASS || q->k == D_INTERFACE || q->k == D_ABSTRACT)
            type_class(m->mc, q);
    }
}

Expr *macro_expand(Compiler *c, Field *f, ExprVec *args, TExpr *this_e, WithType w, Pos p) {
    Mac *m = mac_get(c);
    Decl *d = load_macro_twin(m, f->owner, p);
    if (d)
        ensure(m->mc, d, PH_FIELDS);
    Field *g = d ? decl_static(m->mc, d, f->name) : NULL; /* the twin of f */
    if (!g)
        FAIL(c, "MACRO_CONTEXT", p, "%s.%s is not available to macros", f->owner->path->s,
             f->name->s);
    if (!g->ast->fn->body)
        FAIL(c, "MACRO_CONTEXT", p, "Macro function %s has no body", f->name->s);
    type_class(m->mc, d);

    bool gc = m->vm->gc_off;
    m->vm->gc_off = true;
    int n;
    Value *v = convert_arguments(m, c, g, args, this_e, false, &n, p);
    MacCtx x = {.c = c, .pos = p, .expected = w.k == W_TYPE ? w.t : NULL};
    Value r = enter_macro(m, &x, g, v, n);
    set_expected_result(m, "Expr", r);
    Expr *e = un_expr(m, r, p);
    m->want = NULL;
    leave_macro(m, &x, gc);
    return e;
}

/* The answer is typed in place of the call, which may expand further macros. */
TExpr *macro_call(Compiler *c, Field *f, ExprVec *args, TExpr *this_e, WithType w, Pos p) {
    if (++c->macro_depth > 200)
        FAIL(c, "LIMIT", p, "Too many nested macro calls");
    if (c->mac)
        before_typing(c->mac);
    TExpr *r = type_expr(c, macro_expand(c, f, args, this_e, w, p), w);
    c->macro_depth--;
    return r;
}

/* ---- build macros ---- */

enum { MAX_CALL_PATH = 34 };

/* The names of a.b.c(...), the last one first: parts[0] is the function. */
static int split_call_path(Compiler *c, Expr *call, const MacCtx *x, Pos at, Expr **parts) {
    int n = 0;
    for (Expr *q = call->a;; q = q->a) {
        if ((q->k != E_FIELD && q->k != E_IDENT) || n == MAX_CALL_PATH) {
            if (x->build)
                FAIL(c, "MACRO_CONTEXT", q->pos, "Build call parameter must be a class path");
            FAIL(c, "MACRO_CONTEXT", at, "Invalid macro call");
        }
        parts[n++] = q;
        if (q->k == E_IDENT)
            return n;
    }
}

/* Joins the parts from the first name down to parts[last]. */
static Atom *join_parts(Compiler *mc, Expr *const *parts, int n, int last) {
    Atom *path = ATOM(mc, "");
    for (int i = n - 1; i >= last; i--)
        path = atom_join(mc, path, ".", parts[i]->name);
    return path;
}

/* A function named alone, for @:genericBuild: a static function of the class around the use or one
 * that is imported there. @:build never sees one. */
static Field *find_visible_static(Compiler *c, const MacCtx *x, Atom *name) {
    if (!x->used || !c->sc)
        return NULL;
    Decl *own = c->sc->cls;
    if (own && !own->busy)
        ensure(c, own, PH_FIELDS);
    Field *f = own ? decl_static(c, own, name) : NULL;
    Module *block = scope_imports(c->sc);
    for (int i = block ? block->imports.n - 1 : -1; !f && i >= 0; i--) {
        Import *im = &block->imports.v[i];
        Decl *host = im->host && im->name == name ? im->host : im->all;
        if (!host || host->k == D_ENUM)
            continue;
        ensure(c, host, PH_FIELDS);
        f = decl_static(c, host, host == im->all ? name : im->field);
    }
    return f;
}

/* The class of a whole path, no matter what is imported: pack.Module or pack.Module.Type. A module
 * path may also stand for its module-level functions. */
static Decl *load_call_host(Mac *m, Compiler *c, Expr *const *parts, int n, Pos at) {
    Compiler *mc = m->mc;
    Atom *whole = join_parts(mc, parts, n, 1), *name = parts[1]->name;
    bool sub = n > 2 && !lower_ident(parts[2]->name->s);
    Atom *path = sub ? join_parts(mc, parts, n, 2) : whole;
    /* the program may know it as a type of another module */
    for (int i = 0; i < c->decls.n; i++) {
        const Decl *d = c->decls.v[i];
        if (d->k != D_PARAM && d->mod && !(d->flags & DF_MODULE_FIELDS) &&
            !strcmp(d->path->s, path->s)) {
            path = ATOM(mc, d->mod->path->s);
            break;
        }
    }
    Module *mod = load_module(mc, path, at, false);
    if (!mod)
        FAIL(c, "TYPE_NOT_FOUND", at, "Type not found : %s", path->s);

    if (!sub && path == whole && mod->statics) {
        ensure(mc, mod->statics, PH_FIELDS);
        if (decl_static(mc, mod->statics, parts[0]->name))
            return mod->statics;
    }
    Decl *d = find_module_type(mod, name);
    if (!d || d->flags & DF_PRIVATE)
        FAIL(c, "TYPE_NOT_FOUND", at, "Module %s does not define type %s", mod->path->s, name->s);
    if (d->k != D_CLASS && d->k != D_INTERFACE)
        FAIL(c, "MACRO_CONTEXT", at, "Macro should be called on a class");
    return d;
}

/* Runs "pack.Type.method(args)" written in metadata or after --macro. Like enter_macro(), it leaves
 * the context x in place when it succeeds. */
static Value build_call(Mac *m, Compiler *c, Expr *e, MacCtx *x, Pos at) {
    Compiler *mc = m->mc;
    if (e->k != E_CALL)
        FAIL(c, "MACRO_CONTEXT", at, "Invalid build parameters");
    Expr *parts[MAX_CALL_PATH];
    int n = split_call_path(c, e, x, at, parts);

    Atom *whole;
    Decl *host;
    if (n == 1) {
        Field *visible = find_visible_static(c, x, e->a->name);
        if (!visible || !visible->owner)
            FAIL(c, "MACRO_CONTEXT", at, x->used ? "Invalid macro call" : "Invalid macro path");
        whole = ATOM(mc, visible->owner->path->s);
        host = load_macro_twin(m, visible->owner, at);
    } else {
        whole = join_parts(mc, parts, n, 1);
        host = load_call_host(m, c, parts, n, at);
    }
    if (!host)
        FAIL(c, "MACRO_CONTEXT", at, "Invalid macro path");
    if (host->mod)
        module_want(mc, host->mod);
    ensure(mc, host, PH_FIELDS);
    Field *f = decl_static(mc, host, parts[0]->name);
    if (!f || f->kind != F_METHOD)
        FAIL(c, "FIELD_NOT_FOUND", at, "Method %s not found on class %s", parts[0]->name->s,
             whole->s);

    /* what is not announced as fields is refused before anything runs */
    Type *ret = ty_follow(mc, field_type(mc, f))->fn.ret;
    Type *field = ty_inst(mc, macro_decl(mc, "haxe.macro.Expr", "Field"), NULL);
    Type *fields = ty_inst1(mc, mc->d_array, field);
    if (x->build && !is_void(mc, ret) && !ty_unify(mc, ret, fields))
        unify_fail(mc, ret, fields, f->pos);
    int nargs;
    const bool after_macro = !x->build && !x->used;
    Value *v = convert_arguments(m, c, f, &e->args, NULL, after_macro, &nargs, at);
    return enter_macro(m, x, f, v, nargs);
}

static bool has_written_constructor(Compiler *c, const TypeDecl *t) {
    for (int i = 0; i < t->fields.n; i++) {
        if (t->fields.v[i]->name == ATOM(c, "new"))
            return true;
    }
    return false;
}

/* The declaration of d with the fields that a build macro has answered. The old syntax tree stays
 * as it is. */
static TypeDecl *built_decl(Mac *m, Compiler *c, Decl *d, Value answer, Pos p) {
    set_expected_result(m, "Array<Field>", answer);
    if (!is_obj(answer, O_ARR))
        un_field(m, NULLV, p); /* fails and tells what was expected */
    TypeDecl *t = ANEW(CA(c), TypeDecl);
    *t = *d->ast;
    memset(&t->fields, 0, sizeof t->fields);
    memset(&t->ctors, 0, sizeof t->ctors);
    Arr *l = AS(Arr, answer);
    for (int i = 0; i < l->n; i++) {
        FieldDecl *f = un_field(m, l->v[i], p);
        if (d->k == D_ABSTRACT && f->kind == FD_FUN && !(f->flags & AC_STATIC) &&
            f->name == ATOM(c, "_new") && has_written_constructor(c, d->ast))
            restore_constructor(c, f);
        if (d->k == D_ENUM)
            VPUSH(CA(c), &t->ctors, ctor_from_field(m, f));
        else
            VPUSH(CA(c), &t->fields, f);
    }
    m->want = NULL;
    return t;
}

/* One @:build(call). The macro sees the module of the declaration, but no function and no local
 * variables of the code whose typing led here. An answer of null changes nothing. */
static void run_build(Compiler *c, Decl *d, Meta *b, Scope *s) {
    if (b->params.n != 1 || b->params.v[0]->k != E_CALL)
        FAIL(c, "MACRO_CONTEXT", b->pos, "Invalid build parameters");
    if (c->is_macro)
        FAIL(c, "MACRO_CONTEXT", b->pos,
             "You cannot use @:build inside a macro : "
             "make sure that your type is not used in macro");
    Mac *m = mac_get(c);
    bool gc = m->vm->gc_off;
    m->vm->gc_off = true;
    Scope *sc = c->sc;
    FnCtx *fn = c->fn;
    Local *locals = c->locals;
    c->sc = s;
    c->fn = NULL;
    c->locals = NULL;

    MacCtx x = {.c = c, .pos = b->pos, .build = d};
    Value answer = build_call(m, c, b->params.v[0], &x, b->pos);
    if (answer.t != V_NULL) {
        TypeDecl *built = built_decl(m, c, d, answer, b->pos);
        if (!d->written)
            d->written = d->ast;
        d->ast = built;
    }

    leave_macro(m, &x, gc);
    c->sc = sc;
    c->fn = fn;
    c->locals = locals;
}

/* haxe.macro.Compiler.name, for a call without a path. */
static Expr *compiler_function(Compiler *c, Atom *name, Pos p) {
    static const char *const home[] = {"haxe", "macro", "Compiler"};
    Expr *path = NULL;
    for (size_t i = 0; i < sizeof home / sizeof *home; i++) {
        Expr *step = mk_expr(c->k, path ? E_FIELD : E_IDENT, p);
        step->name = ATOM(c, home[i]);
        step->a = path;
        path = step;
    }
    Expr *function = mk_expr(c->k, E_FIELD, p);
    function->name = name;
    function->a = path;
    return function;
}

/* A call named on the command line; plain names belong to haxe.macro.Compiler. */
void macro_init(Compiler *c, const char *call) {
    const size_t len = strlen(call);
    SrcFile *f = src_new(CA(c), "--macro", arena_strndup(CA(c), call, len), len);
    Pos p = {f, 0, 0};
    Expr *e = parse_expr_string(c->k, f, c->defs, 0, false);
    if (e->k != E_CALL || (e->a->k != E_IDENT && e->a->k != E_FIELD))
        FAIL(c, "MACRO_CONTEXT", p, "Invalid macro call");
    Mac *m = mac_get(c);
    if (e->a->k == E_IDENT)
        e->a = compiler_function(c, e->a->name, p);

    bool gc = m->vm->gc_off;
    m->vm->gc_off = true;
    MacCtx x = {.c = c, .pos = p};
    build_call(m, c, e, &x, e->a->pos);
    leave_macro(m, &x, gc);
}

/* @:autoBuild of a parent applies to every descendant: each one becomes a @:build of this
 * declaration, followed by the @:autoBuild itself for the next generation. They are appended at
 * *end, which moves on to the new end. */
static void inherit_auto_build(Compiler *c, Type *up, Pos at, Meta ***end) {
    bool in_order = define_get(c->defs, ATOM(c, "haxe_next")) != NULL;
    Meta *first = NULL, **last = NULL;
    Type *t = ty_follow(c, up);
    if (t->k != TY_INST || makes_generic_copy(c, t))
        return; /* the copy made of a @:generic parent has no metadata */
    for (Meta *q = t->i.d->meta; q; q = q->next) {
        if (strcmp(q->name->s, ":autoBuild"))
            continue;
        Meta *build = ANEW(CA(c), Meta), *again = ANEW(CA(c), Meta);
        *build = *again = *q;
        build->name = ATOM(c, ":build");
        build->pos = at;
        build->next = again;
        if (in_order) {
            again->next = NULL;
            **end = build;
            *end = &again->next;
        } else { /* the last one goes first */
            again->next = first;
            if (!first)
                last = &again->next;
            first = build;
        }
    }
    if (first) {
        **end = first;
        *end = last;
    }
}

void macro_build(Compiler *c, Decl *d, Scope *s) {
    if (d->flags & (DF_MACRO_BUILT | DF_STD))
        return;
    d->flags |= DF_MACRO_BUILT;

    /* What comes from above runs first, the parent written last at the front. The interfaces are
     * visited from the last one on; the super class joins in where it stands between them. */
    Type *super = d->super && (d->k == D_CLASS || d->k == D_INTERFACE) ? d->super : NULL;
    int super_at = super && d->ast && d->ast->extends.n ? d->ast->extends.v[0]->pos.lo : -1;
    Meta *own = d->meta, *inherited = NULL, **end = &inherited;
    for (int i = d->impl.n - 1; i >= 0; i--) {
        if (super && d->ast && i < d->ast->implements.n &&
            super_at > d->ast->implements.v[i]->pos.lo) {
            inherit_auto_build(c, super, d->pos, &end);
            super = NULL;
        }
        inherit_auto_build(c, d->impl.v[i], d->pos, &end);
    }
    if (super)
        inherit_auto_build(c, super, d->pos, &end);
    *end = own;
    d->meta = inherited;

    /* builds may edit the metadata they come from */
    VEC(Meta *) todo = {0};
    for (Meta *q = d->meta; q; q = q->next) {
        if (!strcmp(q->name->s, ":build"))
            VPUSH(CA(c), &todo, q);
    }
    for (int i = 0; i < todo.n; i++)
        run_build(c, d, todo.v[i], s);
}

/* Both forms of type macro may return Type, ComplexType or null for an unknown type. */
static Type *run_type_macro(Compiler *c, Expr *call, MacCtx *x, Scope *s) {
    Mac *m = mac_get(c);
    bool gc = m->vm->gc_off;
    m->vm->gc_off = true;
    Scope *sc = c->sc;
    c->sc = s;

    Value answer = build_call(m, c, call, x, x->pos);
    Type *r;
    if (answer.t == V_NULL)
        r = ty_mono(c);
    else if (is_obj(answer, O_ENUM) &&
             !strcmp(AS(EnumV, answer)->c->en->name->s, "haxe.macro.Type"))
        r = un_type(m, answer);
    else
        r = load_ctype(c, s, un_ctype(m, answer, x->pos));
    leave_macro(m, x, gc);
    c->sc = sc;
    return r;
}

/* MacroType<[Builder.make(...)]> uses the scope of the call. */
Type *macro_type_call(Compiler *c, Decl *d, Expr *arg, Scope *s, Pos p) {
    if (!arg || arg->k != E_ARRAYDECL || arg->args.n != 1 || arg->args.v[0]->k != E_CALL)
        FAIL(c, "MACRO_CONTEXT", p, "MacroType requires a single expression call parameter");
    MacCtx x = {.c = c, .pos = p, .used = d, .nrest = -1, .args = c->new_args};
    return run_type_macro(c, arg->args.v[0], &x, s);
}

Type *macro_generic(Compiler *c, Decl *d, Type *t, Type **rest, int nrest, Scope *s, Pos p) {
    Meta *b = meta_find(d->meta, ":genericBuild");
    if (!b)
        FAIL(c, "MACRO_CONTEXT", p, "%s is missing @:genericBuild meta. Was it removed by a macro?",
             d->name->s);
    if (b->params.n != 1 || b->params.v[0]->k != E_CALL)
        FAIL(c, "MACRO_CONTEXT", p, "genericBuild requires a single expression call parameter");
    MacCtx x = {
        .c = c,
        .pos = p,
        .used = d,
        .local = t,
        .rest = rest,
        .nrest = nrest,
        .args = c->new_args,
    };
    return run_type_macro(c, b->params.v[0], &x, s);
}
