/* Untyped syntax tree. Mirrors the shape exposed to macros as haxe.macro.Expr.
 * parser.c and unquote.c (values returned by macros) build it, macro.c turns it into values and
 * typer.c gives it types. Every node lives in the arena of the Core and goes away with it.
 * A Pos named pos covers the whole construct, npos only its name. */
#ifndef HXL_AST_H
#define HXL_AST_H
#include "lexer.h"

typedef struct Expr Expr;
typedef struct CType CType;
typedef struct Func Func;
typedef struct Meta Meta;
typedef struct FieldDecl FieldDecl;

typedef VEC(Expr *) ExprVec;

struct Meta {
    Atom *name;       /* ":inline" for compile-time metadata, "x" for runtime metadata */
    ExprVec params;
    Pos pos;
    Meta *next;
};

typedef struct TypePath {
    VEC(Atom *) pack;
    Atom *name, *sub;
    VEC(struct TypeArg) params;
    Pos pos;
} TypePath;

typedef struct TypeArg {
    CType *t;        /* either a type */
    Expr *e;         /* or a constant expression */
} TypeArg;

typedef enum CTKind {
    CT_PATH,          /* pack.Name.Sub<Params>: path */
    CT_FUN,           /* (args) -> ret */
    CT_ANON,          /* { fields } */
    CT_PARENT,        /* (ret) */
    CT_EXTEND,        /* { > ext, fields } */
    CT_OPTIONAL,      /* ?ret */
    CT_NAMED,         /* name : ret, an argument of a function type */
    CT_INTER,         /* args[0] & args[1] & ... */
    CT_TYPED          /* already resolved type, produced by the compiler: typed */
} CTKind;

struct CType {
    uint8_t k;                    /* CTKind */
    Pos pos;
    union {
        TypePath path;            /* CT_PATH */
        void *typed;              /* CT_TYPED: Type * */
        struct {
            VEC(CType *) args;    /* function arguments, intersections */
            VEC(TypePath *) ext;  /* structures it extends */
            CType *ret;           /* return type or wrapped type */
            VEC(FieldDecl *) fields;
            Atom *name;           /* named argument */
        };
    };
};

typedef struct TypeParamDecl {
    Atom *name;
    Pos pos;
    Meta *meta;
    VEC(CType *) constraints;     /* the parts of A & B one by one */
    CType *whole;                 /* A & B as it was written */
    CType *def;                   /* default type */
} TypeParamDecl;
typedef VEC(TypeParamDecl) TPDecls;

/* Keeps an intersection intact for macro reflection and its components for type checking,
 * whether the declaration came from source or from a build macro. single: it is the only bound. */
static inline void add_type_bound(Arena *arena, TypeParamDecl *d, CType *bound, bool single) {
    CType *inner = bound;
    while (inner->k == CT_PARENT)
        inner = inner->ret;
    if (inner->k != CT_INTER) {
        VPUSH(arena, &d->constraints, bound);
        return;
    }
    if (single)
        d->whole = bound;
    for (int i = 0; i < inner->args.n; i++)
        VPUSH(arena, &d->constraints, inner->args.v[i]);
}

typedef struct FunArg {
    Atom *name;
    Pos pos;
    bool opt;
    Meta *meta;
    CType *type;      /* NULL when not written */
    Expr *value;      /* default value or NULL */
} FunArg;

struct Func {
    TPDecls params;
    VEC(FunArg) args;
    CType *ret;
    Expr *body;
    bool was_macro;   /* declared as a macro; the program side has its body removed */
    bool no_body;     /* with was_macro: there was none in the source either */
};

/* Kinds of expressions with the members of Expr that they use. */
typedef enum EKind {
    E_INT,            /* name: digits as written, suffix */
    E_FLOAT,          /* name: digits as written, suffix */
    E_STRING,         /* name: the text, flag: single quoted */
    E_IDENT,          /* name; also this, true, false and null */
    E_REGEX,          /* name: the pattern, suffix: its options */
    E_ARRAY,          /* a[b] */
    E_BINOP,          /* a op b */
    E_FIELD,          /* a.name, flag: written with ?. */
    E_PAREN,          /* (a) */
    E_OBJECT,         /* { fields } */
    E_ARRAYDECL,      /* [args] */
    E_CALL,           /* a(args) */
    E_NEW,            /* new path(args) */
    E_UNOP,           /* op a, flag: postfix */
    E_VARS,           /* var or final: vars */
    E_FUNCTION,       /* fn, flag: FK_*, flag2: inline, name when FK_NAMED */
    E_BLOCK,          /* { args } */
    E_FOR,            /* for (a) b */
    E_IF,             /* if (a) b else c */
    E_WHILE,          /* while (a) b, flag: the condition comes first */
    E_SWITCH,         /* switch (a) { cases }, has_default: with the body b or none */
    E_TRY,            /* try a catches */
    E_RETURN,         /* return a, a may be NULL */
    E_BREAK,
    E_CONTINUE,
    E_UNTYPED,        /* untyped a */
    E_THROW,          /* throw a */
    E_CAST,           /* cast a, or cast(a, t) */
    E_TERNARY,        /* a ? b : c */
    E_CHECKTYPE,      /* (a : t) */
    E_META,           /* meta a */
    E_IS,             /* a is t */
    E_MACRO,          /* quoted code, built by "macro ...": a, t or decl, flag: MacroKind */
    E_TYPED           /* already typed expression spliced back by the compiler: typed */
} EKind;

typedef struct VarDecl {
    Atom *name;
    Pos pos;
    CType *type;
    Expr *init;
    Meta *meta;
    bool is_final, is_static;
} VarDecl;

typedef struct ObjField {
    Atom *name;
    Pos pos;
    bool quoted;
    Expr *e;
} ObjField;

typedef struct Case {
    ExprVec pats;
    Expr *guard, *body;
    Pos pos;
} Case;

typedef struct Catch {
    Atom *name;
    Pos npos;
    CType *type;
    Expr *body;
    Pos pos;
} Catch;

/* What "macro ..." quotes: an expression, ": Type" or "class ...". */
typedef enum MacroKind { MQ_EXPR, MQ_TYPE, MQ_CLASS } MacroKind;
enum { FK_ANON, FK_NAMED, FK_ARROW };

struct Expr {
    uint8_t k;        /* EKind, which tells what the other members mean */
    uint8_t op;       /* Op */
    uint8_t flag;
    uint8_t flag2;
    bool has_default;
    Pos pos;
    Atom *name;
    Pos npos;         /* of the name; E_SWITCH: of what the default branch holds */
    Expr *a, *b, *c;
    union {
        ExprVec args;
        VEC(VarDecl) vars;
        VEC(ObjField) fields;
        VEC(Case) cases;
        VEC(Catch) catches;
    };
    /* At most one of these belongs to an expression, see EKind above.
     * E_NEW uses both path and args, E_MACRO uses its flag to select t or decl. */
    union {
        Atom *suffix;
        Func *fn;
        CType *t;
        TypePath *path;
        Meta *meta;
        struct TypeDecl *decl;
        void *typed; /* TExpr * or a local variable */
    };
};

/* ---- declarations ---- */

/* Modifiers, a bit set. A new one also needs its line in access_info (parser.c). */
enum {
    AC_PUBLIC = 1, AC_PRIVATE = 2, AC_STATIC = 4, AC_OVERRIDE = 8, AC_DYNAMIC = 16, AC_INLINE = 32,
    AC_MACRO = 64, AC_FINAL = 128, AC_EXTERN = 256, AC_ABSTRACT = 512, AC_OVERLOAD = 1024,
    AC_ENUM = 2048    /* enum abstract; no modifier of its own, so access_info leaves it out */
};

/* What the parser, the messages and the macros know about a modifier. */
typedef struct AccessInfo {
    int flag;               /* AC_* */
    Tok keyword;
    const char *name;       /* as it is written */
    const char *macro_name; /* in haxe.macro.Expr.Access */
} AccessInfo;
enum { ACCESS_COUNT = 11 };
extern const AccessInfo access_info[ACCESS_COUNT];

/* One modifier where it was written. */
typedef struct Access {
    int k;            /* AC_* */
    Pos pos;
} Access;

typedef enum FieldKind { FD_VAR, FD_PROP, FD_FUN } FieldKind;

struct FieldDecl {
    Atom *name;
    Pos npos, pos;
    Atom *doc;
    Meta *meta;
    int flags;                     /* AC_* of access together */
    VEC(Access) access;
    FieldKind kind;
    CType *type;
    Expr *init;
    Atom *get, *set;               /* of a property: "default", "null", "get" ... */
    Pos gpos, spos;
    Func *fn;
};

typedef struct EnumCtorDecl {
    Atom *name, *doc;
    Pos npos, pos;
    Meta *meta;
    TPDecls params;
    VEC(FunArg) args;
    CType *ret;
} EnumCtorDecl;

typedef enum TDKind {
    TD_IMPORT, TD_USING, TD_CLASS, TD_INTERFACE, TD_ENUM, TD_TYPEDEF, TD_ABSTRACT,
    TD_FIELD          /* a module level field, the only entry of TypeDecl.fields */
} TDKind;

typedef struct PathPart {
    Atom *name;
    Pos pos;
} PathPart;

typedef struct TypeDecl {
    TDKind k;
    Atom *name, *doc;
    Pos npos, pos;
    Meta *meta;
    int flags;
    VEC(Access) access;
    TPDecls params;
    VEC(TypePath *) extends;
    VEC(TypePath *) implements;
    VEC(FieldDecl *) fields;       /* classes, abstracts, one entry for module fields */
    VEC(EnumCtorDecl *) ctors;
    CType *type;                   /* typedef target, abstract underlying type */
    VEC(CType *) from;
    VEC(CType *) to;
    VEC(PathPart) import;          /* path of an import or using */
    bool import_all;               /* it ends in .* */
    Atom *alias;
    Pos alias_pos;
} TypeDecl;

typedef struct ModuleDecl {
    VEC(Atom *) pack;
    VEC(TypeDecl *) decls;
} ModuleDecl;

/* ---- parser.c; syntax errors leave through hx_fail() ---- */

ModuleDecl *parse_module(Core *c, SrcFile *f, Define *defs);
/* Parses an expression from the offset lo to the end of the file. Used for string interpolation
 * and macros. allow_seq: "a; b; c" is taken as a block. */
Expr *parse_expr_string(Core *c, SrcFile *f, Define *defs, int lo, bool allow_seq);

const AccessInfo *access_of(int flag); /* the line of one AC_* flag, NULL for AC_ENUM */
Expr *mk_expr(Core *c, EKind k, Pos p);
Expr *mk_ident(Core *c, const char *name, Pos p);
Meta *meta_find(Meta *m, const char *name);
#define meta_has(m, n) (meta_find((m), (n)) != NULL)
/* Whether a name starts like a package or variable: leading underscores do not count. */
bool lower_ident(const char *s);
#endif
