/* Static types, declarations and the typed tree shared by typer and code generator.
 *
 * Everything here lives in the arena of the compilation and is never freed on its own. Types are
 * shared freely: only unknown types (TY_MONO) change after they were made, by being bound. */
#ifndef HXL_TYPES_H
#define HXL_TYPES_H
#include "ast.h"

typedef struct Type Type;
typedef struct Decl Decl;
typedef struct Field Field;
typedef struct Module Module;
typedef struct TExpr TExpr;
typedef struct Var Var;
typedef struct Compiler Compiler;

/* ---- types ---- */

typedef enum TypeKind { TY_MONO, TY_INST, TY_FUN, TY_ANON, TY_DYN } TypeKind;

typedef struct TArg {
    Atom *name;
    bool opt;
    Type *t;
} TArg;

/* The first two have fields of their own, the others are the static side of a declaration. */
typedef enum AnonStatus {
    AS_CLOSED,
    AS_CONST, /* an object literal: takes on optional fields it is used with */
    AS_CLASS,
    AS_ENUM,
    AS_ABSTRACT
} AnonStatus;

typedef struct Anon {
    VEC(Field *) f;
    AnonStatus status;
    Decl *of;        /* AS_CLASS and the following: the declaration */
    VEC(Type *) ext; /* structures this one extends, for diagnostics only */
} Anon;

typedef struct TConstraint {
    Type *t;
    const char *owner; /* "fn.R" used in diagnostics */
} TConstraint;

/* Which member of the union is in use depends on k. Look at a type through ty_resolve() or
 * ty_follow(), a bound TY_MONO only stands for its link. */
struct Type {
    uint8_t k; /* TypeKind */
    union {
        struct { /* TY_MONO: a type that is still unknown */
            Type *link;            /* what it turned out to be, or NULL */
            int id;
            VEC(TConstraint) cons; /* types it has to be usable as */
            VEC(TConstraint) ups;  /* variables constrained by this one */
            int old_cons, old_ups; /* sizes of the target before linking, for undo */
            Anon *open;            /* fields requested before the type was known */
            bool nullable;         /* null was seen first */
        } m;
        struct { /* TY_INST: a declaration applied to d->params.n types */
            Decl *d;
            Type **p;
            bool open_generic; /* a declared template stays open after substitution */
        } i;
        struct { /* TY_FUN. Without ret: the types of several switched values, see match.c */
            TArg *a;
            int n;
            Type *ret;
            Type **gp; /* type arguments of a @:generic function */
            int ngp;
        } fn;
        Anon *an;  /* TY_ANON */
        Type *dyn; /* TY_DYN: element type of Dynamic<T> or NULL */
    };
};

typedef struct TParam {
    Decl *d;
    Type *t; /* the parameter as a type */
    Type *def;
    CType *def_ast;
    Pos pos;
} TParam;

typedef VEC(TParam) TParams;

/* ---- declarations ---- */

typedef enum DeclKind { D_CLASS, D_INTERFACE, D_ENUM, D_ABSTRACT, D_TYPEDEF, D_PARAM } DeclKind;

/* One `to` or `from` of an abstract. Read t through ty_cast_target(). */
typedef struct AbsCast {
    Type *t;
    Field *f;     /* the @:to or @:from function, NULL when the value passes unchanged */
    bool checked; /* the declaration has been compared with the underlying type */
} AbsCast;

typedef struct AbsOp {
    int op;
    bool unary, postfix, commutative;
    Field *f;
} AbsOp;

/* Decl.flags */
enum {
    DF_PRIVATE = 1,
    DF_EXTERN = 2,
    DF_FINAL = 4,
    DF_ABSTRACT = 8,
    DF_CORE = 16, /* @:coreType */
    DF_ENUM_ABSTRACT = 32,
    DF_MODULE_FIELDS = 64,
    DF_STD = 128,
    DF_CONST_PARAM = 256,
    DF_MULTITYPE = 512,
    DF_MACRO_BUILT = 1024,
    DF_GENERIC = 2048,
    DF_FLAT_CHECKED = 4096,
    DF_CALLABLE = 8192,
    DF_AS_IS = 16384 /* @:generic, also used with unknown parameters */
};

struct Decl {
    DeclKind k;
    Atom *name;
    Atom *path; /* full dotted path, unique per type */
    Atom *pack;
    Module *mod;
    Module *import_mod; /* separate imports when a macro adds a new block to this module */
    TypeDecl *ast;
    bool elide;                /* nothing uses it, see cross.c */
    bool impl_used, impl_gone; /* abstract: the same for the class with its functions */
    bool direct;               /* named in code that is used, not only in a type (cross.c) */
    Atom *impl_path;           /* abstract: the name its class gets in the output, or NULL */
    struct Decl *statics_type; /* Class<X>, the typedef macros see for this type as a value */
    TypeDecl *written; /* ast as it was before build macros replaced it, or NULL */
    Pos pos, npos;
    int flags;
    Meta *meta;
    TParams params;
    int phase; /* PH_* in typer.h, raised by ensure() */
    bool busy;
    bool making; /* its fields are being built */
    int made;       /* order in which the fields were declared, 0 if on demand */
    int busy_depth; /* structure depth at which loading began */
    Type *self;     /* applied to its own parameters */

    Type *super;
    VEC(Type *) impl;
    VEC(Field *) fields; /* instance side */
    VEC(Field *) statics;
    Field *ctor;
    Field *init; /* static __init__ */
    VEC(Decl *) subs;

    Type *under; /* abstract or typedef target */
    VEC(AbsCast) from;
    VEC(AbsCast) to;
    VEC(AbsOp) ops;
    VEC(Field *) arr; /* array access methods */
    Field *res_read, *res_write;
    Field *call_op;
    VEC(Field *) call_more; /* the other @:op(a()) methods, the last one first */

    VEC(Type *) cons; /* D_PARAM constraints */
    VEC(CType *) cons_ast;
    const char *owner_name; /* D_PARAM: enclosing name */
    void *scope;            /* D_PARAM: resolution context */

    VEC(Decl *) usings; /* @:using */
    Field *body_owner;
    int id; /* code generator */
    void *rt;
    Decl *generic_of;
    bool generic_build;
    bool impl_metas; /* D_ABSTRACT: impl_meta has been filled */
    Meta *impl_meta; /* what the class with its functions repeats */
    bool taken;      /* the machine for macros has it */
    bool as_value;   /* named as a value by another class */
};

typedef enum AccKind {
    ACC_NORMAL,
    ACC_NO, /* null: only inside the class */
    ACC_NEVER,
    ACC_CALL,
    ACC_INLINE,
    ACC_REQUIRE
} AccKind;

typedef enum FKind {
    F_VAR,
    F_METHOD,
    F_CTOR /* enum constructor */
} FKind;

typedef enum MethKind { M_NORMAL, M_INLINE, M_DYNAMIC, M_MACRO } MethKind;

/* Field.flags */
enum {
    FF_PUBLIC = 1,
    FF_STATIC = 2,
    FF_FINAL = 4,
    FF_OVERRIDE = 8,
    FF_ABSTRACT = 16,
    FF_EXTERN = 32,
    FF_OVERLOAD = 64,
    FF_IMPL = 128, /* abstract instance member, takes this first */
    FF_ENUM_VALUE = 256,
    FF_OPTIONAL = 512,
    FF_GENERIC = 1024,
    FF_ISVAR = 2048,
    FF_MOD_THIS = 4096, /* assigns abstract this */
    FF_HAS_INIT = 8192,
    FF_LOCAL_STATIC = 16384,
    FF_NATIVE = 32768,
    FF_AS_IS = 65536,      /* like DF_AS_IS */
    FF_UNTYPED = 131072,   /* contains untyped code */
    FF_INLINE_NEW = 262144 /* uses an inline constructor */
};
/* A template: only its instances exist at run time. */
#define TEMPLATE(d) (((d)->flags & (DF_GENERIC | DF_AS_IS)) == DF_GENERIC)
#define TEMPLATE_F(f) (((f)->flags & (FF_GENERIC | FF_AS_IS)) == FF_GENERIC)

/* Field.sig: how far the type of a field is, see build_signature() in typeload.c. */
enum { SIG_NONE, SIG_BUILDING, SIG_READY };
/* Field.body: how far its function or initializer is typed. */
enum { BODY_NONE, BODY_TYPING, BODY_DONE };

struct Field {
    int seq;    /* place among the fields of its class */
    Var *local; /* the variable of a local static */
    Atom *name;
    Type *type;
    FKind kind;
    AccKind read, write;
    MethKind meth;
    int flags;
    Pos pos, npos;
    Meta *meta;
    Atom *doc;
    Decl *owner;
    TParams params;
    FieldDecl *ast;
    EnumCtorDecl *east;
    VEC(Field *) overloads;
    int index;          /* enum constructor index */
    uint8_t sig;        /* SIG_* */
    uint8_t body;       /* BODY_* */
    bool walked;        /* generic uses resolved */
    bool structural;    /* this member satisfied a typed structural conversion */
    bool elide, traced; /* runtime DCE: omit table entry, body already visited */
    bool ordered;       /* seen while ordering static initializers */
    bool incomplete;    /* signature contained unknown types */
    TExpr *expr;        /* initializer, constant or function */
    TExpr *constant;    /* inline value */
    void *scope;        /* module context for lazy typing */
    int slot;           /* code generator */
    int fnid;
    void *native;
};

/* ---- typed tree ---- */

typedef enum XKind {
    /* constants and names */
    X_INT, X_FLOAT, X_STRING, X_BOOL, X_NULL, X_THIS, X_SUPER, X_REGEX, X_LOCAL,
    /* values */
    X_ARRAY, X_BINOP, X_FIELD, X_TYPE, X_OBJECT, X_ARRAYDECL, X_CALL, X_NEW, X_UNOP, X_FUNC,
    /* statements; blocks, branches and matches may have a value as well */
    X_VAR, X_BLOCK, X_IF, X_WHILE, X_SWITCH, X_TRY, X_RETURN, X_BREAK, X_CONTINUE, X_THROW,
    /* conversions and tests made by the compiler */
    X_CAST, X_ENUM_IS, X_ENUM_PARAM, X_ENUM_INDEX, X_IDENT, X_REIFY, X_NOP, X_PAREN, X_NATIVE,
    X_ISTYPE
} XKind;

/* TExpr.flag of X_FIELD: what the host of the field is. */
typedef enum FieldAccess { FA_INST, FA_STATIC, FA_ANON, FA_DYN, FA_ENUM } FieldAccess;

struct Var {
    Atom *name;
    Type *type;
    Pos pos;
    int id;
    bool is_fun; /* named local function */
    bool is_inline;
    struct TFunc *inl; /* what the calls of an inline function stand for */
    bool self_rec;
    TParams *tps; /* polymorphic local function */
    bool is_final, captured, mutated, declared;
    bool was_static; /* in the template of a generic class */
    bool is_arg;
    bool no_write; /* loop variable */
    bool is_rest;
    bool assumed;         /* definitely assigned by construction */
    int fdepth;           /* function nesting level that declares it */
    int ns_level;         /* null safety: how many delayed functions surround it */
    struct Var *ns_alias; /* null safety: the caller's variable an inline parameter stands for */
    int reg;              /* code generator */
    void *owner_fs;
    Field *stat; /* static local */
    TExpr *cval; /* inline constant */
    Meta *meta;
    Type *seen_as; /* no-target mode: the class of the Map that `this` of an inlined call holds */
    bool is_part;  /* no-target mode: was a field of an object, see split.c */
};

typedef struct TFunArg {
    Var *v;
    TExpr *def;
    bool opt;
} TFunArg;

typedef struct TFunc {
    TFunArg *args;
    int nargs;
    Type *ret;
    TExpr *body;
    Atom *name;
    int depth;
    bool uses_this;
    bool jumps; /* an inline local function with a break or continue for the loop around its call */
    bool void_in_body, void_in_result; /* delayed checks for local inline functions */
    VEC(Var *) caps;
} TFunc;

/* vals[0] is the condition, the others declare the variables of the pattern (X_VAR). */
typedef struct TCase {
    TExpr **vals;
    int n;
    TExpr *body;
    TExpr *test; /* the pattern as a condition when vals only asks what an earlier decision was */
} TCase;

typedef struct TCatch {
    Var *v;
    Type *t;
    TExpr *body;
} TCatch;

/* TExpr.flag2 of an X_FIELD that is called. */
enum {
    CALL_SUPER = 1, /* super.method(): the method of the parent, whatever the object overrides */
    CALL_INLINE = 8 /* "inline f()": inlined although the method does not ask for it */
};

/* One node. Which fields are in use depends on k; children are reached through iter_children().
 *
 * flag    X_NEW must be inlined; X_UNOP postfix; X_WHILE test first; X_FIELD a FieldAccess;
 *         X_BLOCK is a statement list; X_CAST checked at run time; X_SWITCH every value has a case;
 *         X_CALL passes the receiver of an abstract method as its first argument;
 *         X_IF the test of an argument against null, whose branch is no block
 * flag2   X_SWITCH a compared with constants, see shape_switch() in match.c;
 *         X_FIELD CALL_SUPER or CALL_INLINE when it is the function of a call;
 *         X_CALL is a super call; X_NEW use the expected template; X_WHILE the condition is
 *         written in parentheses; X_BLOCK a decision that the cases behind it describe */
struct TExpr {
    uint8_t k;  /* XKind */
    uint8_t op; /* X_BINOP and X_UNOP: OP_*; X_WHILE: made from a for */
    uint8_t flag;
    uint8_t flag2;
    bool implicit; /* made by a conversion function nobody wrote */
    Type *t;
    Pos pos;
    union {
        int32_t i;
        double f;
        Atom *s;
    };
    Atom *s2;
    TExpr *a, *b, *c;
    TExpr **args;
    int nargs;
    union {
        Var *v;
        Field *fld; /* of a constant: the inline variable it was taken from */
        Decl *d;
        TFunc *fn;
        Atom **names;
        TCase *cases;
        TCatch *catches;
        Expr *quoted;
        Meta *annotation;
    };
    Decl *owner; /* field: declaration that provides it */
    int ncases;  /* field: 1 for the length read by a loop over an array; loop and break: its label
                  */
};

/* ---- type operations ---- */

typedef enum UErrKind {
    UE_CANNOT,
    UE_NOFIELD,
    UE_EXTRAFIELD,
    UE_FIELDTYPE,
    UE_KIND,
    UE_VISIBILITY,
    UE_INVARIANT,
    UE_CONSTRAINT,
    UE_ARG,
    UE_RET,
    UE_OPTIONAL_ARG,
    UE_MISSING_OPT,
    UE_CUSTOM,
    UE_NOTOPT,
    UE_FINAL
} UErrKind;

/* One line of the explanation why two types do not fit, see unify_message(). */
typedef struct UErr {
    UErrKind k;
    Type *a, *b;
    Atom *name;
    const char *s;
    int i, n;
} UErr;

/* Making types. Nothing is looked up or checked. */
Type *ty_new(Compiler *c, TypeKind k);
Type *ty_mono(Compiler *c);
Type *ty_inst(Compiler *c, Decl *d, Type **p);
Type *ty_inst1(Compiler *c, Decl *d, Type *p);
Type *ty_inst_monos(Compiler *c, Decl *d);
Type *ty_fun(Compiler *c, TArg *a, int n, Type *ret);
Type *ty_anon(Compiler *c, AnonStatus s);
Type *ty_null(Compiler *c, Type *t);

/* Looking through names. The ones with a Compiler may load declarations and leave by FAIL. */
Type *ty_resolve(Type *t);                  /* follow bound monomorphs only */
Type *ty_follow(Compiler *c, Type *t);      /* + typedefs and Null<T> */
Type *ty_follow_null(Compiler *c, Type *t); /* + typedefs, keeps Null<T> */
Type *ty_under(Compiler *c, Type *t);       /* + abstracts down to their representation */
Type *ty_apply(Compiler *c, const TParams *ps, Type **args, Type *t);
/* A copy that keeps what is known about unknown types now. */
Type *ty_snapshot(Compiler *c, Type *t);
Type *ty_without_monos(Compiler *c, Type *t);
Type *ty_expand_typedef(Compiler *c, Type *t);
Type *ty_strip_null(Compiler *c, Type *t);
bool ty_is_null(Compiler *c, Type *t);
bool ty_is(Compiler *c, Type *t, Decl *d); /* followed type is an instance of d */
bool ty_is_dyn(Compiler *c, Type *t);      /* exactly Dynamic */
bool ty_has_mono(Compiler *c, Type *t);
const char *ty_str(Compiler *c, Type *t);
const char *decl_str(Decl *d);
_Noreturn void abstract_chain(Compiler *c, Decl *d);

/* Comparing. Unknown types are bound on success, everything is undone on failure. */
bool ty_unify(Compiler *c, Type *a, Type *b); /* a must be usable as b */
bool ty_eq(Compiler *c, Type *a, Type *b, int mode);
enum { EQ_STRICT, EQ_RIGHT_DYN, EQ_BOTH_DYN, EQ_NO_NULL }; /* modes, see equate() in types.c */
bool ty_unify_step(Compiler *c, Type *a, Type *b, bool chain);
Type *ty_cast_target(Compiler *c, Decl *d, int i, bool to);
bool ty_declared(Compiler *c, Type *a, Type *b, Type *to, Type *from, bool loose);
bool ty_unify_quiet(Compiler *c, Type *a, Type *b);

/* Bindings and how to take them back. */
void ty_bind(Compiler *c, Type *mono, Type *to);
void infer_field(Compiler *c, Anon *shape, Field *field);
int trail_mark(Compiler *c);
void trail_undo(Compiler *c, int mark);
void close_open_monos(Compiler *c, int from);
void close_literals(Compiler *c, int from);

/* Members and parents. */
Type *ty_super(Compiler *c, Type *inst, Decl *target); /* view inst as target, NULL if unrelated */
Field *anon_field(Anon *a, Atom *name);
Field **named_fields(Compiler *c, const Anon *a); /* sorted by name */
#endif
