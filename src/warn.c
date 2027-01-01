/* Warnings: collected in Core.notes while a program is compiled, shown when that is over.
 *
 *   which warnings are on     @:haxe.warning metadata and the groups it names
 *   analyzer options          unknown names in @:analyzer
 *   deprecated uses           a walk over the typed tree, plus warn_used() for what the tree loses
 *   showing them              the formats of notes, and the classic format of errors too */
#include "typer.h"

#include <stdarg.h>
#include <stdio.h>

/* ---- which warnings are on ---- */

/* Warning groups in the Haxe 4.3.7 command language: a name and the group it belongs to. */
static const char *const WARNING_GROUPS[][2] = {
    {"WAll", NULL},
    {"WInternal", "WAll"},
    {"WTemp", "WAll"},
    {"WInfo", "WAll"},
    {"WUser", "WAll"},
    {"WCompiler", "WAll"},
    {"WParser", "WAll"},
    {"WTyper", "WAll"},
    {"WMacro", "WAll"},
    {"WOptimizer", "WAll"},
    {"WGenerator", "WAll"},
    {"WDeprecated", "WAll"},
    {"WDeprecatedDefine", "WDeprecated"},
    {"WDeprecatedEnumAbstract", "WDeprecated"},
    {"WVarInit", "WTyper"},
    {"WVarShadow", "WTyper"},
    {"WExternWithExpr", "WTyper"},
    {"WStaticInitOrder", "WTyper"},
    {"WClosureCompare", "WTyper"},
    {"WReservedTypePath", "WTyper"},
    {"WPatternMatcher", "WTyper"},
    {"WUnusedPattern", "WPatternMatcher"},
    {"WConstructorInliningCancelled", "WTyper"},
    {"WUnsafeEnumEquality", "WTyper"},
};

/* Off unless metadata asks for them. */
static const char *const QUIET_WARNINGS[] = {"WVarShadow", "WUnsafeEnumEquality"};

/* The index in WARNING_GROUPS, -1 for an unknown name. */
static int find_warning(const char *name, size_t n) {
    for (size_t i = 0; i < sizeof WARNING_GROUPS / sizeof *WARNING_GROUPS; i++) {
        const char *id = WARNING_GROUPS[i][0];
        if (strlen(id) == n && !memcmp(id, name, n))
            return (int)i;
    }
    return -1;
}

/* A code outside of the table belongs to WAll. */
static bool is_in_group(const char *code, int group) {
    for (const char *s = code; s;) {
        int i = find_warning(s, strlen(s));
        if (i == group)
            return true;
        s = i < 0 ? "WAll" : WARNING_GROUPS[i][1];
    }
    return false;
}

/* The place of one character in a string literal, or all of it when offsets do not add up. */
static Pos char_pos(const Expr *literal, const char *s) {
    Pos p = literal->pos;
    size_t offset = (size_t)(s - literal->name->s) + 1;       /* behind the quote */
    if (p.hi > p.lo && offset < (size_t)(p.hi - p.lo)) {
        p.lo += (int32_t)offset;
        p.hi = p.lo + 1;
    }
    return p;
}

static bool is_name_char(char ch, bool first) {
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_')
        return true;
    return !first && ch >= '0' && ch <= '9';
}

/* Reads one literal: a list of "+WName" and "-WName" separated by white space. *mode is set by the
 * first entry whose group has the code, as long as it is negative. Fails for a malformed entry. */
static void read_warning_options(Compiler *c, const Expr *literal, const char *code, int *mode) {
    const char *s = literal->name->s;
    for (;;) {
        s += strspn(s, " \r\t\n");
        if (!*s)
            break;
        if (*s != '+' && *s != '-')
            FAIL(c, ERR_INVALID_WARNING, char_pos(literal, s), "Expected + or -");
        bool enabled = *s++ == '+';
        s += strspn(s, " \r\t\n");
        const char *name = s;
        while (is_name_char(*s, s == name))
            s++;
        if (s == name)
            FAIL(c, ERR_INVALID_WARNING, char_pos(literal, s), "Expected identifier");
        int group = find_warning(name, (size_t)(s - name));
        if (group < 0)
            FAIL(c, ERR_INVALID_WARNING, char_pos(literal, name), "Unknown warning: %.*s",
                 (int)(s - name), name);
        if (*mode < 0 && is_in_group(code, group))
            *mode = enabled;
    }
}

/* Whether metadata turns a warning on (1) or off (0), -1 when it says nothing about it.
   Options are parsed only when the compiler asks about a warning. The first match
   decides, but a malformed option later in the list still needs a diagnostic. */
static int find_warning_mode(Compiler *c, const Meta *meta, const char *code) {
    int mode = -1;
    for (const Meta *m = meta; m; m = m->next) {
        if (strcmp(m->name->s, ":haxe.warning"))
            continue;
        for (int i = 0; i < m->params.n; i++) {
            const Expr *arg = m->params.v[i];
            if (arg->k != E_STRING)
                FAIL(c, ERR_INVALID_WARNING, arg->pos, MSG_STRING_EXPECTED);
            read_warning_options(c, arg, code, &mode);
        }
    }
    return mode;
}

/* Keeps a message for the end of the compilation, once per place and text. The strings are not
 * copied and have to live as long as the Core. */
void note(Core *k, bool warning, const char *code, Pos p, const char *text) {
    for (int i = 0; i < k->notes.n; i++) {
        const Note *q = &k->notes.v[i];
        bool same_place = q->pos.f == p.f && q->pos.lo == p.lo && q->pos.hi == p.hi;
        if (same_place && q->warning == warning && !strcmp(q->code, code) && !strcmp(q->text, text))
            return;
    }
    VPUSH(&k->arena, &k->notes, ((Note){warning, code, text, p}));
}

/* A warning about code in field f of d, either may be NULL. The field decides before the class;
 * both are asked, because either may hold a malformed option. */
static void warn_in(Compiler *c, const Decl *d, const Field *f, const char *code, Pos p,
                    const char *text) {
    if (d && d->flags & DF_STD)
        return;
    int on = f ? find_warning_mode(c, f->meta, code) : -1;
    int enclosing = d ? find_warning_mode(c, d->meta, code) : -1;
    if (on < 0)
        on = enclosing;
    for (size_t i = 0; on < 0 && i < sizeof QUIET_WARNINGS / sizeof *QUIET_WARNINGS; i++) {
        if (!strcmp(code, QUIET_WARNINGS[i]))
            on = 0;
    }
    if (on)
        note(c->k, true, code, p, text);
}

void warn(Compiler *c, const Scope *s, const char *code, Pos p, const char *fmt, ...) {
    if (s && s->mod && (s->mod->is_std || is_library_file(c, s->mod->file)))
        return;
    va_list ap, again;
    va_start(ap, fmt);
    va_copy(again, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *text = arena_alloc(CA(c), (size_t)n + 1);
    vsnprintf(text, (size_t)n + 1, fmt, again);
    va_end(again);
    warn_in(c, s ? s->cls : NULL, s ? s->field : NULL, code, p, text);
}

/* The checks below look at the code of the program: classes and abstracts with typed bodies. */
static bool has_program_code(const Decl *d) {
    return (d->k == D_CLASS || d->k == D_ABSTRACT) && d->phase >= PH_TYPED && !(d->flags & DF_STD);
}

static int member_count(const Decl *d) {
    return 2 + d->statics.n + d->fields.n;
}

/* The i-th of member_count() fields: constructor, __init__, statics, members. The first two may be
 * NULL. Warnings are shown in this order. */
static const Field *get_member(const Decl *d, int i) {
    if (i == 0)
        return d->ctor;
    if (i == 1)
        return d->init;
    i -= 2;
    return i < d->statics.n ? d->statics.v[i] : d->fields.v[i - d->statics.n];
}

/* ---- analyzer options ---- */

/* Analyzer metadata is consulted for concrete classes and fields with bodies.
   An ignored declaration never requests an optimizer configuration. */
static bool ignores_analyzer(const Meta *meta) {
    for (const Meta *m = meta; m; m = m->next) {
        if (strcmp(m->name->s, ":analyzer"))
            continue;
        for (int i = 0; i < m->params.n; i++) {
            Expr *e = m->params.v[i];
            if (e->k == E_IDENT && !strcmp(e->name->s, "ignore"))
                return true;
        }
    }
    return false;
}

/* Warns about unknown names in the @:analyzer metadata of a field, or of d when f is NULL. */
static void check_options_of(Compiler *c, const Decl *d, const Field *f) {
    static const char *const options[] = {
        "optimize",
        "no_optimize",
        "const_propagation",
        "no_const_propagation",
        "copy_propagation",
        "no_copy_propagation",
        "local_dce",
        "no_local_dce",
        "fusion",
        "no_fusion",
        "user_var_fusion",
        "no_user_var_fusion",
        "dot_debug",
    };
    /* Also offered as spelling suggestions by eval. */
    static const char *const aliases[] = {"no_dot_debug", "ignore", "no_ignore"};
    /* Accepted without a word, but never suggested. */
    static const char *const silent[] = {"as_var", "full_debug", "fusion_debug"};
    enum {
        NOPTIONS = sizeof options / sizeof *options,
        NALIASES = sizeof aliases / sizeof *aliases,
        NSILENT = sizeof silent / sizeof *silent
    };
    const Meta *meta = f ? f->meta : d->meta;
    if (ignores_analyzer(meta))
        return;
    for (const Meta *m = meta; m; m = m->next) {
        if (strcmp(m->name->s, ":analyzer"))
            continue;
        for (int i = 0; i < m->params.n; i++) {
            Expr *e = m->params.v[i];
            const char *s = e->k == E_IDENT ? e->name->s : expr_text(c, e);
            if (e->k == E_IDENT) {
                bool known = false;
                for (int k = 0; k < NSILENT; k++)
                    known |= !strcmp(s, silent[k]);
                for (int k = 0; k < NOPTIONS; k++)
                    known |= !strcmp(s, options[k]);
                if (known)
                    continue;
            }
            Atom *words[NOPTIONS + NALIASES];
            for (int k = 0; k < NOPTIONS; k++)
                words[k] = ATOM(c, options[k]);
            for (int k = 0; k < NALIASES; k++)
                words[NOPTIONS + k] = ATOM(c, aliases[k]);
            const char *suggestion = suggest_name(c, s, words, NOPTIONS + NALIASES);
            warn_in(c, f ? NULL : d, f, "WOptimizer", e->pos,
                    hx_sprintf(c->k, "Unrecognized analyzer option: %s%s", s, suggestion));
        }
    }
}

void check_analyzer_options(Compiler *c) {
    for (int i = 0; i < c->decls.n; i++) {
        const Decl *d = c->decls.v[i];
        if (!has_program_code(d) || ignores_analyzer(d->meta))
            continue;
        check_options_of(c, d, NULL);
        for (int k = 0; k < member_count(d); k++) {
            const Field *f = get_member(d, k);
            if (f && f->expr)
                check_options_of(c, d, f);
        }
    }
}

/* ---- use of what is deprecated ---- */

/* Where the code being looked at is written, and the places that have a warning already. */
typedef struct DeprecatedScan {
    Compiler *c;
    const Decl *d;
    const Field *f;
    VEC(Pos) seen;
} DeprecatedScan;

/* Warns when meta, that of something used at p, has @:deprecated. `what` names its kind. */
static void check_deprecated_meta(DeprecatedScan *x, const Meta *meta, const char *what, Pos p) {
    const Meta *m = meta;
    while (m && strcmp(m->name->s, ":deprecated"))
        m = m->next;
    if (!m)
        return;
    for (int i = 0; i < x->seen.n; i++) {
        if (x->seen.v[i].f == p.f && x->seen.v[i].lo == p.lo)
            return;
    }
    VPUSH(CA(x->c), &x->seen, p);
    bool has_text = m->params.n == 1 && m->params.v[0]->k == E_STRING;
    const char *text = has_text ? m->params.v[0]->name->s
                                : hx_sprintf(x->c->k, "Usage of this %s is deprecated", what);
    warn_in(x->c, x->d, x->f, WARN_DEPRECATED, p, text);
}

static void check_deprecated_decl(DeprecatedScan *x, const Decl *d, Pos p) {
    if (d->k == D_CLASS || d->k == D_INTERFACE)
        check_deprecated_meta(x, d->meta, "class", p);
    else if (d->k == D_ENUM)
        check_deprecated_meta(x, d->meta, "enum", p);
}

static const char *field_kind(const Field *f) {
    return f->owner && f->owner->k == D_ENUM ? "enum field" : "field";
}

/* Children come first, so that of several warnings at one place the innermost is kept. */
static void scan_deprecated(DeprecatedScan *x, TExpr *e) {
    if (e->k == X_FUNC) {
        for (int i = 0; i < e->fn->nargs; i++) {
            if (e->fn->args[i].def)
                scan_deprecated(x, e->fn->args[i].def);
        }
        if (e->fn->body)
            scan_deprecated(x, e->fn->body);
    }
    for (int i = 0, n = child_count(e); i < n; i++) {
        TExpr *child = iter_children(e, i);
        if (child)
            scan_deprecated(x, child);
    }

    if (e->k == X_FIELD && e->fld) {
        const Field *f = e->fld;
        if (f->owner && f->owner->k == D_ABSTRACT)
            check_deprecated_meta(x, f->owner->meta, "class", e->pos);
        else if (f->owner)
            check_deprecated_decl(x, f->owner, e->pos);
        check_deprecated_meta(x, f->meta, field_kind(f), e->pos);
    } else if (e->k == X_NEW && e->owner) {
        check_deprecated_decl(x, e->owner, e->pos);
        if (e->fld && !e->fld->overloads.n)
            check_deprecated_meta(x, e->fld->meta, "field", e->pos);
    } else if (e->k == X_TYPE && e->d) {
        check_deprecated_decl(x, e->d, e->pos);
    } else if (e->k == X_CAST && e->flag) {
        const Type *t = ty_follow(x->c, e->t);
        if (t->k == TY_INST)
            check_deprecated_decl(x, t->i.d, e->pos);
    }
}

/* Code that is deprecated itself may use what is deprecated. */
void check_deprecated(Compiler *c) {
    DeprecatedScan x = {.c = c};
    for (int i = 0; i < c->decls.n; i++) {
        const Decl *d = c->decls.v[i];
        if (!has_program_code(d) || meta_has(d->meta, ":deprecated"))
            continue;
        x.d = d;
        for (int k = 0, n = member_count(d); k < n; k++) {
            const Field *f = get_member(d, k);
            if (!f || !f->expr || meta_has(f->meta, ":deprecated"))
                continue;
            x.f = f;
            scan_deprecated(&x, f->expr);
        }
    }
}

/* What does not stay a field in the typed tree: accessors, constants and patterns. */
void warn_used(Compiler *c, const Field *f, Pos p) {
    const Scope *s = c->sc;
    if (!s || (s->mod && s->mod->is_std) || !meta_has(f->meta, ":deprecated"))
        return;
    if (s->cls && meta_has(s->cls->meta, ":deprecated"))
        return;
    if (s->field && meta_has(s->field->meta, ":deprecated"))
        return;
    DeprecatedScan x = {.c = c, .d = s->cls, .f = s->field};
    check_deprecated_meta(&x, f->meta, field_kind(f), p);
}

/* ---- showing them ---- */

/* The place in the real source for one inside of interpolated code, whose file is made from a part
 * of a literal. */
static Pos outermost_pos(Pos p) {
    while (p.f && p.f->outer) {
        int lo = p.f->shift, hi = lo + p.f->span;
        if (p.f->within) {
            lo += p.lo;
            hi = p.f->shift + p.hi;
        }
        p = (Pos){p.f->outer, lo, hi};
    }
    return p;
}

/* One message in the format of message.reporting=classic. Further lines repeat the place.
   Source diagnostics use byte offsets while retained VM line tables
   use character offsets. Show the same half-open range in both cases. */
void classic_message(Buf *b, Pos p, const char *prefix, const char *message) {
    p = outermost_pos(p);
    SrcFile *f = p.f;
    for (;;) {
        if (f) {
            int first = src_line(f, p.lo), last = src_line(f, p.hi);
            /* without its text only the line table is left, which counts characters */
            int lo = f->text ? src_col(f, p.lo) : p.lo - src_line_start(f, p.lo) + 1;
            int hi = f->text ? src_col(f, p.hi) : p.hi - src_line_start(f, p.hi) + 1;
            buf_printf(b, "%s:%d: ", f->path, first);
            if (first != last)
                buf_printf(b, "lines %d-%d : ", first, last);
            else if (lo == hi)
                buf_printf(b, "character %d : ", lo);
            else
                buf_printf(b, "characters %d-%d : ", lo, hi);
        }
        buf_puts(b, prefix);
        const char *line_end = strchr(message, '\n');
        if (!line_end) {
            buf_puts(b, message);
            return;
        }
        buf_put(b, message, (size_t)(line_end - message + 1));
        message = line_end + 1;
        prefix = "... ";
    }
}

/* One line each, in the order they were given. */
void show_notes(const Core *k, Buf *b) {
    for (int i = 0; i < k->notes.n; i++) {
        const Note *q = &k->notes.v[i];
        if (k->classic) {
            classic_message(b, q->pos, q->warning ? "Warning : " : "", q->text);
            buf_putc(b, '\n');
            continue;
        }
        Pos p = outermost_pos(q->pos);
        int line = p.f ? src_line(p.f, p.lo) : 1;
        int column = p.f ? src_col(p.f, p.lo) : 1;
        buf_printf(b, "%s:%d:%d: %s ", p.f ? p.f->path : "?", line, column,
                   q->warning ? "warning" : "info");
        if (*q->code)
            buf_printf(b, "(%s) ", q->code);
        buf_puts(b, q->text);
        buf_putc(b, '\n');
    }
}
