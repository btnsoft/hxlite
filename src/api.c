/* Public embedding interface: life of a VM, compilation and starting a program. The command line
 * shares the driver through driver.h. Calls and values that cross the border are in host.c.
 *
 * hxl_build_with() turns source text into the program of a VM. Its stages stand in order in
 * build_program(). Two kinds of failure end a build early, each with a setjmp() of its own there:
 *   Mem.oom       a failed allocation anywhere: everything goes, the VM is left without a program
 *   Core.err      a diagnostic, raised by FAIL: it is formatted, then the normal cleanup follows
 *
 * Owners. Job (syntax, types, typed trees) ends with the build. VM.code (bytecode, classes, names
 * of the program) lives until the next build. VM.sub, the machine that runs macros, is created on
 * demand and released by mac_release() on every way out. */
#include "driver.h"
#include "macro.h"

#include <stdio.h>
#include <stdlib.h>

HxlVM *hxl_new(void) {
    HxlVM *vm = calloc(1, sizeof *vm);
    if (!vm)
        return NULL;
    mem_init(&vm->mem);
    MemJump jb;
    vm->mem.oom = &jb;
    if (mem_setjmp(jb)) {
        mem_free_all(&vm->mem);
        free(vm);
        return NULL;
    }
    vm->at = &vm->atoms;
    atoms_init(vm->at, &vm->mem);
    lex_keywords(vm->at);
    arena_init(&vm->code, &vm->mem);
    vm_init(vm);
    vm->mem.oom = NULL;
    return vm;
}

/* Does nothing while the VM is in use further up the C stack. */
void hxl_free(HxlVM *vm) {
    if (vm_closed(vm) || vm->busy || vm->building)
        return;
    mac_release(vm);
    vm_release(vm);
    mem_free_all(&vm->mem);
    free(vm);
}

const char *hxl_error(const HxlVM *vm) {
    if (!vm)
        return "No virtual machine";
    return vm->diag;
}

/* ---- compilation: helpers ---- */

/* Interned names cache their string object (Atom.rt), which lives on the heap of one VM. The cache
 * has to go whenever that heap does, or when the other VM of a build takes over. */
static void clear_atom_strings(VM *vm) {
    for (uint32_t i = 0; vm->at->slots && i <= vm->at->mask; i++) {
        for (Atom *a = vm->at->slots[i]; a; a = a->next)
            a->rt = NULL;
    }
}

/* Drops the old program with all its values; host functions, sources and defines stay. */
static void reset_program(VM *vm) {
    /* first everything that keeps a value alive */
    refs_clear(vm);
    threads_drop(vm);
    vm_restore_frames(vm, 0);
    vm_stack_trim(&vm->mem);
    vm->ntemps = 0;
    vm->exc = NULLV;
    vm->exc_file = NULL;
    vm->ntrace = 0;
    memset(&vm->pr, 0, sizeof vm->pr);
    for (int i = 0; i < vm->nhosts; i++)
        vm->hosts[i].late = false;
    clear_atom_strings(vm);
    /* then the values, and last the classes and bytecode that they point to */
    bool stress = vm->gc_stress;
    vm->gc_stress = false;
    vm_gc(vm);
    mem_drop_arrays(&vm->mem);
    vm->gc_stress = stress;
    arena_free(&vm->code);
}

/* Appends one error. `fallback` names the file for one without a place, or is NULL. */
static void show_error(VM *vm, const Core *k, Buf *b, const Diag *d, const char *fallback) {
    SrcFile *f = d->pos.f;
    int lo = d->pos.lo;
    /* a place in interpolated code is shown in the file that contains the literal */
    while (f && f->outer) {
        lo = f->shift + (f->within ? lo : 0);
        f = f->outer;
    }
    if (k->classic || (!f && lo < 0 && vm->invocation)) {
        classic_message(b, d->pos, "", d->msg ? d->msg : "");
    } else {
        if (f)
            buf_printf(b, "%s:%d:%d: ", f->path, src_line(f, lo), src_col(f, lo));
        else if (fallback)
            buf_printf(b, "%s:1:1: ", fallback);
        buf_printf(b, "error[%s] %s", d->code, d->msg ? d->msg : "");
    }
}

/* Makes the errors of k the error of the VM, in the order they were found. What macros had to say
 * follows them. */
static void format_errors(VM *vm, const Core *k, const char *fallback, Buf *notes) {
    Buf b;
    buf_init(&b, &vm->mem);
    for (int i = 0; i < k->errors.n; i++) {
        if (i)
            buf_putc(&b, '\n');
        show_error(vm, k, &b, &k->errors.v[i], fallback);
    }
    if (notes->n) {
        buf_putc(&b, '\n');
        buf_put(&b, notes->s, notes->n - 1);        /* without the last line break */
    }
    set_error(vm, buf_cstr(&b));
    buf_free(&b);
}

/* "pack/Main.hx" names the module pack.Main */
static Atom *module_name_of(VM *vm, const char *file) {
    Buf b;
    buf_init(&b, &vm->mem);
    size_t n = strlen(file);
    if (n > 3 && !strcmp(file + n - 3, ".hx"))
        n -= 3;
    for (size_t i = 0; i < n; i++)
        buf_putc(&b, file[i] == '/' || file[i] == '\\' ? '.' : file[i]);
    Atom *a = atom_n(vm->at, b.n ? b.s : "", b.n);
    buf_free(&b);
    return a;
}

/* Shows the warnings collected so far and forgets them. */
static void flush_notes(VM *vm, Core *k) {
    Buf notes;
    buf_init(&notes, &vm->mem);
    show_notes(k, &notes);
    if (notes.n && vm->out)
        vm->out(vm->out_ud, notes.s, notes.n, 2);
    else if (notes.n)
        fwrite(notes.s, 1, notes.n, stderr);
    buf_free(&notes);
    k->notes.n = 0;
}

/* ---- compilation: stages ----
 *
 * Every function here runs under both recovery points of hxl_build_with() and may leave through
 * either. None of them has anything to undo: what they allocate belongs to the Job, to VM.code or
 * to VM.sub. A Buf that a jump leaves behind stays known to VM.mem and goes with the VM at the
 * latest. */

/* Everything a build borrows from its caller. */
typedef struct BuildInput {
    const char *file;         /* names the main module, NULL for a build of macros only */
    const char *shown;        /* how messages call the file */
    const char *src;
    size_t len;
    const FileLoader *loader; /* or NULL */
    const BuildOptions *opt;  /* or NULL */
} BuildInput;

/* Prepares c and the defines. Settings that depend on a define are read here, before a macro can
 * change it. Returns the path of the main module or NULL. */
static Atom *set_up_compiler(VM *vm, Core *k, Compiler *c, const BuildInput *in) {
    const BuildOptions *opt = in->opt;
    FileLoader none = {0};
    /* A macro-only HXML step has a compiler context and no source module. */
    SrcFile *source = in->file ? src_new(&k->arena, in->shown, in->src, in->len) : NULL;
    if (in->file && strcmp(in->shown, in->file))
        source->asked = arena_strndup(&k->arena, in->file, strlen(in->file));
    comp_init(c, k, vm->at, in->loader ? *in->loader : none, false, opt && opt->no_target,
              opt ? opt->library : NULL);
    c->vm = vm;
    Atom *path = in->file ? module_name_of(vm, in->file) : NULL;

    for (int i = 0; opt && i < opt->ndefines; i++) {
        const char *define = opt->defines[i], *eq = strchr(define, '=');
        if (eq)
            comp_define(c, arena_strndup(&k->arena, define, (size_t)(eq - define)), eq + 1);
        else
            comp_define(c, define, "1");
    }
    c->given = source;
    c->opt = opt;
    bool from_cli = opt && opt->cli_args;
    k->classic =
        from_cli && define_get(c->defs, ATOM(c, "message.reporting")) == ATOM(c, "classic");
    c->prune_std = from_cli && define_get(c->defs, ATOM(c, "dce")) == ATOM(c, "std");
    c->main_name = path && !(opt && opt->module_only) ? path->s : NULL;
    for (int i = 0; opt && i < opt->nresources; i++) {
        const InputResource *r = &opt->resources[i];
        resource_store(vm, r->name, r->data, r->length);
    }
    return path;
}

/* The calls given with --macro, before any module of the program is loaded. */
static void run_initial_macros(Compiler *c, const BuildOptions *opt) {
    for (int i = 0; opt && i < opt->nmacros; i++)
        macro_init(c, opt->macros[i]);
    c->init_done = true;        /* already for those who wait for it */
    macro_hook(c, MACRO_AFTER_INIT, NULL);
}

/* Loads the main module, if there is one, and the others asked for. *main receives the type with
 * the name of the main module, NULL without one. */
static Module *load_modules(Compiler *c, Atom *path, const BuildOptions *opt, Decl **main) {
    /* an initial macro may have asked for the main module already */
    Module *m = path ? find_module(c, path) : NULL;
    if (path && !m) {
        check_encoding(c, c->given);
        m = add_module(c, path, c->given, false, (Pos){0});
    }
    for (int i = 0; m && i < m->types.n; i++) {
        if (m->types.v[i]->name == m->name)
            *main = m->types.v[i];
    }
    /* Keep the CLI's usual set of types visible to reflection. Embedded
       programs load logging through type_trace and wrappers through type_try. */
    if ((opt && opt->cli_args) || define_get(c->defs, ATOM(c, "hxl_preload_std"))) {
        c->catch_support = true;
        std_type(c, "haxe.Exception");
        if (!c->cross) {
            std_type(c, "haxe.ValueException");
            std_type(c, "haxe.Log");
        }
    }
    if (m)
        module_ready(c, m);
    for (int i = 0; opt && i < opt->nmodules; i++) {
        Module *extra = load_module(c, atom(c->at, opt->modules[i]), (Pos){0}, true);
        module_ready(c, extra);
    }
    return m;
}

/* Types every body. onAfterTyping runs again with the new types as long as its listeners add some,
 * and not at all once there is an error. */
static void type_program(Compiler *c, Module *m) {
    Core *k = c->k;
    compile_all(c, m);
    check_types_done(c);
    int seen = -1;
    while (macro_listens(c, MACRO_AFTER_TYPING) && !k->errors.n && seen != c->decls.n) {
        seen = c->decls.n;
        macro_hook(c, MACRO_AFTER_TYPING, NULL);
        c->announced = seen;
        compile_all(c, m);
        check_types_done(c);
    }
}

/* Ends the build when there are errors that it went on after. */
static void stop_after_errors(Compiler *c) {
    Core *k = c->k;
    if (!k->errors.n)
        return;
    k->diag = k->errors.v[0];
    hx_rethrow(k);
}

/* Checks that need the whole typed program, and one without mistakes. */
static void check_program(Compiler *c) {
    check_std_names(c);
    check_null_safety(c);
    check_flows(c);
    check_inlined_voids(c);
}

/* Whether onAfterGenerate waits until main has run, as the CLI wants it for a program it starts. */
static bool defers_after_generate(const Compiler *c, const BuildOptions *opt) {
#ifdef HXL_SINGLE_FILE
    (void)c;
    (void)opt;
    return false;
#else
    return opt && opt->ran_main && macro_listens(c, MACRO_AFTER_GENERATE);
#endif
}

/* Copies the final defines, whose text ends with the build, into the program. */
static void store_defines(VM *vm, const Compiler *c) {
    Program *program = &vm->pr;
    for (Define *d = c->defs; d; d = d->next)
        program->nflags += 2;
    program->flags =
        arena_alloc(&vm->code, sizeof *program->flags * (size_t)program->nflags);
    int n = 0;
    for (Define *d = c->defs; d; d = d->next) {
        program->flags[n++] = arena_strndup(&vm->code, d->name->s, d->name->len);
        program->flags[n++] = arena_strndup(&vm->code, d->value->s, d->value->len);
    }
}

/* The declaration whose static main() starts the program, NULL when none is wanted. `type` is the
 * one that load_modules() has found. A missing main() is no error until the program is started. */
static Decl *find_entry_point(VM *vm, Compiler *c, Module *m, Decl *type) {
    if (!c->main_name)
        return NULL;
    Atom *name = atom(vm->at, "main");
    Decl *main = type;
    /* A module-level entry point does not access the type of the same name. */
    if (m->statics && decl_static(c, m->statics, name))
        main = m->statics;
    else if (main && main->flags & DF_PRIVATE)
        FAIL(c, "PRIVATE_ACCESS", vm->invocation ? ((Pos){NULL, -1, -1}) : main->npos,
             "Cannot access private type %s in module %s", main->name->s, m->path->s);

    Field *f = main && main->k == D_CLASS ? decl_static(c, main, name) : NULL;
    if (!f || (f->kind == F_METHOD && f->meth == M_MACRO))
        return main;
    Type *t = ty_follow(c, field_type(c, f));
    if (t->k != TY_FUN || t->fn.n)
        FAIL(c, "INVALID_DECLARATION", main->pos, "Invalid -main : %s has invalid main function",
             m->path->s);
    Type *ret = ty_follow(c, t->fn.ret);
    if (!(ret->k == TY_INST && ret->i.d == c->d_void) && ret->k != TY_MONO)
        FAIL(c, "TYPE_MISMATCH", f->npos,
             "Return type of main function should be Void (found %s)", ty_str(c, ret));
    return main;
}

/* Generates the bytecode. The program counts as compiled only once all of it is verified. */
static void generate_program(VM *vm, Compiler *c, Decl *main) {
    generate(c, vm, main);
    const char *bad = verify_program(vm, &vm->pr);
    if (bad)
        FAIL(c, "INTERNAL", (Pos){0}, "%s", bad);
    vm->pr.compiled = true;
}

#ifndef HXL_SINGLE_FILE
/* Starts the finished program in the middle of the build, then tells onAfterGenerate. Returns
 * whether main() succeeded; if not, or if it called Sys.exit, the listeners are not told. */
static bool run_main_before_macros(VM *vm, Compiler *c) {
    *c->opt->ran_main = true;
    vm->building = false;
    bool done = hxl_main(vm);
    vm->building = true;
    /* The two VMs share interned names, never their heap strings. */
    clear_atom_strings(vm);
    if (done && !vm->exiting) {
        macro_hook(c, MACRO_AFTER_GENERATE, NULL);
        flush_notes(vm, c->k);
    }
    mac_release(vm);
    return done;
}
#endif

/* The whole way from source text to a verified program, from top to bottom. The result is false
 * only when the program has run already and failed; every error of the build itself longjmps. */
static bool build_program(VM *vm, Core *k, Compiler *c, const BuildInput *in) {
    const BuildOptions *opt = in->opt;
    Atom *path = set_up_compiler(vm, k, c, in);
    run_initial_macros(c, opt);

    Decl *main = NULL;
    Module *m = load_modules(c, path, opt, &main);
    type_program(c, m);
    stop_after_errors(c);
    check_program(c);
    stop_after_errors(c);

    main = find_entry_point(vm, c, m, main);
    c->entry = main ? decl_static(c, main, ATOM(c, "main")) : NULL;
    if (opt && opt->no_target && !c->entry) {
        vm->pr.no_main = explain_missing_entry(c, &vm->code, main);
        if (vm->pr.no_main) {
            flush_notes(vm, k);
            mac_release(vm);
            return true;
        }
    }

    if (c->cross)
        prepare_for_output(c);
    macro_hook(c, MACRO_GENERATE, NULL);
    bool deferred = defers_after_generate(c, opt);
    if (c->cross)
        finish_for_output(c);
    if (!deferred)
        macro_hook(c, MACRO_AFTER_GENERATE, NULL);

    /* No macro runs from here on, unless one is deferred. */
    add_rtti(c);
    store_defines(vm, c);
    check_deprecated(c);
    check_analyzer_options(c);
    flush_notes(vm, k);
    if (deferred)
        clear_atom_strings(vm);
    else
        mac_release(vm);

    if (opt && opt->no_target)
        return true;
    generate_program(vm, c, main);
#ifndef HXL_SINGLE_FILE
    if (deferred)
        return run_main_before_macros(vm, c);
#endif
    return true;
}

/* Turns the errors of a build into the error of the VM. The one that ended it is in Core.diag. */
static void report_failed_build(VM *vm, Core *k, const char *file) {
    Buf notes;
    buf_init(&notes, &vm->mem);
    show_notes(k, &notes);
    mac_release(vm);
    add_errors(k, &k->errors, &k->diag);
    format_errors(vm, k, file, &notes);
    buf_free(&notes);
    vm->gc_off = false;
}

/* What lives as long as one build. It is on the heap, where the outer recovery can find it. */
typedef struct Job {
    Core core;
    ErrFrame top;
} Job;

/* The driver behind hxl_compile() and the command line. Replaces the program of the VM. When the
 * build fails the VM is left without one, the result is false and hxl_error() tells why.
 *
 * C17 7.13.2.1: a local that is changed between setjmp() and longjmp() is lost unless it is
 * volatile. `job` is, because the outer recovery reads it. The inner one reads j, c and ok: j and
 * c are set before its setjmp(), and nothing jumps once ok has been assigned behind it. */
bool hxl_build_with(VM *vm, const char *file, const char *src, size_t len, const FileLoader *loader,
                    const BuildOptions *opt) {
    vm->diag = NULL;
    MemJump jb;
    vm->mem.oom = &jb;
    vm->building = true;
    Job *volatile job = NULL;       /* set while there is one to free */
    if (mem_setjmp(jb)) {
        /* Out of memory, at any point below. Nothing here may allocate. */
        vm->building = false;
        vm->mem.oom = NULL;
        vm->mem.fail_after = -1;
        threads_drop(vm);
        vm->gc_off = false;
        vm->pr.compiled = false;
        mac_release(vm);
        if (job) {
            arena_free(&((Job *)job)->core.arena);
            mem_free(&vm->mem, (void *)job);
        }
        mem_drop_scratch(&vm->mem, 0);
        vm->diag = out_of_memory;
        return false;
    }

    reset_program(vm);
    vm->exiting = false;
    vm->eval_error = NULL;
    const char *shown = opt && opt->shown ? opt->shown : file;
    if (shown)
        vm->pr.file = arena_strndup(&vm->code, shown, strlen(shown));

    Job *j = mem_alloc(&vm->mem, sizeof *j);
    memset(j, 0, sizeof *j);
    j->core.mem = &vm->mem;
    j->core.atoms = vm->at;
    arena_init(&j->core.arena, &vm->mem);
    job = j;
    j->core.err = &j->top;
    Compiler *c = ANEW(&j->core.arena, Compiler);
    const BuildInput in = {file, shown, src, len, loader, opt};

    bool ok = false;
    if (mem_setjmp(j->top.jb) == 0)
        ok = build_program(vm, &j->core, c, &in);
    else
        report_failed_build(vm, &j->core, file);

    /* Use the final defines even if a macro changed them or typing failed. */
    if (opt && opt->message_modes) {
        opt->message_modes->reporting = define_get(c->defs, ATOM(c, "message.reporting"));
        opt->message_modes->log_format = define_get(c->defs, ATOM(c, "message.log_format"));
    }
    job = NULL;
    arena_free(&j->core.arena);
    mem_free(&vm->mem, j);
    vm->mem.oom = NULL;
    vm->building = false;
    return ok;
}

bool hxl_compile(HxlVM *vm, const char *filename, const char *source, size_t length) {
    if (vm_closed(vm))
        return false;
    if (!filename || !*filename || (!source && length)) {
        set_error(vm, "hxl_compile needs a file name and source text");
        return false;
    }
    if (vm->busy || vm->building) {
        set_error(vm, vm->busy ? "The program cannot be replaced while it runs"
                               : "Another program is being compiled");
        return false;
    }
    vm->steps = 0;
    FileLoader given = {.read = host_source, .ud = vm};
    const BuildOptions options = {
        .defines = (const char *const *)vm->defines,
        .ndefines = vm->ndefines,
    };
    if (!vm->nrefs)
        return hxl_build_with(vm, filename, source ? source : "", length, &given, &options);

    /* the text may be a string or a blob of the program that goes away first */
    const size_t n = strlen(filename) + 1;
    char *copy = length < SIZE_MAX - n ? malloc(n + length) : NULL;
    if (!copy) {
        vm->diag = out_of_memory;
        return false;
    }
    memcpy(copy, filename, n);
    if (length)
        memcpy(copy + n, source, length);
    bool ok = hxl_build_with(vm, copy, copy + n, length, &given, &options);
    free(copy);
    return ok;
}

/* ---- running ---- */

/* An error of the macro interface speaks about the place it carries. Returns false, and writes
 * nothing, when v is something else. f is the source that the exception came from, or NULL. */
static bool report_macro_error(VM *vm, Buf *b, Value v, SrcFile *f) {
    if (!is_obj(v, O_INST) || strcmp(AS(Inst, v)->cls->name->s, "haxe.macro.Error"))
        return false;
    Value pos, file, min, text;
    if (!vm_get_field(vm, v, atom(vm->at, "pos"), &pos) || pos.t == V_NULL)
        return false;
    if (!vm_get_field(vm, pos, atom(vm->at, "file"), &file) || !is_obj(file, O_STR))
        return false;
    if (!vm_get_field(vm, pos, atom(vm->at, "min"), &min) || min.t != V_INT)
        return false;
    if (!vm_get_field(vm, v, atom(vm->at, "__message"), &text) || !is_obj(text, O_STR))
        return false;

    int offset = min.u.i;
    buf_printf(b, "%s:", AS(Str, file)->s);
    bool in_file = f && !strcmp(f->path, AS(Str, file)->s);
    if (in_file && offset >= 0 && offset <= (int)f->len) {
        /* only the line table is left of the source by now */
        buf_printf(b, "%d:%d: ", src_line(f, offset), offset - src_line_start(f, offset) + 1);
    }
    buf_put(b, AS(Str, text)->s, AS(Str, text)->len);
    return true;
}

static Pos trace_position(const struct TraceItem *item) {
    return (Pos){item->p->file, item->pos, item->end};
}

/* Appends the text for vm->exc, which nobody caught, and clears it. May run a toString() of the
 * program; if that fails the text is left out. */
void vm_report(VM *vm, Buf *b) {
    if (vm->eval_error) {
        buf_printf(b, "%s", vm->eval_error);
        vm->eval_error = NULL;
        return;
    }
    Value v = vm->exc;
    vm->exc = NULLV;
    SrcFile *f = vm->exc_file;
    if (report_macro_error(vm, b, v, f))
        return;

    /* Only classic diagnostics retain source ranges. A native has no range of its own. */
    int count = vm->ntrace;
    bool classic = count && vm->trace[0].p->ends;
    int first_caller = classic && vm->exc_native ? 0 : 1;
    if (f && !classic)
        buf_printf(b, "%s:%d: ", f->path, src_line(f, vm->exc_at));

    /* An object's toString() can throw and catch another exception, replacing vm->trace.
     * Keep the original frames for this report. Plain strings need no copy. */
    const struct TraceItem *trace = vm->trace;
    struct TraceItem *saved = NULL;
    if (count && v.t == V_OBJ && !is_obj(v, O_STR)) {
        size_t bytes = (size_t)count * sizeof *saved;
        saved = mem_temp(&vm->mem, bytes);
        memcpy(saved, trace, bytes);
        trace = saved;
    }
    Str *s = NULL;
    ROOT(vm, v);
    bool ok = to_str(vm, v, &s);
    vm->ntemps--;
    vm->exc = NULLV;
    if (classic) {
        Pos pos = first_caller ? trace_position(trace) : (Pos){0};
        classic_message(b, pos, "Uncaught exception ", ok ? s->s : "");
    } else {
        buf_puts(b, "Uncaught exception ");
        if (ok)
            buf_put(b, s->s, s->len);
    }
    for (int i = first_caller; i < count; i++) {
        Pos pos = trace_position(&trace[i]);
        buf_putc(b, '\n');
        if (classic)
            classic_message(b, pos, "", "Called from here");
        else
            buf_printf(b, "%s:%d: Called from here", pos.f->path, src_line(pos.f, pos.lo));
    }
    mem_free(&vm->mem, saved);
}

#ifndef HXL_SINGLE_FILE      /* only the command line starts programs this way */
/* Static initializers, main() and then the event loop. Sys.exit counts as success. */
static bool run_main(VM *vm) {
    vm->diag = NULL;
    if (!vm->pr.compiled) {
        set_error(vm, "No compiled program");
        return false;
    }
    if (!vm->pr.main) {
        set_error(vm, vm->pr.no_main ? vm->pr.no_main
                                     : "error[NO_MAIN] The main class has no static function main");
        return false;
    }
    Value ignored;
    if (!vm_start(vm))
        return vm->exiting;
    if (!guarded(vm, vm->pr.main, NULL, 0, &ignored))
        return vm->exiting;

    /* timers and other events keep the program alive */
    Class *loop = vm->exiting ? NULL : class_named(vm, "sys.thread.EventLoop", 20);
    Entry *finish = loop ? table_get(&loop->stat, atom(vm->at, "finish")) : NULL;
    if (!finish || finish->kind != E_SMETHOD)
        return true;
    return guarded(vm, finish->p, NULL, 0, &ignored) || vm->exiting;
}

bool hxl_main(VM *vm) {
    const bool ok = run_main(vm);
    errs_flush(vm, ok);
    return ok;
}
#endif
