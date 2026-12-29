/* Compile time execution: a second compiler with its own virtual machine.
 *
 *                 program side            macro side
 *   compiler      Mac.main                Mac.mc (is_macro, shares arena and names)
 *   machine       Mac.main->vm            Mac.vm, reachable as HxlVM.sub of the first
 *
 * The program's compiler types the program. When it meets a macro call, the macro side loads the
 * same modules once more, compiles them to bytecode and runs them on Mac.vm. The sides exchange
 * syntax: macro.c turns Expr trees into Haxe values (and into quoting code), unquote.c reads values
 * back. context.c holds the calls themselves and the services of haxe.macro.Context.
 *
 * Collection is switched off in Mac.vm (gc_off) whenever C code of these files builds or reads
 * values, because values in C locals are no roots. Only bytecode of the outermost macro runs with
 * it switched on, see enter_macro() in context.c. */
#ifndef HXL_MACRO_H
#define HXL_MACRO_H
#include "typer.h"
#include "vm.h"

/* What the pointer of a Handle leads to. describe_value() relies on H_CLASS..H_ABSTRACT, the
 * declarations, being neighbours. */
typedef enum HandleTag {
    H_POS,          /* SrcFile *, or NULL for no file; lo and hi are byte offsets in it */
    H_CLASS,        /* Decl *; of an abstract: the class that holds its functions */
    H_ENUM,         /* Decl * */
    H_DEF,          /* Decl * of a typedef */
    H_ABSTRACT,     /* Decl * */
    H_FIELD,        /* Field * */
    H_CTOR,         /* Decl * of a class whose constructor is implied */
    H_FIELDS,       /* Decl * whose instance fields are meant */
    H_STATICS,      /* Decl * whose static fields are meant */
    H_ANON,         /* Type * of a structure */
    H_MONO,         /* Type * that was unknown when the reference was made */
    H_META,         /* Meta **: the place that holds a metadata list, so that it can be edited */
    H_OVER,         /* Field * whose overloads are meant */
    H_EXT           /* Type * of a structure, its extended types are meant */
} HandleTag;

/* Native reference held by scripts: positions, types, declarations. The pointer leads into the
 * arena of the compilation, which outlives the macro machine: nothing has to keep it alive. */
typedef struct Handle {
    Obj h;
    HandleTag tag;
    void *p;
    int lo, hi;
    TExpr *typed;       /* H_POS of a typed expression: the tree it was made from */
    Obj *def;           /* the definition made together with it, marked by the collector; the tree
                         * counts only as long as the script has not replaced the definition ... */
    uint64_t parts;     /* ... nor anything in it, see add_parts() */
} Handle;

/* One running macro. The records live in C frames of the callers and form a stack from Mac.cur
 * outwards; everything Context tells about "here" comes from the innermost one. */
typedef struct MacCtx {
    struct MacCtx *up;
    Compiler *c;        /* compiler that asked for it */
    Pos pos;            /* of the call or of the metadata */
    int base;           /* frames of the machine that belong to those outside */
    Decl *build;        /* declaration being built */
    Decl *used;         /* @:genericBuild class being used */
    Type *local;        /* the use of that class: what the macro has to provide */
    Type *expected;     /* the type wanted where the call stands, NULL when any will do */
    Type **rest;        /* parameters of a @:genericBuild type that takes any number */
    int nrest;          /* how many of them there are, < 0 when the type takes a fixed number */
    ExprVec *args;      /* those of "new" on a @:genericBuild type, else NULL */
} MacCtx;

/* Stored expressions cross the macro boundary as opaque integer handles.
 * Eval's initial instance macro receiver is numbered 3. Keep the two
 * bootstrap handles and zero out of the user-visible table. */
enum { FIRST_STORED_EXPR = 3 };

/* The macro side of one compilation, made on first use and allocated in its arena. */
typedef struct Mac {
    Compiler *main, *mc;        /* the program's compiler and the one of the macro side */
    VM *vm;                     /* the machine of the macro side */
    MacCtx *cur;                /* the innermost running macro */
    bool following;             /* a lazy type is looked through, not asked for by the script */
    /* What the value being read back has to be; NULL for arguments of services. */
    const char *want;
    Value whole;                /* that value, quoted when something in it does not fit */
    VEC(TExpr *) stored;        /* typed code named by number: index + FIRST_STORED_EXPR */
    VEC(SrcFile *) files;       /* files that positions name by index or by path */
    Diag last;                  /* the compiler error most recently handed to a script */
    int depth;                  /* macros running inside each other */
    bool typed;                 /* every body has been typed */
} Mac;

/* context.c */
Mac *mac_get(Compiler *c);
void mac_release(VM *owner);

/* macro.c: syntax to values, quotations or patterns */

/* One converted node. CV_VALUE fills v, the other modes fill e. */
typedef struct Nd {
    Value v;
    Expr *e;
} Nd;

enum {
    CV_VALUE,       /* a finished value for a running macro */
    CV_CODE,        /* "macro ...": an expression that builds the value when it runs */
    CV_PAT          /* "case macro ...": a pattern that matches the value; has no positions */
};

typedef struct Cv {
    Compiler *c;
    Mac *m;                 /* CV_VALUE only */
    int mode;
    Expr *at;               /* CV_CODE: the position given with @:pos, for everything below it */
    const Pos *fix;         /* where everything is said to stand, or begins if within */
    bool within;
} Cv;

Nd cv_expr(Cv *x, Expr *e);
Nd cv_ctype(Cv *x, CType *t);
Nd cv_fields(Cv *x, FieldDecl **f, int n);
Nd cv_metas(Cv *x, Meta *m);
Nd cv_binop(Cv *x, int op, Pos p);
Nd cv_unop(Cv *x, int op, Pos p);
Expr *quote(Compiler *c, Expr *e, int mode);
Decl *statics_typedef(Compiler *c, Type *t);        /* Class<X> for the static side of X, or NULL */
CType *ctype_of(Compiler *c, Type *t, Pos p);       /* NULL while a part of the type is unknown */
Value op_val(Mac *m, int op, bool unary);
/* type: "Name" in haxe.macro.Expr, "Type.Name" in haxe.macro.Type, "Context.Name" in Context.
 * Arguments that are not given are null. */
Value mk_enum(Mac *m, const char *type, const char *name, Value *a, int n);
Decl *macro_decl(Compiler *c, const char *mod, const char *name);
Value mk_pos(Mac *m, Pos p);
Value mk_handle(Mac *m, HandleTag tag, void *p);

/* unquote.c: values back to syntax. They leave by FAIL when the value has the wrong form.
 * p is the position for whatever has none of its own. */
Expr *un_expr(Mac *m, Value v, Pos p);
CType *un_ctype(Mac *m, Value v, Pos p);
TypePath *un_tpath(Mac *m, Value v, Pos p);
FieldDecl *un_field(Mac *m, Value v, Pos p);
void un_module_scope(Mac *m, ModuleDecl *md, Value imports, Value usings, Pos p);
TypeDecl *un_typedef(Mac *m, Value v, Pos p, Atom **pack);
EnumCtorDecl *ctor_from_field(Mac *m, const FieldDecl *f);  /* macros see constructors as fields */
Meta *un_metas(Mac *m, Value v, Pos p);
Pos un_pos(Value v, Pos p);                         /* never fails: p when v is no position */
Value fget(Mac *m, Value o, const char *name);      /* null when there is no such field */

/* code.c */
Proto *code_add(Compiler *mc, VM *vm, Field *f);
Class *code_class(Compiler *mc, VM *vm, Decl *d);
#endif
