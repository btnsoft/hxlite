/* Values produced by macros back into syntax trees, the inverse of macro.c.
 *
 * Everything is checked: scripts may build anything. A value of the wrong form ends in reject(),
 * which leaves by FAIL, so the need_* helpers always return something usable. The trees go to the
 * arena of the compiler that asked (AR). Optional parts are read leniently: a missing list counts
 * as empty, a missing flag as false.
 *
 * Sections: checks and accessors, types and metadata, declarations, expressions. */
#include "macro.h"
#include "lexer.h"

#include <stdio.h>
#include <stdlib.h>

/* ---- checks and accessors ---- */

/* The arena of the compiler that asked for the macro. */
#define AR(m) CA((m)->cur->c)
/* Argument i of the constructor in the local variable `v`, whose kind need_ctor() has checked. */
#define A(i) (AS(EnumV, v)->a[i])

/* What a macro answered is quoted as a whole; an argument of a service is just refused.
 * `what` tells the reader of the source which part was expected, users never see it. */
static _Noreturn void reject(Mac *m, Pos p, const char *what) {
    (void)what;
    const char *want = m->want;
    m->want = NULL;
    if (!want)
        FAIL(m->cur->c, "THROW", p, "Invalid expression");

    Str *text;
    FAIL(m->cur->c, "MACRO_CONTEXT", m->cur->pos, "Expected %s but got %s", want,
         to_str(m->vm, m->whole, &text) ? text->s : "?");
}

Value fget(Mac *m, Value o, const char *name) {
    if (o.t != V_OBJ)
        return NULLV;
    Atom *key = ATOM(m->mc, name);
    if (o.u.o->kind == O_ANON) {
        Value *slot = anon_get(AS(AnonO, o), key);
        return slot ? *slot : NULLV;
    }
    Value field;
    if (o.u.o->kind == O_INST && vm_get_field(m->vm, o, key, &field))
        return field;
    return NULLV;
}

static Atom *need_str(Mac *m, Value v, Pos p, const char *what) {
    if (!is_obj(v, O_STR))
        reject(m, p, what);
    return str_to_atom(m->vm, AS(Str, v));
}

static Atom *string_or_null(Mac *m, Value v) {
    return is_obj(v, O_STR) ? str_to_atom(m->vm, AS(Str, v)) : NULL;
}

static bool is_true(Value v) {
    return v.t == V_BOOL && v.u.i;
}

static bool need_flag(Mac *m, Value v, Pos p) {
    if (v.t != V_BOOL)
        reject(m, p, "flag");
    return v.u.i;
}

/* 0 for anything that is no array. */
static int array_len(Value v) {
    return is_obj(v, O_ARR) ? AS(Arr, v)->n : 0;
}

/* The length of a value that has to be an array. */
static int need_array(Mac *m, Value v, Pos p) {
    if (!is_obj(v, O_ARR))
        reject(m, p, "list");
    return array_len(v);
}

static Value array_item(Value v, int i) {
    return AS(Arr, v)->v[i];
}

static Ctor *need_ctor(Mac *m, Value v, Pos p, const char *what) {
    if (!is_obj(v, O_ENUM))
        reject(m, p, what);
    return AS(EnumV, v)->c;
}

static bool is_ctor(Ctor *c, const char *n) {
    return !strcmp(c->name->s, n);
}

/* Whether an optional enum value is there and made by the constructor `name`. */
static bool has_ctor(Value v, const char *name) {
    return is_obj(v, O_ENUM) && is_ctor(AS(EnumV, v)->c, name);
}

Pos un_pos(Value v, Pos p) {
    if (!is_obj(v, O_HANDLE) || AS(Handle, v)->tag != H_POS)
        return p;
    Handle *h = AS(Handle, v);
    return (Pos){h->p, h->lo, h->hi};
}

static Pos need_pos(Mac *m, Value v, Pos p) {
    if (!is_obj(v, O_HANDLE) || AS(Handle, v)->tag != H_POS)
        reject(m, p, "position");
    return un_pos(v, p);
}

static bool is_name_start(char c) {
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* Names built by scripts obey the same rules as written ones.
 * kind: what is named, for the error text; only a "field" may be called "new". */
static Atom *need_name(Mac *m, Value v, Pos p, const char *kind) {
    Atom *a = need_str(m, v, p, "name");
    bool ok = a->len && is_name_start(a->s[0]);
    for (uint32_t i = 1; ok && i < a->len; i++) {
        char c = a->s[i];
        ok = is_name_start(c) || (c >= '0' && c <= '9');
    }
    if (a->len > 1 && a->s[0] == '`')
        ok = true; /* compiler temporaries */

    if (ok && a->kw && strcmp(a->s, "new"))
        ok = false;
    if (!strcmp(a->s, "this") || !strcmp(a->s, "null") || !strcmp(a->s, "true") ||
        !strcmp(a->s, "false") || !strcmp(a->s, "super"))
        ok = false;
    if (!strcmp(a->s, "new") && strcmp(kind, "field"))
        ok = false;
    if (!ok)
        FAIL(m->cur->c, "PARSE_IDENTIFIER", p, "\"%s\" is not a valid %s name.", a->s, kind);
    return a;
}

static Expr *new_expr(Mac *m, EKind k, Pos p) {
    return mk_expr(m->cur->c->k, k, p);
}

static Expr *expr_or_null(Mac *m, Value v, Pos p) {
    return v.t == V_NULL ? NULL : un_expr(m, v, p);
}

/* ---- types and metadata ---- */

static CType *need_ctype(Mac *m, Value v, Pos p) {
    if (v.t == V_NULL)
        reject(m, p, "type");
    return un_ctype(m, v, p);
}

TypePath *un_tpath(Mac *m, Value v, Pos p) {
    if (v.t != V_OBJ)
        reject(m, p, "type path");
    TypePath *path = ANEW(AR(m), TypePath);
    Value pack = fget(m, v, "pack"), params = fget(m, v, "params");
    path->pos = p = un_pos(fget(m, v, "pos"), p);
    for (int i = 0; i < need_array(m, pack, p); i++)
        VPUSH(AR(m), &path->pack, need_str(m, array_item(pack, i), p, "package"));
    path->name = need_str(m, fget(m, v, "name"), p, "type name");
    path->sub = string_or_null(m, fget(m, v, "sub"));

    for (int i = 0; i < array_len(params); i++) {
        Value param = array_item(params, i);
        Ctor *k = need_ctor(m, param, p, "type parameter");
        TypeArg arg = {0};
        if (is_ctor(k, "TPType"))
            arg.t = need_ctype(m, AS(EnumV, param)->a[0], p);
        else
            arg.e = un_expr(m, AS(EnumV, param)->a[0], p);
        VPUSH(AR(m), &path->params, arg);
    }
    return path;
}

/* Appends every item of a list to the arguments of a function or intersection type. */
static void un_ctype_args(Mac *m, Value list, CType *t, Pos p) {
    for (int i = 0; i < need_array(m, list, p); i++)
        VPUSH(AR(m), &t->args, need_ctype(m, array_item(list, i), p));
}

CType *un_ctype(Mac *m, Value v, Pos p) {
    if (v.t == V_NULL)
        return NULL;
    CType *t = ANEW(AR(m), CType);
    t->pos = p;
    Ctor *k = need_ctor(m, v, p, "type");
    if (is_ctor(k, "TPath")) {
        t->k = CT_PATH;
        t->path = *un_tpath(m, A(0), p);
        t->pos = t->path.pos;
    } else if (is_ctor(k, "TFunction")) {
        t->k = CT_FUN;
        un_ctype_args(m, A(0), t, p);
        t->ret = need_ctype(m, A(1), p);
    } else if (is_ctor(k, "TAnonymous") || is_ctor(k, "TExtend")) {
        bool extends = is_ctor(k, "TExtend");
        t->k = extends ? CT_EXTEND : CT_ANON;
        if (extends) {
            for (int i = 0; i < need_array(m, A(0), p); i++)
                VPUSH(AR(m), &t->ext, un_tpath(m, array_item(A(0), i), p));
        }
        Value fields = A(extends ? 1 : 0);
        for (int i = 0; i < need_array(m, fields, p); i++)
            VPUSH(AR(m), &t->fields, un_field(m, array_item(fields, i), p));
    } else if (is_ctor(k, "TParent")) {
        t->k = CT_PARENT;
        t->ret = need_ctype(m, A(0), p);
    } else if (is_ctor(k, "TOptional")) {
        t->k = CT_OPTIONAL;
        t->ret = need_ctype(m, A(0), p);
    } else if (is_ctor(k, "TNamed")) {
        t->k = CT_NAMED;
        t->name = need_str(m, A(0), p, "argument name");
        t->ret = need_ctype(m, A(1), p);
    } else if (is_ctor(k, "TIntersection")) {
        t->k = CT_INTER;
        un_ctype_args(m, A(0), t, p);
    } else {
        reject(m, p, "type");
    }
    return t;
}

Meta *un_metas(Mac *m, Value v, Pos p) {
    Meta *first = NULL, **end = &first;
    for (int i = 0; i < array_len(v); i++) {
        Value entry = array_item(v, i);
        Meta *meta = ANEW(AR(m), Meta);
        meta->name = need_str(m, fget(m, entry, "name"), p, "metadata name");
        meta->pos = need_pos(m, fget(m, entry, "pos"), p);
        Value params = fget(m, entry, "params");
        for (int k = 0; k < array_len(params); k++)
            VPUSH(AR(m), &meta->params, un_expr(m, array_item(params, k), p));
        *end = meta;
        end = &meta->next;
    }
    return first;
}

static void un_type_params(Mac *m, Value v, TPDecls *out, Pos p) {
    for (int i = 0; i < array_len(v); i++) {
        Value param = array_item(v, i), bounds = fget(m, param, "constraints");
        TypeParamDecl d = {.name = need_str(m, fget(m, param, "name"), p, "type parameter"),
                           .pos = p,
                           .meta = un_metas(m, fget(m, param, "meta"), p)};
        for (int k = 0; k < array_len(bounds); k++) {
            CType *bound = need_ctype(m, array_item(bounds, k), p);
            add_type_bound(AR(m), &d, bound, array_len(bounds) == 1);
        }
        d.def = un_ctype(m, fget(m, param, "defaultType"), p);
        VPUSH(AR(m), out, d);
    }
}

/* ---- declarations ---- */

static TypeDecl *un_import(Mac *m, Value entry, Pos p) {
    Value path = fget(m, entry, "path"), mode = fget(m, entry, "mode");
    int n = need_array(m, path, p);
    if (!n)
        reject(m, p, "import path");
    TypeDecl *d = ANEW(AR(m), TypeDecl);
    d->k = TD_IMPORT;
    d->pos = p;
    for (int i = 0; i < n; i++) {
        Value part = array_item(path, i);
        PathPart q = {need_str(m, fget(m, part, "name"), p, "import name"),
                      need_pos(m, fget(m, part, "pos"), p)};
        VPUSH(AR(m), &d->import, q);
    }

    Ctor *k = need_ctor(m, mode, p, "import mode");
    if (is_ctor(k, "IAsName") && AS(EnumV, mode)->n == 1) {
        d->alias = need_str(m, AS(EnumV, mode)->a[0], p, "import alias");
        d->alias_pos = p;
    } else if (is_ctor(k, "IAll")) {
        d->import_all = true;
    } else if (!is_ctor(k, "INormal")) {
        reject(m, p, "import mode");
    }
    return d;
}

static TypeDecl *un_using(Mac *m, Value v, Pos p) {
    TypePath *path = un_tpath(m, v, p);
    TypeDecl *d = ANEW(AR(m), TypeDecl);
    d->k = TD_USING;
    d->pos = p;
    for (int i = 0; i < path->pack.n; i++)
        VPUSH(AR(m), &d->import, ((PathPart){path->pack.v[i], path->pos}));
    VPUSH(AR(m), &d->import, ((PathPart){path->name, path->pos}));
    if (path->sub)
        VPUSH(AR(m), &d->import, ((PathPart){path->sub, path->pos}));
    return d;
}

/* The module loader resolves these declarations just like a source file's imports. */
void un_module_scope(Mac *m, ModuleDecl *md, Value imports, Value usings, Pos p) {
    int count = imports.t == V_NULL ? 0 : need_array(m, imports, p);
    for (int i = 0; i < count; i++)
        VPUSH(AR(m), &md->decls, un_import(m, array_item(imports, i), p));

    count = usings.t == V_NULL ? 0 : need_array(m, usings, p);
    for (int i = 0; i < count; i++)
        VPUSH(AR(m), &md->decls, un_using(m, array_item(usings, i), p));
}

static Func *un_func(Mac *m, Value v, Pos p) {
    if (v.t != V_OBJ)
        reject(m, p, "function");
    Func *f = ANEW(AR(m), Func);
    Value args = fget(m, v, "args");
    for (int i = 0; i < need_array(m, args, p); i++) {
        Value arg = array_item(args, i);
        FunArg a = {.name = need_name(m, fget(m, arg, "name"), p, "function argument"),
                    .pos = p,
                    .opt = is_true(fget(m, arg, "opt")),
                    .type = un_ctype(m, fget(m, arg, "type"), p),
                    .value = expr_or_null(m, fget(m, arg, "value"), p),
                    .meta = un_metas(m, fget(m, arg, "meta"), p)};
        VPUSH(AR(m), &f->args, a);
    }
    f->ret = un_ctype(m, fget(m, v, "ret"), p);
    f->body = expr_or_null(m, fget(m, v, "expr"), p);
    un_type_params(m, fget(m, v, "params"), &f->params, p);
    return f;
}

/* ORDER ACCESS: the same pairs the other way round are in macro.c. */
static const struct {
    const char *name;
    int flag;           /* AC_* */
} access_names[] = {
    {"APublic", AC_PUBLIC},
    {"APrivate", AC_PRIVATE},
    {"AStatic", AC_STATIC},
    {"AOverride", AC_OVERRIDE},
    {"ADynamic", AC_DYNAMIC},
    {"AInline", AC_INLINE},
    {"AMacro", AC_MACRO},
    {"AFinal", AC_FINAL},
    {"AExtern", AC_EXTERN},
    {"AAbstract", AC_ABSTRACT},
    {"AOverload", AC_OVERLOAD},
};

static void un_access(Mac *m, Value list, FieldDecl *f, Pos p) {
    for (int i = 0; i < array_len(list); i++) {
        Ctor *k = need_ctor(m, array_item(list, i), p, "access modifier");
        for (size_t j = 0; j < sizeof access_names / sizeof *access_names; j++) {
            if (!is_ctor(k, access_names[j].name))
                continue;
            Access a = {access_names[j].flag, p};
            f->flags |= a.k;
            VPUSH(AR(m), &f->access, a);
        }
    }
}

/* FieldType: what kind of field it is, with its type and initial value or its function. */
static void un_field_kind(Mac *m, Value v, FieldDecl *f, Pos p) {
    Ctor *k = need_ctor(m, v, p, "field kind");
    if (is_ctor(k, "FFun")) {
        f->kind = FD_FUN;
        f->fn = un_func(m, A(0), p);
    } else if (is_ctor(k, "FVar")) {
        f->kind = FD_VAR;
        f->type = un_ctype(m, A(0), p);
        f->init = expr_or_null(m, A(1), p);
    } else {
        f->kind = FD_PROP;
        f->get = need_str(m, A(0), p, "accessor");
        f->set = need_str(m, A(1), p, "accessor");
        f->gpos = f->spos = p;
        f->type = un_ctype(m, A(2), p);
        f->init = expr_or_null(m, A(3), p);
    }
}

FieldDecl *un_field(Mac *m, Value v, Pos p) {
    if (v.t != V_OBJ)
        reject(m, p, "field");
    FieldDecl *f = ANEW(AR(m), FieldDecl);
    f->pos = f->npos = need_pos(m, fget(m, v, "pos"), p);
    f->name = need_name(m, fget(m, v, "name"), f->pos, "field");
    f->doc = string_or_null(m, fget(m, v, "doc"));
    f->meta = un_metas(m, fget(m, v, "meta"), f->pos);
    un_access(m, fget(m, v, "access"), f, f->pos);
    un_field_kind(m, fget(m, v, "kind"), f, f->pos);
    return f;
}

EnumCtorDecl *ctor_from_field(Mac *m, const FieldDecl *f) {
    EnumCtorDecl *e = ANEW(AR(m), EnumCtorDecl);
    e->name = f->name;
    e->pos = e->npos = f->pos;
    e->meta = f->meta;
    e->doc = f->doc;
    if (f->kind != FD_FUN) {
        e->ret = f->type;
        return e;
    }
    e->params = f->fn->params;
    for (int i = 0; i < f->fn->args.n; i++)
        VPUSH(AR(m), &e->args, f->fn->args.v[i]);
    e->ret = f->fn->ret;
    return e;
}

/* TDAbstract(underlying, flags, from, to). Casts come from the flags as well as from the lists. */
static void un_abstract(Mac *m, Value v, TypeDecl *d, Pos p) {
    d->k = TD_ABSTRACT;
    d->type = un_ctype(m, A(0), p);
    for (int i = 0; i < array_len(A(1)); i++) {
        Value flag = array_item(A(1), i);
        Ctor *k = need_ctor(m, flag, p, "abstract flag");
        if (is_ctor(k, "AbEnum"))
            d->flags |= AC_ENUM;
        else if (is_ctor(k, "AbFrom"))
            VPUSH(AR(m), &d->from, un_ctype(m, AS(EnumV, flag)->a[0], p));
        else
            VPUSH(AR(m), &d->to, un_ctype(m, AS(EnumV, flag)->a[0], p));
    }
    for (int i = 0; i < array_len(A(2)); i++)
        VPUSH(AR(m), &d->from, un_ctype(m, array_item(A(2), i), p));
    for (int i = 0; i < array_len(A(3)); i++)
        VPUSH(AR(m), &d->to, un_ctype(m, array_item(A(3), i), p));
}

/* TDClass(superClass, interfaces, isInterface, isFinal, isAbstract). An interface extends all of
 * them, a class extends the first and implements the others. */
static void un_class(Mac *m, Value v, TypeDecl *d, Pos p) {
    bool is_interface = is_true(A(2));
    d->k = is_interface ? TD_INTERFACE : TD_CLASS;
    if (A(0).t != V_NULL)
        VPUSH(AR(m), &d->extends, un_tpath(m, A(0), p));
    for (int i = 0; i < array_len(A(1)); i++) {
        TypePath *path = un_tpath(m, array_item(A(1), i), p);
        if (is_interface)
            VPUSH(AR(m), &d->extends, path);
        else
            VPUSH(AR(m), &d->implements, path);
    }
    if (is_true(A(3)))
        d->flags |= AC_FINAL;
    if (is_true(A(4)))
        d->flags |= AC_ABSTRACT;
}

/* A TypeDefinition. The package goes to *pack when asked for: it belongs to the module. */
TypeDecl *un_typedef(Mac *m, Value v, Pos p, Atom **pack) {
    if (v.t != V_OBJ)
        reject(m, p, "type definition");
    Compiler *c = m->cur->c;
    TypeDecl *d = ANEW(AR(m), TypeDecl);
    d->pos = d->npos = p = need_pos(m, fget(m, v, "pos"), p);
    d->name = need_str(m, fget(m, v, "name"), p, "type name");
    d->doc = string_or_null(m, fget(m, v, "doc"));
    d->meta = un_metas(m, fget(m, v, "meta"), p);
    un_type_params(m, fget(m, v, "params"), &d->params, p);
    if (is_true(fget(m, v, "isExtern")))
        d->flags |= AC_EXTERN;

    Atom *path = ATOM(c, "");
    Value parts = fget(m, v, "pack"), fields = fget(m, v, "fields");
    for (int i = 0; i < need_array(m, parts, p); i++)
        path = atom_join(c, path, ".", need_str(m, array_item(parts, i), p, "package"));
    if (pack)
        *pack = path;

    v = fget(m, v, "kind"); /* A(i) speaks about the kind from here on */
    Ctor *k = need_ctor(m, v, p, "type definition kind");
    if (is_ctor(k, "TDEnum")) {
        d->k = TD_ENUM;
        for (int i = 0; i < need_array(m, fields, p); i++) {
            const FieldDecl *f = un_field(m, array_item(fields, i), p);
            VPUSH(AR(m), &d->ctors, ctor_from_field(m, f));
        }
        return d;
    }
    if (is_ctor(k, "TDField")) { /* TDField(kind, access): a field of the module itself */
        FieldDecl *f = ANEW(AR(m), FieldDecl);
        f->name = d->name;
        f->pos = f->npos = p;
        f->meta = d->meta;
        un_access(m, A(1), f, p);
        un_field_kind(m, A(0), f, p);
        d->k = TD_FIELD;
        VPUSH(AR(m), &d->fields, f);
        return d;
    }
    if (is_ctor(k, "TDAlias")) {
        d->k = TD_TYPEDEF;
        d->type = need_ctype(m, A(0), p);
        return d;
    }
    if (is_ctor(k, "TDStructure")) {
        d->k = TD_TYPEDEF;
        d->type = ANEW(AR(m), CType);
        d->type->k = CT_ANON;
        d->type->pos = p;
        for (int i = 0; i < need_array(m, fields, p); i++)
            VPUSH(AR(m), &d->type->fields, un_field(m, array_item(fields, i), p));
        return d;
    }

    for (int i = 0; i < need_array(m, fields, p); i++)
        VPUSH(AR(m), &d->fields, un_field(m, array_item(fields, i), p));
    if (is_ctor(k, "TDAbstract"))
        un_abstract(m, v, d, p);
    else
        un_class(m, v, d, p);
    return d;
}

/* ---- expressions ---- */

/* ORDER OPERATOR: names of the operators (OP_* in lexer.h) in haxe.macro.Expr.Binop and Unop.
 * macro.c holds the same two tables for the way there; a new operator needs both. */
static const char *const binops[] = {
    [OP_ADD] = "OpAdd",
    [OP_MULT] = "OpMult",
    [OP_DIV] = "OpDiv",
    [OP_SUB] = "OpSub",
    [OP_ASSIGN] = "OpAssign",
    [OP_EQ] = "OpEq",
    [OP_NEQ] = "OpNotEq",
    [OP_GT] = "OpGt",
    [OP_GTE] = "OpGte",
    [OP_LT] = "OpLt",
    [OP_LTE] = "OpLte",
    [OP_AND] = "OpAnd",
    [OP_OR] = "OpOr",
    [OP_XOR] = "OpXor",
    [OP_BOOL_AND] = "OpBoolAnd",
    [OP_BOOL_OR] = "OpBoolOr",
    [OP_SHL] = "OpShl",
    [OP_SHR] = "OpShr",
    [OP_USHR] = "OpUShr",
    [OP_MOD] = "OpMod",
    [OP_INTERVAL] = "OpInterval",
    [OP_ARROW] = "OpArrow",
    [OP_IN] = "OpIn",
    [OP_NULL_COAL] = "OpNullCoal",
};
static const char *const unops[] = {
    [OP_INCR] = "OpIncrement",
    [OP_DECR] = "OpDecrement",
    [OP_NOT] = "OpNot",
    [OP_NEG] = "OpNeg",
    [OP_NEGBITS] = "OpNegBits",
    [OP_SPREAD] = "OpSpread",
};

static int un_op(Mac *m, Value v, Pos p) {
    Ctor *k = need_ctor(m, v, p, "operator");
    if (is_ctor(k, "OpAssignOp"))
        return un_op(m, A(0), p) | OP_ASSIGN_OP;
    for (size_t i = 0; i < sizeof binops / sizeof *binops; i++) {
        if (binops[i] && is_ctor(k, binops[i]))
            return (int)i;
    }
    for (size_t i = 0; i < sizeof unops / sizeof *unops; i++) {
        if (unops[i] && is_ctor(k, unops[i]))
            return (int)i;
    }
    reject(m, p, "operator");
}

static void un_exprs(Mac *m, Value v, ExprVec *out, Pos p) {
    for (int i = 0; i < need_array(m, v, p); i++)
        VPUSH(AR(m), out, un_expr(m, array_item(v, i), p));
}

static Expr *un_const(Mac *m, Value v, Pos p) {
    Ctor *k = need_ctor(m, v, p, "constant");
    Expr *e = new_expr(m, E_IDENT, p);
    e->name = need_str(m, A(0), p, "constant");
    if (is_ctor(k, "CInt") || is_ctor(k, "CFloat")) {
        e->k = is_ctor(k, "CInt") ? E_INT : E_FLOAT;
        e->name = numeric_text(m->cur->c->k, e->name->s, e->name->len);
        e->suffix = string_or_null(m, A(1));
    } else if (is_ctor(k, "CString")) {
        e->k = E_STRING;
        e->flag = has_ctor(A(1), "SingleQuotes");
    } else if (is_ctor(k, "CRegexp")) {
        e->k = E_REGEX;
        e->suffix = need_str(m, A(1), p, "options");
    } else if (!e->name->len) {
        FAIL(m->cur->c, "PARSE_IDENTIFIER", p, "Identifier name must not be empty");
    }
    return e;
}

/* EField has one position for the whole access. The name comes last in it, unless the script gave
 * the same position to the object, where nothing tells the two apart. */
static Pos field_name_pos(const Expr *e, Pos p) {
    const bool same = e->a && e->a->pos.f == p.f && e->a->pos.lo == p.lo && e->a->pos.hi == p.hi;
    if (!same && p.hi - p.lo > (int)e->name->len)
        p.lo = p.hi - (int)e->name->len;
    return p;
}

static void un_object_fields(Mac *m, Value list, Expr *e, Pos p) {
    for (int i = 0; i < need_array(m, list, p); i++) {
        Value entry = array_item(list, i), quotes = fget(m, entry, "quotes");
        ObjField f = {.name = need_str(m, fget(m, entry, "field"), p, "field name"),
                      .pos = p,
                      .e = un_expr(m, fget(m, entry, "expr"), p),
                      .quoted = has_ctor(quotes, "Quoted")};
        VPUSH(AR(m), &e->fields, f);
    }
}

/* The receiver synthesized for an abstract constructor (see build_constructor() in context.c) is
 * not a source-level local, so it alone may be called "this". */
static bool is_built_receiver(Mac *m, Meta *meta, Value name, Pos p) {
    const Decl *build = m->cur->build;
    return build && build->k == D_ABSTRACT && meta_has(meta, ":this") &&
           need_str(m, name, p, "name") == ATOM(m->cur->c, "this");
}

static void un_vars(Mac *m, Value list, Expr *e, Pos p) {
    for (int i = 0; i < need_array(m, list, p); i++) {
        Value entry = array_item(list, i);
        Meta *meta = un_metas(m, fget(m, entry, "meta"), p);
        Value name = fget(m, entry, "name");
        bool receiver = is_built_receiver(m, meta, name, p);
        VarDecl d = {.name = receiver ? ATOM(m->cur->c, "this") : need_name(m, name, p, "variable"),
                     .pos = un_pos(fget(m, entry, "namePos"), p),
                     .type = un_ctype(m, fget(m, entry, "type"), p),
                     .init = expr_or_null(m, fget(m, entry, "expr"), p),
                     .meta = meta,
                     .is_final = is_true(fget(m, entry, "isFinal")),
                     .is_static = is_true(fget(m, entry, "isStatic"))};
        VPUSH(AR(m), &e->vars, d);
    }
}

/* FunctionKind. Anything that is no enum value stands for an anonymous function. */
static void un_function_kind(Mac *m, Value v, Expr *e, Pos p) {
    e->flag = FK_ANON;
    if (has_ctor(v, "FArrow")) {
        e->flag = FK_ARROW;
    } else if (has_ctor(v, "FNamed")) {
        e->flag = FK_NAMED;
        e->name = need_name(m, A(0), p, "function");
        e->flag2 = is_true(A(1));
        e->npos = p;
    }
}

static void un_cases(Mac *m, Value list, Expr *e, Pos p) {
    for (int i = 0; i < need_array(m, list, p); i++) {
        Value entry = array_item(list, i);
        Case d = {.pos = p,
                  .guard = expr_or_null(m, fget(m, entry, "guard"), p),
                  .body = expr_or_null(m, fget(m, entry, "expr"), p)};
        un_exprs(m, fget(m, entry, "values"), &d.pats, p);
        Value pos = fget(m, entry, "pos"); /* known when the case came from the source */
        if (pos.t != V_NULL)
            d.pos = need_pos(m, pos, p);
        else if (d.pats.n)
            d.pos = d.pats.v[0]->pos;
        VPUSH(AR(m), &e->cases, d);
    }
}

/* null: no default. An expression without a definition: a default with an empty body. */
static void un_default(Mac *m, Value v, Expr *e, Pos p) {
    if (v.t == V_NULL)
        return;
    e->has_default = true;
    e->npos = p;
    if (fget(m, v, "expr").t != V_NULL)
        e->b = un_expr(m, v, p);
}

static void un_catches(Mac *m, Value list, Expr *e, Pos p) {
    for (int i = 0; i < need_array(m, list, p); i++) {
        Value entry = array_item(list, i);
        Catch d = {.name = need_name(m, fget(m, entry, "name"), p, "catch variable"),
                   .npos = p,
                   .pos = p,
                   .type = un_ctype(m, fget(m, entry, "type"), p),
                   .body = un_expr(m, fget(m, entry, "expr"), p)};
        VPUSH(AR(m), &e->catches, d);
    }
}

/* EMeta(entry, expression). @:storedTypedExpr with a number is typed code kept in Mac.stored. */
static void un_meta_expr(Mac *m, Value v, Expr *e, Pos p) {
    Value entry = A(0);
    Atom *name = need_str(m, fget(m, entry, "name"), p, "metadata name");
    Expr *inner = un_expr(m, A(1), p);
    if (!strcmp(name->s, ":storedTypedExpr") && inner->k == E_INT) {
        char *end;
        long id = strtol(inner->name->s, &end, 10);
        if (*end || id < FIRST_STORED_EXPR || id - FIRST_STORED_EXPR >= m->stored.n)
            reject(m, p, "typed expression");
        e->k = E_TYPED;
        e->typed = m->stored.v[id - FIRST_STORED_EXPR];
        ExprVec value = {0};
        if (fget(m, entry, "params").t != V_NULL)
            un_exprs(m, fget(m, entry, "params"), &value, p);
        if (value.n == 1) { /* a declaration, and the value to give it */
            e->flag = 2;
            e->a = value.v[0];
        }
        return;
    }
    e->k = E_META;
    e->a = inner;
    e->meta = ANEW(AR(m), Meta);
    e->meta->name = name;
    e->meta->pos = need_pos(m, fget(m, entry, "pos"), p);
    if (fget(m, entry, "params").t != V_NULL)
        un_exprs(m, fget(m, entry, "params"), &e->meta->params, p);
}

/* One branch per constructor of ExprDef, in the order of haxe.macro.Expr. */
Expr *un_expr(Mac *m, Value o, Pos p) {
    if (o.t != V_OBJ)
        reject(m, p, "expression");
    Value v = fget(m, o, "expr");
    p = need_pos(m, fget(m, o, "pos"), p);
    Compiler *c = m->cur->c;
    Ctor *k = need_ctor(m, v, p, "expression");
    hx_enter(c->k, p);
    Expr *e = new_expr(m, E_BLOCK, p);
    if (is_ctor(k, "EConst")) {
        e = un_const(m, A(0), p);
    } else if (is_ctor(k, "EArray")) {
        e->k = E_ARRAY;
        e->a = un_expr(m, A(0), p);
        e->b = un_expr(m, A(1), p);
    } else if (is_ctor(k, "EBinop")) {
        e->k = E_BINOP;
        e->op = (uint8_t)un_op(m, A(0), p);
        e->a = un_expr(m, A(1), p);
        e->b = un_expr(m, A(2), p);
    } else if (is_ctor(k, "EField")) {
        e->k = E_FIELD;
        e->a = un_expr(m, A(0), p);
        e->name = need_str(m, A(1), p, "field name");
        e->flag = has_ctor(A(2), "Safe");
        e->npos = field_name_pos(e, p);
    } else if (is_ctor(k, "EParenthesis")) {
        e->k = E_PAREN;
        e->a = un_expr(m, A(0), p);
    } else if (is_ctor(k, "EObjectDecl")) {
        e->k = E_OBJECT;
        un_object_fields(m, A(0), e, p);
    } else if (is_ctor(k, "EArrayDecl")) {
        e->k = E_ARRAYDECL;
        un_exprs(m, A(0), &e->args, p);
    } else if (is_ctor(k, "ECall")) {
        e->k = E_CALL;
        e->a = un_expr(m, A(0), p);
        un_exprs(m, A(1), &e->args, p);
    } else if (is_ctor(k, "ENew")) {
        e->k = E_NEW;
        e->path = un_tpath(m, A(0), p);
        un_exprs(m, A(1), &e->args, p);
    } else if (is_ctor(k, "EUnop")) {
        e->k = E_UNOP;
        e->op = (uint8_t)un_op(m, A(0), p);
        e->flag = need_flag(m, A(1), p);
        e->a = un_expr(m, A(2), p);
    } else if (is_ctor(k, "EVars")) {
        e->k = E_VARS;
        un_vars(m, A(0), e, p);
    } else if (is_ctor(k, "EFunction")) {
        e->k = E_FUNCTION;
        un_function_kind(m, A(0), e, p);
        e->fn = un_func(m, A(1), p);
    } else if (is_ctor(k, "EBlock")) {
        un_exprs(m, A(0), &e->args, p);
    } else if (is_ctor(k, "EFor")) {
        e->k = E_FOR;
        e->a = un_expr(m, A(0), p);
        e->b = un_expr(m, A(1), p);
    } else if (is_ctor(k, "EIf")) {
        e->k = E_IF;
        e->a = un_expr(m, A(0), p);
        e->b = un_expr(m, A(1), p);
        e->c = expr_or_null(m, A(2), p);
    } else if (is_ctor(k, "EWhile")) {
        e->k = E_WHILE;
        e->a = un_expr(m, A(0), p);
        e->b = un_expr(m, A(1), p);
        e->flag = need_flag(m, A(2), p);
    } else if (is_ctor(k, "ESwitch")) {
        e->k = E_SWITCH;
        e->a = un_expr(m, A(0), p);
        un_cases(m, A(1), e, p);
        un_default(m, A(2), e, p);
    } else if (is_ctor(k, "ETry")) {
        e->k = E_TRY;
        e->a = un_expr(m, A(0), p);
        un_catches(m, A(1), e, p);
    } else if (is_ctor(k, "EReturn")) {
        e->k = E_RETURN;
        e->a = expr_or_null(m, A(0), p);
    } else if (is_ctor(k, "EBreak")) {
        e->k = E_BREAK;
    } else if (is_ctor(k, "EContinue")) {
        e->k = E_CONTINUE;
    } else if (is_ctor(k, "EUntyped")) {
        e->k = E_UNTYPED;
        e->a = un_expr(m, A(0), p);
    } else if (is_ctor(k, "EThrow")) {
        e->k = E_THROW;
        e->a = un_expr(m, A(0), p);
    } else if (is_ctor(k, "ECast")) {
        e->k = E_CAST;
        e->a = un_expr(m, A(0), p);
        e->t = un_ctype(m, A(1), p);
    } else if (is_ctor(k, "EDisplay")) {
        e = un_expr(m, A(0), p);
    } else if (is_ctor(k, "ETernary")) {
        e->k = E_TERNARY;
        e->a = un_expr(m, A(0), p);
        e->b = un_expr(m, A(1), p);
        e->c = un_expr(m, A(2), p);
    } else if (is_ctor(k, "ECheckType")) {
        e->k = E_CHECKTYPE;
        e->a = un_expr(m, A(0), p);
        e->t = need_ctype(m, A(1), p);
    } else if (is_ctor(k, "EMeta")) {
        un_meta_expr(m, v, e, p);
    } else if (is_ctor(k, "EIs")) {
        e->k = E_IS;
        e->a = un_expr(m, A(0), p);
        e->t = need_ctype(m, A(1), p);
    } else {
        reject(m, p, "expression");
    }
    hx_leave(c->k);
    return e;
}
