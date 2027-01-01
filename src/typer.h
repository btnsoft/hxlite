/* The state of the compiler and the interfaces between module loading, typing and matching.
 *
 * Sections: scopes and modules, functions being typed, source files, expected types, checks that
 * wait, struct Compiler, events for macros, errors, then the functions grouped by the file that
 * defines them.
 *
 * Unless a comment says otherwise:
 *   - everything handed out lives in the arena of the compiler and is never freed on its own,
 *   - a function that finds a mistake in the program does not return: it leaves through FAIL, a
 *     longjmp to the innermost TRY_BEGIN,
 *   - looking at a declaration, a field or a type may load modules and type other bodies first. */
#ifndef HXL_TYPER_H
#define HXL_TYPER_H
#include "types.h"

/* ---- scopes and modules ---- */

/* How far a declaration is set up (Decl.phase). Each phase includes those before it. ensure() goes
 * up to PH_CHECKED; PH_TYPED is set by those who type the bodies. */
enum { PH_NONE, PH_PARAMS, PH_HEADER, PH_FIELDS, PH_CHECKED, PH_TYPED };

/* Type parameters that are visible, the innermost list first. */
typedef struct TPChain {
    TParams *p;
    struct TPChain *up;
} TPChain;

/* Name resolution context: where a type or expression is written. */
typedef struct Scope {
    Module *mod;
    Decl *cls;    /* NULL outside of types */
    Field *field; /* NULL outside of fields */
    TPChain *tps;
} Scope;

typedef struct Import {
    Atom *name; /* visible name, NULL for package wildcards */
    Decl *type;
    Decl *host; /* static field import */
    Atom *field;
    Atom *pack; /* wildcard package */
    Decl *all;  /* Type.* */
    Pos pos, whole;
    bool nested;
} Import;

struct Module {
    Atom *path;
    Atom *pack, *name;
    SrcFile *file;
    ModuleDecl *ast;
    VEC(Decl *) types;
    Decl **by_name; /* the same by the hash of their name, NULL while they are few */
    uint32_t by_mask;
    Decl *statics; /* module level fields */
    VEC(Import) imports;
    VEC(Decl *) usings;
    int state; /* 0 declared, 1 resolving imports, 2 ready */
    int turn;  /* when its imports were resolved; 0 not yet */
    int late;  /* its place among the late checks */
    bool is_std;
    bool parsed; /* comes from a source file of its own */
    bool idle;   /* macro side: only looked at, for the names it knows */
    Module *next;
    Scope *scope;
};

/* ---- functions being typed ---- */

/* The visible variables, the innermost first. Restoring Compiler.locals ends a block. */
typedef struct Local {
    Atom *name;
    Var *v;
    struct Local *up;
    int fdepth;
} Local;

/* The function whose body is being typed. It lives on the C stack of whoever types the body. */
typedef struct FnCtx {
    struct FnCtx *up; /* the function around a local one */
    Type *ret;
    bool is_static;
    bool in_loop;
    bool is_ctor;
    bool is_impl;     /* instance function of an abstract: `this` is TypingState.this_var */
    bool in_init;     /* no function at all but the initializer of a field */
    bool saw_return;  /* a return with a value was typed */
    bool loop_around; /* inline local function declared in a loop: break and continue may mean the
                        * loop of its call */
    int depth;        /* 1 for a field, one more for each function around it */
    Pos this_at;      /* where an initializer first asked for the object */
    TFunc *fn;
} FnCtx;

/* ---- source files ---- */

/* A folder that was looked into: root is the class path, at the folder below it as it was asked
 * for. */
typedef struct SeenDir {
    const char *root, *at, *dir;
    char **names; /* sorted */
    int n;
    int next; /* 1 + the index of the next one in the same slot, 0 at the end */
} SeenDir;

enum { SEEN_SLOTS = 512 };

typedef struct FoundFile {
    const char *path; /* where the file is */
    const char *rel;  /* the same without the class path */
    bool special;     /* Name.eval.hx or Name.macro.hx in place of Name.hx */
} FoundFile;

typedef struct FileLoader {
    /* Returns false when the file does not exist. Data comes from c->core->arena. */
    bool (*read)(void *ud, Compiler *c, const char *path, const char **text, size_t *len);
    void *ud;
    const char *const *dirs; /* folders it looks into, the last one first */
    int ndirs;
    /* The file with exactly this name. A loader that has it leaves the search in the folders to
     * find_file. */
    bool (*open)(void *ud, Compiler *c, const char *path, const char **text, size_t *len);
} FileLoader;

/* ---- expected types ---- */

typedef struct UPair {
    Type *a, *b;
} UPair;

/* What the place of an expression asks for. t belongs to W_TYPE. It guides inference only: the
 * result keeps its own type until the caller converts it with coerce(). */
typedef struct WithType {
    int k;
    Type *t;
    bool implicit; /* returned without a written "return", as in arrow functions */
} WithType;
#define WVAL ((WithType){.k = W_VALUE})
#define WNONE ((WithType){.k = W_NOVALUE})
#define WTYPE(x) ((WithType){.k = W_TYPE, .t = (x)})
enum {
    W_NOVALUE, /* a statement: the value is dropped */
    W_VALUE,   /* a value of any type */
    W_TYPE     /* a value for a place of type t */
};

/* ---- checks that wait ---- */

/* Checks that wait until every body is typed, see run_late_checks(). */
enum { LC_OVERLOADS, LC_ABSTRACT, LC_CASTS, LC_INTERFACE, LC_ACCESSOR, LC_FINALS };
typedef struct LateCheck {
    int k;     /* LC_* */
    int stage; /* higher stages come first */
    int at;    /* its number in the list */
    bool set;  /* LC_ACCESSOR: the setter, not the getter */
    Decl *d;
    Field *f, *g;
    Type *t, *own;
} LateCheck;

/* A typed body for flow.c. */
typedef struct FlowCheck {
    TExpr *body;
    Var *self; /* receiver of an abstract's function, or NULL */
    Scope *sc;
} FlowCheck;

/* A call that has to be inlined, see check_inlinable(). */
typedef struct InlineCheck {
    Field *f;
    Pos p;
    bool virt; /* a subclass could override it */
} InlineCheck;

/* A call on a receiver that the method may reassign, see note_receiver(). */
typedef struct ThisMod {
    Field *caller, *callee;
    Var *v; /* NULL when the receiver is a field */
    Pos p;
    bool self; /* the receiver is `this` of the caller */
} ThisMod;

typedef struct OpenMono {
    Type *m;
    Pos p;
} OpenMono;

typedef struct TypeValueUse {
    Decl *d;
    Pos p;
} TypeValueUse;

typedef struct GenericUse {
    Type *t;
    Pos p;
} GenericUse;

typedef struct BoundType {
    Type *t;
    const TypePath *path;
} BoundType;

/* Metadata added from outside to everything whose path matches. */
typedef struct GlobalMeta {
    const char *filter;
    Meta *meta;
    bool deep, types;
    int fields; /* 1 static, 2 of instances */
} GlobalMeta;

typedef struct Patch {
    const char *owner, *field;
    bool stat;
    CType *type; /* NULL removes the field */
} Patch;

typedef struct NsError {
    Pos p;
    const char *msg;
} NsError;

/* The argument of a Std.string call whose type was unknown there, and where it was written. */
typedef struct LateString {
    TExpr **at;
    Scope *sc;
    Type *this_type;
    Var *this_var;
    int depth;
    bool is_static;
} LateString;

typedef struct LateExt {
    Type *into, *from;
    Decl *d;
    Pos p;
} LateExt;

/* Each entry records one reversible change made while inferring a type. */
typedef struct TypeChange {
    enum { TC_BIND, TC_STRUCTURAL, TC_OPEN, TC_ADD_FIELD, TC_WRITABLE } kind;
    union {
        Type *mono;
        Field *member;
        Anon *shape;
    };
} TypeChange;

typedef VEC(Atom *) NullPlaces;

/* ---- the compiler ---- */

/* What surrounds the expression being typed. Code that changes a member for a part of an expression
 * puts it back after that part. When an error cuts that short, attempt() and recover() put back all
 * of them at once, so a new piece of such state belongs here. */
typedef struct TypingState {
    Type *this_type;
    Var *this_var;          /* abstract implementation receiver */
    Atom *arg_name;         /* argument being typed, NULL outside of calls */
    ExprVec *new_args;      /* arguments of the "new" whose type is being resolved */
    NullPlaces null_places; /* where null patterns look, see describe_subject_path */
    int null_pattern_count; /* null patterns seen in the switch being typed */
    int bypass;             /* open @:bypassAccessor marks */
    int trying;             /* calls of attempt() around the code being typed */

    /* how deep the work is nested */
    int depth_typing;       /* bodies and declarations being worked on inside each other */
    int importing;          /* imports, headers and signatures being worked on */
    int macro_depth;        /* nested macro calls */
    int generic_depth;      /* specializations being made inside each other */
    int struct_depth;       /* fields of structure types being loaded */
    int inline_depth;       /* calls of inline functions replaced inside each other */

    bool untyped;
    bool priv_access;       /* private fields may be used */
    bool eq_under;          /* equality looks through abstracts */
    bool arg_opt;           /* the argument being typed is optional */
    bool arg_shown;         /* errors now are about code inside of it, not about the call */
    bool in_default;        /* the default of a parameter is being typed */
    bool no_dyn_cast;       /* Dynamic does not unify with other types */
    bool folding;           /* an inline variable gets its value: matches and blocks count */
    bool fn_value_ok;       /* a function without a name may stand here as a statement */
    bool op_target;         /* the left of a compound assignment is being resolved */
    bool has_catch_all;     /* the switch being lowered has a branch for everything else */
    bool any_params;        /* fresh type parameters go without their constraints */
    bool reflect_expr;      /* Context.typeExpr sees syntax before simplification */
    bool splitting;         /* the inlined method belongs to an object that split.c takes apart */
} TypingState;

/* One compilation. A program with macros has two of them: `macro` compiles the code that runs
 * during the compilation, `main` leads back from there. */
struct Compiler {
    /* foundations */
    Core *k;
    int nfields; /* fields numbered so far */
    Arena *ar;
    AtomTable *at;
    Define *defs;
    FileLoader loader;
    int announced;     /* declarations that onAfterTyping has been told about */
    int turns;         /* source of Module.turn and Decl.made */
    struct Line *line; /* the declarations compile_all() is going through */

    /* macros */
    bool is_macro; /* this is the compiler of the macro side */
    Field *entry;  /* the static "main", once everything is typed */
    bool output;   /* the trees are as a generator gets them, see cross.c */
    const char *library; /* folder with the library of Haxe, for a program without a target */
    bool cross;          /* no target: the program is typed for macros and never runs */
    int looking;   /* modules loaded now are idle; nothing raises it at present */
    int wanted;    /* counts those that were needed later on */
    Compiler *macro, *main;
    struct Mac *mac;
    bool may_split;    /* split.c has not run yet */
    struct HxlVM *vm;

    /* modules and declarations */
    Module **mods; /* hash table by path */
    int nslots;
    Atom *absent[512]; /* see load_module */
    VEC(Module *) modlist;
    VEC(Module *) late_modules; /* loaded while importing was set, their fields are still to do */
    VEC(Decl *) decls;

    /* the types of the language */
    Decl *d_int, *d_float, *d_bool, *d_string, *d_void, *d_null, *d_array, *d_class, *d_enum;
    Decl *d_dynamic, *d_enumvalue, *d_ereg, *d_iterator, *d_iterable, *d_kviterator, *d_kviterable;
    Decl *d_any;
    Type *t_int, *t_float, *t_bool, *t_string, *t_void, *t_dyn;
    Module *root; /* StdTypes */

    /* unification */
    VEC(TypeChange) trail;                     /* what inference has settled, for trail_undo() */
    VEC(UErr) ue;                              /* last unification failure, innermost first */
    VEC(UPair) ustack, estack, vstack, astack; /* pairs being compared: recursive types end here */
    VEC(Type *) pr_monos; /* unknown types named in the current message; reset before each one */
    int next_mono, next_var;

    /* expression typing state */
    TypingState typing;
    Scope *sc;
    FnCtx *fn; /* NULL outside of functions and initializers */
    Local *locals;
    void *codegen;            /* the Gen of code.c, kept for bodies that are added later */
    VEC(Atom *) lost_names;   /* missing for a reason that is noted as an error already */
    bool bodies;              /* every signature is known, bodies are being typed */
    VEC(Field *) cast_fields; /* implicit casts being applied */

    /* the program and what macros have changed about it */
    bool init_done;        /* the calls given on the command line are over */
    const char *main_name; /* path of the main module */
    const char *found_at;  /* a loader may tell here where the file really is */
    SrcFile *given;        /* the program itself, when its text comes from memory */
    VEC(GlobalMeta) gmetas;
    VEC(Patch) patches;
    VEC(const char *) folders; /* added by macros */
    VEC(SeenDir) seen;         /* in the order of the visits */
    int seen_first[SEEN_SLOTS]; /* by the hash of SeenDir.at: 1 + the index, 0 at the end */
    const char *found_as;      /* with found_at: FoundFile.rel */
    bool catch_support;        /* VM needs to wrap arbitrary values at a catch site */
    bool prune_std;            /* eval DCE, disabled for library hosts */
    const struct BuildOptions *opt;
    VEC(NsError) ns_errors; /* null safety reports kept for macros */
    int hooks;              /* bit set of MacroEvent: 1 << event for each one macros listen to */

    /* more typing state */
    struct {
        Pos pos;
        const char *code, *text;
    } late;                 /* wrong typedefs, told after the mistakes in signatures */
    VEC(LateExt) late_ext;  /* structures extending a typedef that is still loading */

    /* what can only be decided later */
    VEC(LateCheck) late_checks;
    VEC(InlineCheck) inline_checks;
    VEC(FlowCheck) flows;
    VEC(Decl *) abs_cycles;   /* abstracts defined through themselves */
    VEC(ThisMod) this_mods;   /* calls on receivers that may be reassigned */
    VEC(OpenMono) open_monos; /* unknown types of variables, and those that gained fields */
    /* types of object literals; they take optional fields until their function ends */
    VEC(Anon *) literals;
    VEC(GenericUse) generic_types; /* uses of @:generic classes, see generic_finish() */
    VEC(BoundType) bound_types;    /* written types whose parameters have constraints to meet */
    VEC(TypeValueUse) type_values; /* abstracts used as values */
    VEC(Var *) open_vars;          /* locals of a type still unknown at their declaration */
    VEC(LateString) late_strings;
};

/* ---- events for macros ---- */

/* ORDER MACRO_EVENT: compilation events that macros can listen to.
 * A listener registers an event number with Context.hooked() in src/std/haxe/macro/Context.hx.
 * Compiler.hooks keeps one bit per number (1 << event) and macro_hook() calls the fire* function
 * that context.c lists under the same number. The numbers are written out because the Haxe side
 * repeats them: a new event needs all three places. */
typedef enum MacroEvent {
    /* onAfterTyping: every type is typed; again when a listener adds types */
    MACRO_AFTER_TYPING = 0,
    /* onGenerate: right before code generation */
    MACRO_GENERATE = 1,
    /* onAfterGenerate: the CLI defers it until main has run */
    MACRO_AFTER_GENERATE = 2,
    /* onTypeNotFound: the only event whose listener answers with a value */
    MACRO_TYPE_NOT_FOUND = 3,
    /* onAfterInitMacros: the calls given with --macro are over */
    MACRO_AFTER_INIT = 4,
    /* on_null_safety_report: receives Compiler.ns_errors */
    MACRO_NULL_SAFETY = 5
} MacroEvent;

/* Whether a macro has registered for the event. Ask before preparing costly arguments for
 * macro_hook(). */
static inline bool macro_listens(const Compiler *c, MacroEvent event) {
    return (c->hooks & 1 << event) != 0;
}

/* ---- errors ---- */

#define CA(c) (&(c)->k->arena)
#define ATOM(c, s) atom((c)->at, (s))

/* Reports an error of the program and leaves through the innermost TRY_BEGIN. An error below an
 * argument of a call also says which one. */
#define FAIL(c, code, ...) (NAME_ARGUMENT(c), hx_fail((c)->k, code, __VA_ARGS__))
#define NAME_ARGUMENT(c)                                                                           \
    ((c)->k->arg = (c)->typing.arg_name ? (c)->typing.arg_name->s : NULL,                          \
     (c)->k->arg_opt = (c)->typing.arg_opt, (c)->k->arg_shown = (c)->typing.arg_shown)

/* The same for a mistake that does not keep the code after it from being checked: notes the error
 * and returns, unless can_go_on() says no. */
#define FAIL_LATER(c, code, ...)                                                                   \
    (NAME_ARGUMENT(c), hx_describe((c)->k, code, __VA_ARGS__), go_on_or_leave(c))

/* The frame fr catches errors between the two. setjmp(fr.jb) belongs to the caller. Nothing of the
 * compiler is restored; attempt() does that. */
#define TRY_BEGIN(c, fr) ((fr).up = (c)->k->err, (c)->k->err = &(fr))
#define TRY_END(c, fr) ((c)->k->err = (fr).up)

/* ---- typeload.c: files, modules, declarations and signatures ---- */

/* setting up */
void comp_init(Compiler *c, Core *k, AtomTable *at, FileLoader loader, bool is_macro, bool cross,
               const char *library);
void comp_define(Compiler *c, const char *name, const char *value);

/* files */
bool load_file(Compiler *c, const char *path, const char **text, size_t *len); /* false: none */
bool find_file(Compiler *c, const char *file, FoundFile *out);
bool lists_folders(const Compiler *c);                    /* whether find_file() can be used */
const char *folder_name(Compiler *c, const char *folder); /* with a slash at the end */
bool hides_folder(Compiler *c, const char *folder);
bool is_library_file(const Compiler *c, const SrcFile *f); /* embedded or below Compiler.library */
void split_path(Compiler *c, Atom *path, Atom **pack, Atom **name);

/* modules */
Module *find_module(Compiler *c, Atom *path); /* NULL when it is not loaded; never loads */
void check_encoding(Compiler *c, SrcFile *f); /* refuses a source file that is not UTF-8 */
Module *load_module(Compiler *c, Atom *path, Pos p, bool required); /* NULL if missing, or fails */
/* Parses f and declares its types. NULL, in programs with macros only, when it holds a loaded
 * module again whose name differs in upper and lower case only. */
Module *add_module(Compiler *c, Atom *path, SrcFile *f, bool is_std, Pos from);
/* Types written by a macro: a new module, or more types for the one that has this path. */
Module *add_types(Compiler *c, Atom *path, SrcFile *f, ModuleDecl *ast, Pos p, bool own_scope);
void module_want(Compiler *c, Module *m);  /* an idle module is part of the program after all */
void module_ready(Compiler *c, Module *m); /* resolves the imports, once */
void check_std_names(Compiler *c);

/* names; all but find_module_type() and visible_type() may load modules */
static inline Module *scope_imports(const Scope *s) {
    return s->cls && s->cls->import_mod ? s->cls->import_mod : s->mod;
}
Decl *find_module_type(Module *m, Atom *name);                    /* NULL if missing */
Decl *visible_type(const Scope *s, const Atom *path);             /* NULL if missing */
Decl *load_type(Compiler *c, Atom *path, Pos p);                  /* full path, NULL if missing */
Decl *std_type(Compiler *c, const char *path);                    /* fails if missing */
Decl *resolve_name(Compiler *c, Scope *s, Atom *name, Pos p);     /* NULL if missing */
Module *resolve_module(Compiler *c, Scope *s, Atom *name, Pos p); /* NULL if missing */
/* NULL if missing; fails when the module is there but the type in it is not */
Decl *resolve_path(Compiler *c, Scope *s, const TypePath *tp, Pos p);
_Noreturn void fail_type_not_found(Compiler *c, Pos p, const char *path);
const char *suggest_name(Compiler *c, const char *want, Atom **names, int n);
bool same_type_path(Decl *d, const char *path);
Atom *atom_join(Compiler *c, Atom *a, const char *sep, Atom *b); /* b alone when a is empty */

/* written types */
Type *load_ctype(Compiler *c, Scope *s, CType *t);
Type *load_default_type(Compiler *c, TParam *p);
Type *load_tpath(Compiler *c, Scope *s, const TypePath *tp, bool allow_missing_params);
void load_type_params(Compiler *c, Scope *s, TPDecls *ast, TParams *out, const char *owner, Pos at);
void check_bounds(Compiler *c); /* the constraints of Compiler.bound_types */

/* declarations and their fields */
void ensure(Compiler *c, Decl *d, int phase);
Type *field_type(Compiler *c, Field *f); /* may type the body when no type is written */
bool has_untyped_body(const Field *f);
void build_waiting(Compiler *c); /* types that build macros still have to see */
Type *field_type_in(Compiler *c, Field *f, Type *owner); /* seen through an instance type */
Field *decl_static(Compiler *c, Decl *d, Atom *name);    /* NULL if missing */
Field *decl_member(Compiler *c, Decl *d, Atom *name);    /* NULL if missing */
/* Search a class, its parents and interfaces. owner receives the instance view that declares it.
 * NULL if missing. */
Field *class_field(Compiler *c, Type *inst, Atom *name, Type **owner);
bool field_is_physical(Field *f);
bool field_declared_extern(const Field *f);
bool names_operator(const Meta *m);
const char *accessor_name(AccKind a, bool read);

/* building blocks */
Scope *scope_new(Compiler *c, Module *m, Decl *d, Field *f, TPChain *tps);
TPChain *tp_push(Compiler *c, TParams *p, TPChain *up); /* up itself when p is empty */
Field *new_field(Compiler *c, Atom *name, Type *t, Pos p, FKind k);

/* the whole program */
void type_class(Compiler *c, Decl *d);       /* the bodies of one type */
void compile_all(Compiler *c, Module *main); /* all types, also those that turn up on the way */

/* ---- generic.c: specializations of @:generic ---- */

Decl *generic_class(Compiler *c, Type *t, Pos p); /* the class itself when it is not generic */
/* Parameters the arguments of a constructor have left open come from the expected type. */
void generic_constructor(Compiler *c, TExpr *e, Type *expected);
bool makes_generic_copy(Compiler *c, Type *t);
void check_specialization(Compiler *c, Type *source, Type *target, Pos p);
void generic_walk_field(Compiler *c, Field *f);
void generic_walk_class(Compiler *c, Decl *d);
void generic_finish(Compiler *c);

/* ---- typer.c: expressions and bodies ---- */

TExpr *type_expr(Compiler *c, Expr *e, WithType w);
TExpr *type_apart(Compiler *c, Expr *e, WithType w); /* its errors do not name the argument */
TExpr *body_expr(Compiler *c, Expr *e, WithType w);  /* the same, and its variables end with it */
void type_field_body(Compiler *c, Field *f);         /* once; returns at once while it is running */

/* literals and constants; the fold functions return NULL when there is no constant */
TExpr *type_integer_literal(Compiler *c, Expr *e);
Expr *format_string(Compiler *c, Expr *e);
TExpr *type_map_decl(Compiler *c, Expr *e, WithType w);
TExpr *const_of(Compiler *c, Field *f, Pos p); /* of an inline variable; NULL if not known yet */
TExpr *fold_const(Compiler *c, TExpr *e);
TExpr *fold_value(Compiler *c, TExpr *e); /* also through blocks and matches */
bool literal_const(Compiler *c, Field *f);
bool is_literal(const TExpr *e);
bool is_const_expr(TExpr *e); /* written as a constant; it may still not fold */
bool same_const(TExpr *a, TExpr *b);

/* statements and branches */
TExpr *type_for(Compiler *c, Expr *e);
/* Converts the branches el in place and returns their common type. */
Type *join_branches(Compiler *c, TExpr **el, int n, WithType w, Pos p);
void check_type_value(Compiler *c, Decl *d, Pos p); /* fails when d cannot be used as a value */
void check_static_init(Compiler *c, TExpr *e);

/* functions and constructors */

/* One candidate of an overloaded constructor: ctor_try() under attempt(). */
typedef struct CtorTry {
    ExprVec *args;
    Type *ft;
    Pos p;
    TExpr **out; /* the converted arguments */
    int n;
} CtorTry;
TExpr *type_new(Compiler *c, Expr *e, WithType w);
TExpr *construct(Compiler *c, Type *t, ExprVec *args, Pos p);
void ctor_try(Compiler *c, void *ud);
Field *find_ctor(Compiler *c, Type *t, Type **owner); /* own or inherited, NULL if missing */
void struct_init_ctor(Compiler *c, Decl *d);
bool has_initializers(Compiler *c, const Decl *d); /* rtti.c */
TExpr *ctor_closure(Compiler *c, Decl *d, Pos p);
TExpr *type_bind(Compiler *c, TExpr *e, Type *ft, ExprVec *args, Pos p);
void check_inlinable(Compiler *c, Field *f, Type *owner, Pos p);
/* What a value converted by one "from" of t looks like, NULL when it does not apply. */
Type *abstract_from_hint(Compiler *c, Type *t, AbsCast candidate);
TExpr *type_field_access(Compiler *c, TExpr *e, Atom *name, Pos p);

/* ---- access.c: typed nodes, names, fields and calls ---- */

/* nodes and variables */
TExpr *tx(Compiler *c, XKind k, Type *t, Pos p);
TExpr *tx_int(Compiler *c, int32_t v, Pos p);
TExpr *tx_bool(Compiler *c, bool v, Pos p);
TExpr *tx_str(Compiler *c, Atom *s, Pos p);
TExpr *tx_null(Compiler *c, Pos p);
TExpr *tx_local(Compiler *c, Var *v, Pos p);
TExpr *tx_binop(Compiler *c, int op, TExpr *a, TExpr *b, Type *t, Pos p);
TExpr *tx_block(Compiler *c, TExpr **v, int n, Type *t, Pos p);
TExpr *tx_static(Compiler *c, Field *f, Pos p);
TExpr *tx_call(Compiler *c, TExpr *f, TExpr **args, int n, Type *ret, Pos p);
Var *new_var(Compiler *c, Atom *name, Type *t, Pos p); /* not visible by its name */
Var *add_local(Compiler *c, Atom *name, Type *t, Pos p);
Var *add_arg(Compiler *c, Atom *name, Type *t, Pos p); /* no word about names already in use */
Var *lookup_local(Compiler *c, Atom *name);            /* NULL if missing */
/* Evaluate init once: the result reads the value, *decl receives its declaration or NULL. */
TExpr *temp_var(Compiler *c, TExpr *init, TExpr **decl);
TExpr *fixed_var(Compiler *c, TExpr *init, TExpr **decl); /* also keeps the value of a local */

/* A name or field before it is known whether it is read, written or called. */
typedef enum AccessKind {
    A_EXPR,
    A_FIELD,
    A_EXT, /* static extension */
    A_ABSARR,
    A_DYNFIELD,
    A_RESOLVE
} AccessKind;
typedef struct Acc {
    AccessKind k;
    TExpr *e; /* value, or host object (NULL for statics) */
    Field *f;
    Type *ft;    /* field type seen through the host */
    Type *owner; /* instance type that declares the field */
    Decl *od;
    TExpr *idx; /* A_ABSARR */
    Atom *name;
    bool super, impl;
    bool granted; /* writing has been checked already */
    int bypass;   /* 1 reading, 2 writing goes to the variable itself */
    Pos p, npos;
} Acc;
enum { MODE_GET, MODE_SET, MODE_CALL };

/* resolving; the bool functions return false for what does not exist */
bool find_ident(Compiler *c, Atom *name, Pos p, int mode, WithType w, Acc *out);
bool expected_ctor(Compiler *c, Expr *f, WithType w, Acc *out);
bool try_field(Compiler *c, TExpr *host, Atom *name, Pos p, Pos np, int mode, Acc *out);
Acc field_access(Compiler *c, TExpr *host, Atom *name, Pos p, Pos np, int mode); /* fails instead */
Acc type_access(Compiler *c, Expr *e, int mode, WithType w);
/* fails when @:bypassAccessor was not used */
void check_bypass_used(Compiler *c, Expr *e, int before);
Atom *suggest_field(Compiler *c, Type *t, const char *want);

/* reading, writing and calling what was resolved */
TExpr *acc_get(Compiler *c, Acc *a, WithType w);
TExpr *acc_call(Compiler *c, Acc *a, ExprVec *args, WithType w, Pos p);
TExpr *acc_set(Compiler *c, Acc *a, TExpr *v, Pos p);
TExpr *acc_set_expr(Compiler *c, Acc *a, Expr *v, Pos p);
/* The storage that is written, NULL when a function has to be called instead. The caller has to ask
 * check_final(). */
TExpr *acc_place(Compiler *c, Acc *a);
void check_final(Compiler *c, const TExpr *e);
void check_assignable(Compiler *c, TExpr *e);
void check_readable(Compiler *c, Acc *a); /* a variable changed in place is read as well */
bool can_access(Compiler *c, Decl *d, Field *f, Type *host);
void note_receiver(Compiler *c, Field *f, TExpr *self, Pos p); /* the method may change `this` */

/* indexing */
TExpr *array_access(Compiler *c, TExpr *host, TExpr *idx, Pos p);
TExpr *array_access_raw(Compiler *c, TExpr *h, TExpr *i, Type *t, Pos p);
/* host[idx], or host[idx] = val, by the @:arrayAccess methods of the abstract ht. */
TExpr *type_array_abs(Compiler *c, Type *ht, TExpr *host, TExpr *idx, TExpr *val, Pos p);
Type *indexed_class(Compiler *c, Type *t, bool itself); /* element type, NULL if not indexed */

/* calls */
/* Types and converts the arguments. The result may be longer than args; *n receives its length. */
TExpr **call_args(Compiler *c, ExprVec *args, Type *ft, int *n, Pos p, const char *what);
TExpr *call_value(Compiler *c, TExpr *fe, ExprVec *args, WithType w, Pos p);
TExpr *call_static(Compiler *c, Decl *d, const char *name, TExpr **args, int n, Pos p);
TExpr *bind_first(Compiler *c, TExpr *fe, TExpr *first, Type *ft, Pos p);
TExpr *impl_closure(Compiler *c, Acc *a);
TExpr *pos_infos(Compiler *c, Pos p);
bool pos_infos_type(Compiler *c, Type *t);
/* v itself, or a copy with the position when the operator function f ends with one. */
TExpr **add_pos(Compiler *c, Field *f, TExpr **v, int *n, Pos p);

/* Runs fn(c, ud) and catches its error. On failure the typing state and everything inferred since
 * are rolled back, and the diagnostic stays readable in c->k->diag. An error inside of another body
 * that fn has started to type is passed on: that body cannot be typed again. */
bool attempt(Compiler *c, void (*fn)(Compiler *, void *), void *ud);

/* Runs fn(c, ud), notes its error in c->k->errors and lets the caller go on; false after one. */
bool recover(Compiler *c, void (*fn)(Compiler *, void *), void *ud);
bool can_go_on(const Compiler *c); /* whether recover() catches anything here */
void go_on_or_leave(Compiler *c);  /* with the error in c->k->diag, see FAIL_LATER */
void add_errors(Core *k, Diags *list, const Diag *d); /* d and those that follow it */
/* FAIL with "text name" for a name that means nothing. One of c->lost_names is not shown. */
_Noreturn void fail_unknown(Compiler *c, const char *code, Pos p, const char *text,
                            const char *name);
/* Around the work on a declaration, which an error may not leave half done and forgotten. */
int begin_declaration(Compiler *c);
void end_declaration(Compiler *c, int trying);

/* Why the candidates of an overloaded call were turned down. */
typedef struct Refusals {
    Diag first;
    int n;
    bool differ;
} Refusals;
void note_refusal(Compiler *c, Refusals *r); /* after a failed attempt(); passes unknown names on */
_Noreturn void fail_no_overload(Compiler *c, Refusals *r, ExprVec *args, Pos p);

/* types */
bool is_void(Compiler *c, Type *t);
void check_value(Compiler *c, TExpr *e); /* fails for Void */
TExpr *type_type(Compiler *c, Decl *d, Pos p);
/* t with fresh unknowns for the parameters ps. *monos receives them; it may be NULL. */
Type *inst_params(Compiler *c, TParams *ps, Type *t, Type ***monos);
Type *inst_method(Compiler *c, Field *f, Type *owner);
const char *short_type(Compiler *c, Type *t);
const char *cur_method(Compiler *c); /* "" outside of methods */
Expr *typed_code(Compiler *c, TExpr *e);

/* ---- ops.c: conversions, common types and operators ---- */

/* unify_or_fail() and coerce() let everything pass in untyped code, the _raise forms do not.
 * Outside of arguments the first two note a mismatch and return. */
void unify_or_fail(Compiler *c, Type *a, Type *b, Pos p);
void unify_or_raise(Compiler *c, Type *a, Type *b, Pos p);
void unify_pattern(Compiler *c, Type *a, Type *b, Pos p);
_Noreturn void unify_fail(Compiler *c, Type *a, Type *b, Pos p);
char *unify_message(Compiler *c, const char **code);  /* reads Compiler.ue */
const char *arg_note(Compiler *c);                    /* "" outside of calls */
TExpr *coerce(Compiler *c, TExpr *e, Type *t, Pos p); /* unify with implicit casts */
TExpr *coerce_raise(Compiler *c, TExpr *e, Type *t, Pos p);
bool can_coerce(Compiler *c, TExpr *e, Type *t, TExpr **out); /* infers nothing when false */
TExpr *coerce_plain(Compiler *c, TExpr *e, Type *t, Pos p);
TExpr *cast_expr(Compiler *c, TExpr *e, Type *t, Pos p);
/* What a multi type abstract becomes, NULL while a parameter that decides is unknown. */
Type *multi_type(Compiler *c, Type *t, Field **via);
Type *user_abstract(Compiler *c, Type *t); /* NULL unless an abstract, not one of the language */

/* the smallest common type of several values */
Type *min_type(Compiler *c, TExpr **el, int n, Pos p, bool array);
Type *min_type_opt(Compiler *c, TExpr **el, int n); /* NULL when there is none */
TExpr *coerce_min(Compiler *c, TExpr *e, Type *t, Pos p);

/* operators */
TExpr *type_unop(Compiler *c, Expr *e, WithType w);
TExpr *type_binop(Compiler *c, Expr *e, WithType w);
TExpr *binop_typed(Compiler *c, int op, TExpr *a, TExpr *b, WithType w, Pos p);
TExpr *null_coal(Compiler *c, TExpr *a, TExpr *b, WithType w, Pos p);

/* values as text */
TExpr *to_string(Compiler *c, TExpr *e);
TExpr *own_string(Compiler *c, TExpr *e); /* e itself unless an abstract with a toString() */
void string_arg(Compiler *c, TExpr **at);
void run_late_strings(Compiler *c);

/* ---- types.c ---- */

void note_unify_error(Compiler *c, UErrKind k, Type *a, Type *b, Atom *name, const char *s, int i,
                      int n);

/* ---- match.c: switch and patterns ---- */

TExpr *type_switch(Compiler *c, Expr *e, WithType w);
TExpr *type_match(Compiler *c, Expr *subject, Expr *pat, Pos p);
bool has_enum_match(Compiler *c, Type *t);
Expr *typed_literal(Compiler *c, TExpr *t); /* NULL for anything but a constant */

/* ---- check.c: whole declarations ---- */

void check_decl(Compiler *c, Decl *d);
void check_types_done(Compiler *c); /* what needs every loaded type */
void run_late_checks(Compiler *c);
void check_overriding(Compiler *c, Field *f);
void check_final_vars(Compiler *c, Decl *d);
void add_final_check(Compiler *c, Decl *d);
void check_setter(Compiler *c, Field *f); /* fails when the setter of a property does not fit it */
bool same_overload_args(Compiler *c, Field *f1, Type *t1, Field *f2, Type *t2);
bool is_enum_abstract(Compiler *c, Type *t, Decl **out); /* out may be NULL */
bool is_generic_param(Compiler *c, Decl *d);
TExpr *new_param(Compiler *c, Type *t, TExpr **args, int n, Pos p);
/* The first return that is not at the end, NULL when there is none. */
TExpr *find_early_return(TExpr *e, bool last);
bool tx_has_effect(Compiler *c, TExpr *e); /* it does more than give a value */

/* ---- flow.c: control flow and walking through typed trees ---- */

void missing_return(Compiler *c, TExpr *e, Type *ret); /* fails when a path ends without a value */
void check_flow(Compiler *c, TExpr *body, Var *abs_this);
void check_flows(Compiler *c); /* all of Compiler.flows */
void check_inlined_voids(Compiler *c);
bool dead_end(Compiler *c, TExpr *e); /* e never gives a value */
int case_count(TExpr *e);
TExpr *case_child(TExpr *e, int i);

/* Declared free of effects with @:pure. What a member says about itself comes before what its class
 * says. */
static inline bool pure_field(const Field *q) {
    const Meta *m = meta_find(q->meta, ":pure");
    if (!m && q->owner->k == D_CLASS)
        m = meta_find(q->owner->meta, ":pure");
    if (!m)
        return false;
    return !m->params.n || (m->params.n == 1 && m->params.v[0]->k == E_IDENT &&
                            !strcmp(m->params.v[0]->name->s, "true"));
}

/* Every pass over a typed tree uses these two. Some children are NULL. The body of a function is no
 * child of it. */
static inline int child_count(TExpr *e) {
    return 3 + e->nargs + (e->k == X_SWITCH || e->k == X_TRY ? case_count(e) : 0);
}
static inline TExpr *iter_children(TExpr *e, int i) {
    if (i < 3)
        return i == 0 ? e->a : i == 1 ? e->b : e->c;
    return i - 3 < e->nargs ? e->args[i - 3] : case_child(e, i - 3 - e->nargs);
}

/* ---- nullsafe.c ---- */

TFunc *inlined_function(const TExpr *callee); /* flow.c: what replaces a call, or NULL */
void check_null_safety(Compiler *c);

/* ---- warn.c: warnings and how messages are shown ---- */

void note(Core *k, bool warning, const char *code, Pos p, const char *text);
void warn(Compiler *c, const Scope *s, const char *code, Pos p, const char *fmt, ...);
void warn_used(Compiler *c, const Field *f, Pos p);
void check_deprecated(Compiler *c);
void check_analyzer_options(Compiler *c);
void classic_message(Buf *b, Pos p, const char *prefix, const char *message);
void show_notes(const Core *k, Buf *b);

/* ---- cross.c and split.c: the program as a generator gets it ---- */

Type *chosen_class(Compiler *c, Type *t);
TExpr *shorten_tree(Compiler *c, TExpr *e);
void split_objects(Compiler *c, TExpr *fn);
bool waits_for_split(Compiler *c, const TExpr *call);

/* ---- context.c and macro.c: macros ---- */

/* context.c: running the macros of the program */
void macro_init(Compiler *c, const char *call); /* a call named on the command line */
bool macro_hook(Compiler *c, MacroEvent event, Atom *name);
const char *impl_class_path(Compiler *c, Decl *d);
Meta **ensure_impl_meta(Compiler *c, Decl *d); /* of the class with the functions of an abstract */
void add_implied_ctor(Compiler *c, Decl *d);   /* the constructor a class has without writing one */
TExpr *copy_for_place(Compiler *c, TExpr *e, Var *v, TExpr *value);
TExpr *inlined_call(Compiler *c, TExpr *e); /* what stands for the call e, NULL when it stays */
bool is_never_null(Compiler *c, Type *t);
bool is_made_string(Compiler *c, const TExpr *e, const TExpr *operand);
TExpr *inlined_ctor(Compiler *c, TExpr *made, TExpr *self); /* X_NEW as assignments to self */
void macro_build(Compiler *c, Decl *d, Scope *s);
Type *macro_type_call(Compiler *c, Decl *d, Expr *arg, Scope *s, Pos p);
Type *macro_generic(Compiler *c, Decl *d, Type *t, Type **rest, int nrest, Scope *s, Pos p);
Expr *macro_expand(Compiler *c, Field *f, ExprVec *args, TExpr *this_e, WithType w, Pos p);
TExpr *macro_call(Compiler *c, Field *f, ExprVec *args, TExpr *this_e, WithType w, Pos p);
bool macro_has_body(Compiler *c, Decl *d, const Field *f);
/* A module with macros has to be valid for the macro context even if nobody calls them. */
void macro_require(Compiler *c, Decl *d, Pos p);

/* macro.c: code as a value */
TExpr *type_macro_quote(Compiler *c, Expr *e, WithType w);
Expr *macro_pattern(Compiler *c, Expr *e);
Atom *as_written(Compiler *c, Expr *e); /* a number with its separators */

/* ---- other files ---- */

/* code.c: the types as the program sets them up */
Decl **decl_order(Compiler *c, int *n);

/* os.c */
long os_names(const char *path, char *names, size_t cap);
bool os_lists(void);

/* rtti.c */
void add_rtti(Compiler *c);
const char *expr_text(Compiler *c, Expr *e);

/* stdlib.c; std_path() gives the files of the built-in library in order, then NULL */
const char *std_source(const char *path, size_t *len);
const char *std_path(size_t i);

#endif
