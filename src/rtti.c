/* Type descriptions of @:rtti classes: an XML text in the static field __rtti, which haxe.rtti.Rtti
 * reads.
 *
 * The first half turns syntax trees back into source text. The descriptions need it for default
 * values and metadata, other parts of the compiler for messages, see expr_text(). The second half
 * builds the XML as a tree of nodes and writes it. Every space and order in both is that of the
 * reference compiler, since programs can print the result.
 *
 * Functions called put_ append to a text or to a node, `tab` is the current indentation. */
#include "typer.h"
#include <string.h>

/* ---- source text ---- */

typedef struct Out {
    Core *k;
    Buf b;
} Out;

static void put_expr(Out *o, Expr *e, int tab);
static void put_ctype(Out *o, CType *t, int tab);

static void put_list(Out *o, ExprVec *v, int tab) {
    for (int i = 0; i < v->n; i++) {
        if (i)
            buf_puts(&o->b, ", ");
        put_expr(o, v->v[i], tab);
    }
}

static void put_quoted(Out *o, Atom *s) {
    buf_putc(&o->b, '"');
    for (uint32_t i = 0; i < s->len; i++) {
        unsigned char ch = (unsigned char)s->s[i];
        switch (ch) {
        case '\n':
            buf_puts(&o->b, "\\n");
            break;
        case '\r':
            buf_puts(&o->b, "\\r");
            break;
        case '\t':
            buf_puts(&o->b, "\\t");
            break;
        case '"':
            buf_puts(&o->b, "\\\"");
            break;
        case '\\':
            buf_puts(&o->b, "\\\\");
            break;
        default:
            if (ch < 32)
                buf_printf(&o->b, "\\x%02X", ch);
            else
                buf_putc(&o->b, (char)ch);
        }
    }
    buf_putc(&o->b, '"');
}

static void new_line(Out *o, int tab) {
    buf_putc(&o->b, '\n');
    while (tab-- > 0)
        buf_putc(&o->b, '\t');
}

static void put_path(Out *o, TypePath *p, int tab) {
    for (int i = 0; i < p->pack.n; i++)
        buf_printf(&o->b, "%s.", p->pack.v[i]->s);
    buf_puts(&o->b, p->name->s);
    if (p->sub)
        buf_printf(&o->b, ".%s", p->sub->s);
    for (int i = 0; i < p->params.n; i++) {
        buf_putc(&o->b, i ? ',' : '<');
        if (p->params.v[i].t)
            put_ctype(o, p->params.v[i].t, tab);
        else
            put_expr(o, p->params.v[i].e, tab);
    }
    if (p->params.n)
        buf_putc(&o->b, '>');
}

static void put_hint(Out *o, const char *sep, CType *t, int tab) {
    if (t) {
        buf_puts(&o->b, sep);
        put_ctype(o, t, tab);
    }
}

static void put_func(Out *o, Func *f, bool arrow, int tab) {
    buf_putc(&o->b, '(');
    for (int i = 0; i < f->args.n; i++) {
        FunArg *arg = &f->args.v[i];
        if (i)
            buf_puts(&o->b, ", ");
        if (arg->opt) {
            buf_putc(&o->b, '?'); /* the reference prints nothing else here */
            continue;
        }
        buf_puts(&o->b, arg->name->s);
        put_hint(o, ":", arg->type, tab);
        if (arg->value) {
            buf_puts(&o->b, " = ");
            put_expr(o, arg->value, tab);
        }
    }
    buf_putc(&o->b, ')');
    put_hint(o, ":", f->ret, tab);
    if (arrow)
        buf_puts(&o->b, " -> ");
    if (f->body) {
        buf_putc(&o->b, ' ');
        put_expr(o, f->body, tab);
    }
}

/* { fields } or {> parents, fields } */
static void put_structure(Out *o, CType *t, int tab) {
    bool extends = t->k == CT_EXTEND;
    buf_puts(&o->b, extends ? "{> " : "{ ");
    for (int i = 0; i < t->ext.n; i++) {
        if (i)
            buf_puts(&o->b, " >, ");
        put_path(o, t->ext.v[i], tab);
    }
    if (extends)
        buf_puts(&o->b, ", ");
    for (int i = 0; i < t->fields.n; i++) {
        FieldDecl *f = t->fields.v[i];
        if (i)
            buf_puts(&o->b, extends ? ", " : "; ");
        if (f->kind == FD_FUN) {
            buf_printf(&o->b, "function %s", f->name->s);
            put_func(o, f->fn, false, tab);
            continue;
        }
        buf_printf(&o->b, "%s%s%s", f->flags & AC_FINAL ? "final " : "var ",
                   meta_has(f->meta, ":optional") ? "?" : "", f->name->s);
        if (f->kind == FD_PROP)
            buf_printf(&o->b, "(%s,%s)", f->get->s, f->set->s);
        put_hint(o, " : ", f->type, tab);
    }
    buf_puts(&o->b, extends ? " }" : "}");
}

static void put_ctype(Out *o, CType *t, int tab) {
    switch (t->k) {
    case CT_PATH:
        put_path(o, &t->path, tab);
        break;
    case CT_FUN:
        if (!t->args.n) {
            buf_puts(&o->b, "Void -> ");
            put_ctype(o, t->ret, tab);
            break;
        }
        for (int i = 0; i < t->args.n; i++) {
            if (i)
                buf_puts(&o->b, " -> ");
            put_ctype(o, t->args.v[i], tab);
        }
        break;
    case CT_PARENT:
        buf_putc(&o->b, '(');
        put_ctype(o, t->ret, tab);
        buf_putc(&o->b, ')');
        break;
    case CT_OPTIONAL:
        buf_putc(&o->b, '?');
        put_ctype(o, t->ret, tab);
        break;
    case CT_NAMED:
        buf_printf(&o->b, "%s:", t->name->s);
        put_ctype(o, t->ret, tab);
        break;
    case CT_INTER:
        for (int i = 0; i < t->args.n; i++) {
            if (i)
                buf_putc(&o->b, '&');
            put_ctype(o, t->args.v[i], tab);
        }
        break;
    case CT_ANON:
    case CT_EXTEND:
        put_structure(o, t, tab);
        break;
    default:
        break;
    }
}

static void put_meta(Out *o, Meta *m, int tab) {
    buf_printf(&o->b, "@%s", m->name->s);
    if (m->params.n) {
        buf_putc(&o->b, '(');
        put_list(o, (ExprVec *)&m->params, tab);
        buf_putc(&o->b, ')');
    }
}

/* The statements of a block, one a line. */
static void put_lines(Out *o, Expr *b, int tab) {
    for (int i = 0; i < b->args.n; i++) {
        new_line(o, tab);
        put_expr(o, b->args.v[i], tab);
        buf_putc(&o->b, ';');
    }
}

/* The body of a case, which stands two levels deeper than the switch. */
static void put_branch(Out *o, Expr *body, int tab) {
    if (!body)
        return;
    if (body->k != E_BLOCK) {
        put_expr(o, body, tab + 1);
        buf_putc(&o->b, ';');
        return;
    }
    if (!body->args.n)
        return;
    put_lines(o, body, tab + 2);
    for (int i = 0; i < tab + 1; i++)
        buf_putc(&o->b, '\t');
}

static void put_object(Out *o, Expr *e, int tab) {
    Buf *b = &o->b;
    buf_puts(b, "{ ");
    for (int i = 0; i < e->fields.n; i++) {
        if (i)
            buf_puts(b, ", ");
        if (e->fields.v[i].quoted)
            put_quoted(o, e->fields.v[i].name);
        else
            buf_puts(b, e->fields.v[i].name->s);
        buf_puts(b, " : ");
        put_expr(o, e->fields.v[i].e, tab);
    }
    buf_puts(b, " }");
}

static void put_vars(Out *o, Expr *e, int tab) {
    Buf *b = &o->b;
    buf_puts(b, "var ");
    for (int i = 0; i < e->vars.n; i++) {
        VarDecl *var = &e->vars.v[i];
        if (i)
            buf_puts(b, ", ");
        for (Meta *m = var->meta; m; m = m->next) {
            put_meta(o, m, tab);
            buf_putc(b, ' ');
        }
        buf_puts(b, var->name->s);
        put_hint(o, ":", var->type, tab);
        if (var->init) {
            buf_puts(b, " = ");
            put_expr(o, var->init, tab);
        }
    }
}

static void put_switch(Out *o, Expr *e, int tab) {
    Buf *b = &o->b;
    buf_puts(b, "switch ");
    put_expr(o, e->a, tab);
    buf_puts(b, " {");
    for (int i = 0; i < e->cases.n; i++) {
        Case *branch = &e->cases.v[i];
        new_line(o, tab + 1);
        buf_puts(b, "case ");
        put_list(o, &branch->pats, tab);
        if (branch->guard) {
            buf_puts(b, " if (");
            put_expr(o, branch->guard, tab);
            buf_putc(b, ')');
        }
        buf_putc(b, ':');
        put_branch(o, branch->body, tab);
    }
    if (e->has_default) {
        new_line(o, tab + 1);
        buf_puts(b, "default:");
        put_branch(o, e->b, tab);
    }
    new_line(o, tab);
    buf_putc(b, '}');
}

static void put_try(Out *o, Expr *e, int tab) {
    Buf *b = &o->b;
    buf_puts(b, "try ");
    put_expr(o, e->a, tab);
    for (int i = 0; i < e->catches.n; i++) {
        Catch *handler = &e->catches.v[i];
        buf_printf(b, " catch(%s", handler->name->s);
        put_hint(o, ":", handler->type, tab);
        buf_puts(b, ") ");
        put_expr(o, handler->body, tab);
    }
}

static void put_expr(Out *o, Expr *e, int tab) {
    Buf *b = &o->b;
    switch ((EKind)e->k) {
    case E_INT:
    case E_FLOAT:
        buf_puts(b, e->name->s);
        if (e->suffix)
            buf_puts(b, e->suffix->s);
        break;
    case E_STRING:
        put_quoted(o, e->name);
        break;
    case E_IDENT:
        buf_puts(b, e->name->s);
        break;
    case E_REGEX:
        buf_printf(b, "~/%s/", e->name->s);
        break;
    case E_ARRAY:
        put_expr(o, e->a, tab);
        buf_putc(b, '[');
        put_expr(o, e->b, tab);
        buf_putc(b, ']');
        break;
    case E_BINOP:
        put_expr(o, e->a, tab);
        buf_printf(b, e->op == OP_IN ? "  %s  " : " %s ", op_str(e->op));
        put_expr(o, e->b, tab);
        break;
    case E_FIELD:
        put_expr(o, e->a, tab);
        buf_printf(b, "%s%s", e->flag ? "?." : ".", e->name->s);
        break;
    case E_PAREN:
        buf_putc(b, '(');
        put_expr(o, e->a, tab);
        buf_putc(b, ')');
        break;
    case E_OBJECT:
        put_object(o, e, tab);
        break;
    case E_ARRAYDECL:
        buf_putc(b, '[');
        put_list(o, &e->args, tab);
        buf_putc(b, ']');
        break;
    case E_CALL:
        put_expr(o, e->a, tab);
        buf_putc(b, '(');
        put_list(o, &e->args, tab);
        buf_putc(b, ')');
        break;
    case E_NEW:
        buf_puts(b, "new ");
        put_path(o, e->path, tab);
        buf_putc(b, '(');
        put_list(o, &e->args, tab);
        buf_putc(b, ')');
        break;
    case E_UNOP:
        if (!e->flag)
            buf_puts(b, op_str(e->op));
        put_expr(o, e->a, tab);
        if (e->flag)
            buf_puts(b, op_str(e->op));
        break;
    case E_FUNCTION:
        if (e->flag2)
            buf_puts(b, "inline ");
        buf_puts(b, "function");
        if (e->flag == FK_NAMED)
            buf_printf(b, " %s", e->name->s);
        put_func(o, e->fn, e->flag == FK_ARROW, tab);
        break;
    case E_VARS:
        put_vars(o, e, tab);
        break;
    case E_BLOCK:
        if (!e->args.n) {
            buf_puts(b, "{ }");
            break;
        }
        buf_putc(b, '{');
        put_lines(o, e, tab + 1);
        new_line(o, tab);
        buf_putc(b, '}');
        break;
    case E_FOR:
        buf_puts(b, "for (");
        put_expr(o, e->a, tab);
        buf_puts(b, ") ");
        put_expr(o, e->b, tab);
        break;
    case E_IF:
        buf_puts(b, "if (");
        put_expr(o, e->a, tab);
        buf_puts(b, ") ");
        put_expr(o, e->b, tab);
        if (e->c) {
            buf_puts(b, " else ");
            put_expr(o, e->c, tab);
        }
        break;
    case E_WHILE:
        if (e->flag) {
            buf_puts(b, "while (");
            put_expr(o, e->a, tab);
            buf_puts(b, ") ");
            put_expr(o, e->b, tab);
            break;
        }
        buf_puts(b, "do ");
        put_expr(o, e->b, tab);
        buf_puts(b, " while (");
        put_expr(o, e->a, tab);
        buf_putc(b, ')');
        break;
    case E_SWITCH:
        put_switch(o, e, tab);
        break;
    case E_TRY:
        put_try(o, e, tab);
        break;
    case E_RETURN:
        buf_puts(b, "return");
        if (e->a) {
            buf_putc(b, ' ');
            put_expr(o, e->a, tab);
        }
        break;
    case E_BREAK:
        buf_puts(b, "break");
        break;
    case E_CONTINUE:
        buf_puts(b, "continue");
        break;
    case E_UNTYPED:
        buf_puts(b, "untyped ");
        put_expr(o, e->a, tab);
        break;
    case E_THROW:
        buf_puts(b, "throw ");
        put_expr(o, e->a, tab);
        break;
    case E_CAST:
        buf_puts(b, e->t ? "cast (" : "cast ");
        put_expr(o, e->a, tab);
        if (e->t) {
            buf_puts(b, ", ");
            put_ctype(o, e->t, tab);
            buf_putc(b, ')');
        }
        break;
    case E_IS:
        put_expr(o, e->a, tab);
        buf_puts(b, " is ");
        put_ctype(o, e->t, tab);
        break;
    case E_TERNARY:
        put_expr(o, e->a, tab);
        buf_puts(b, " ? ");
        put_expr(o, e->b, tab);
        buf_puts(b, " : ");
        put_expr(o, e->c, tab);
        break;
    case E_CHECKTYPE:
        buf_putc(b, '(');
        put_expr(o, e->a, tab);
        buf_puts(b, " : ");
        put_ctype(o, e->t, tab);
        buf_putc(b, ')');
        break;
    case E_META:
        put_meta(o, e->meta, tab);
        buf_putc(b, ' ');
        put_expr(o, e->a, tab);
        break;
    case E_MACRO:
        buf_puts(b, "macro ");
        if (e->a)
            put_expr(o, e->a, tab);
        break;
    case E_TYPED:
        break;
    }
}

const char *expr_text(Compiler *c, Expr *e) {
    Out o = {.k = c->k};
    buf_init(&o.b, c->k->mem);
    put_expr(&o, e, 0);
    const char *s = arena_strndup(CA(c), buf_cstr(&o.b), o.b.n);
    buf_free(&o.b);
    return s;
}

/* ---- the XML tree ---- */

typedef struct Node {
    const char *name;        /* NULL for text */
    const char *text;
    VEC(const char *) attrs; /* name, value, name, value ... */
    VEC(struct Node *) kids;
} Node;

static Node *new_node(Compiler *c, const char *name) {
    Node *n = ANEW(CA(c), Node);
    n->name = name;
    return n;
}

static void add_attr(Compiler *c, Node *n, const char *name, const char *value) {
    VPUSH(CA(c), &n->attrs, name);
    VPUSH(CA(c), &n->attrs, value);
}

/* name="1" when it is set, nothing otherwise */
static void add_flag(Compiler *c, Node *n, const char *name, bool set) {
    if (set)
        add_attr(c, n, name, "1");
}

static Node *add_kid(Compiler *c, Node *n, const char *name) {
    Node *kid = new_node(c, name);
    VPUSH(CA(c), &n->kids, kid);
    return kid;
}

static void add_text(Compiler *c, Node *n, const char *s) {
    add_kid(c, n, NULL)->text = s;
}

static void write_attr_value(Buf *b, const char *s) {
    for (; *s; s++) {
        switch (*s) {
        case '<':
            buf_puts(b, "&lt;");
            break;
        case '>':
            buf_puts(b, "&gt;");
            break;
        case '&':
            buf_puts(b, "&amp;");
            break;
        case '"':
            buf_puts(b, "&quot;");
            break;
        case '\'':
            buf_puts(b, "&apos;");
            break;
        default:
            buf_putc(b, *s);
        }
    }
}

static void write_node(Buf *b, const Node *n, int tab) {
    if (n->text) {
        bool plain = !strpbrk(n->text, "<>&");
        buf_printf(b, plain ? "%s" : "<![CDATA[%s]]>", n->text);
        return;
    }
    for (int i = 0; i < tab; i++)
        buf_putc(b, '\t');
    buf_printf(b, "<%s", n->name);
    for (int i = 0; i < n->attrs.n; i += 2) {
        buf_printf(b, " %s=\"", n->attrs.v[i]);
        write_attr_value(b, n->attrs.v[i + 1]);
        buf_putc(b, '"');
    }
    if (!n->kids.n) {
        buf_puts(b, "/>");
        return;
    }
    buf_putc(b, '>');
    if (n->kids.n == 1)
        write_node(b, n->kids.v[0], 0); /* a single child stays on the line */
    else {
        for (int i = 0; i < n->kids.n; i++) {
            buf_putc(b, '\n');
            write_node(b, n->kids.v[i], tab + 1);
        }
        buf_putc(b, '\n');
        for (int i = 0; i < tab; i++)
            buf_putc(b, '\t');
    }
    buf_printf(b, "</%s>", n->name);
}

/* ---- types ---- */

static void put_field(Compiler *c, Node *up, Field *f, Decl *of);

static bool is_rest(Type *t) {
    t = ty_resolve(t);
    return t->k == TY_INST && !strcmp(t->i.d->path->s, "haxe.Rest");
}

static void put_type(Compiler *c, Node *up, Type *t, Field *defaults);

static const char *decl_tag(const Decl *d) {
    switch (d->k) {
    case D_ENUM:
        return "e";
    case D_ABSTRACT:
        return "x";
    case D_TYPEDEF:
        return "t";
    default:
        return "c";
    }
}

/* Arguments are listed twice: their names and default values in attributes, their types as
 * children. `defaults` is the method that has the default values, or NULL. */
static void put_function_type(Compiler *c, Node *up, Type *t, Field *defaults) {
    Node *n = add_kid(c, up, "f");
    const char *names = "", *values = "";
    bool has_values = false;
    const Func *fn = defaults && defaults->ast ? defaults->ast->fn : NULL;
    for (int i = 0; i < t->fn.n; i++) {
        const TArg *arg = &t->fn.a[i];
        const char *sep = i ? ":" : "", *mark = arg->opt && !is_rest(arg->t) ? "?" : "";
        Expr *value = fn && i < fn->args.n ? fn->args.v[i].value : NULL;
        names = hx_sprintf(c->k, "%s%s%s%s", names, sep, mark, arg->name ? arg->name->s : "");
        values = hx_sprintf(c->k, "%s%s%s", values, sep, value ? expr_text(c, value) : "");
        has_values |= value != NULL;
    }
    add_attr(c, n, "a", names);
    if (has_values)
        add_attr(c, n, "v", values);
    for (int i = 0; i < t->fn.n; i++) {
        /* the question mark already says that an optional argument can be null */
        Type *arg = ty_resolve(t->fn.a[i].t);
        while (t->fn.a[i].opt && arg->k == TY_INST && arg->i.d == c->d_null)
            arg = ty_resolve(arg->i.p[0]);
        put_type(c, n, arg, NULL);
    }
    put_type(c, n, t->fn.ret, NULL);
}

/* The fields of a structure go by name, the last one first. */
static void put_structure_type(Compiler *c, Node *up, const Anon *an) {
    Node *n = add_kid(c, up, "a");
    Field **sorted = arena_alloc(CA(c), sizeof *sorted * (size_t)(an->f.n + 1));
    for (int i = 0; i < an->f.n; i++) {
        Field *f = an->f.v[i];
        int at = i;
        for (; at && strcmp(sorted[at - 1]->name->s, f->name->s) < 0; at--)
            sorted[at] = sorted[at - 1];
        sorted[at] = f;
    }
    for (int i = 0; i < an->f.n; i++)
        put_field(c, n, sorted[i], NULL);
}

/* Adds a type to `up`. `defaults` is the method whose type it is, or NULL. */
static void put_type(Compiler *c, Node *up, Type *t, Field *defaults) {
    t = ty_resolve(t);
    switch ((TypeKind)t->k) {
    case TY_MONO: /* nothing decided it: Dynamic, or Null<Dynamic> when null was seen */
        if (t->m.nullable) {
            up = add_kid(c, up, "x");
            add_attr(c, up, "path", "Null");
        }
        add_kid(c, up, "d");
        break;
    case TY_DYN: {
        Node *n = add_kid(c, up, "d");
        if (t->dyn)
            put_type(c, n, t->dyn, NULL);
        break;
    }
    case TY_INST: {
        const Decl *d = t->i.d;
        Node *n = add_kid(c, up, decl_tag(d));
        add_attr(c, n, "path", d->path->s);
        for (int i = 0; i < d->params.n; i++)
            put_type(c, n, t->i.p[i], NULL);
        break;
    }
    case TY_FUN:
        put_function_type(c, up, t, defaults);
        break;
    case TY_ANON:
        put_structure_type(c, up, t->an);
        break;
    }
}

/* ---- metadata and documentation ---- */

/* Adds metadata with one parameter, or without any when value is NULL. */
static Node *add_meta(Compiler *c, Node *all, const char *name, Expr *value) {
    Node *n = add_kid(c, all, "m");
    add_attr(c, n, "n", name);
    if (value)
        add_text(c, add_kid(c, n, "e"), expr_text(c, value));
    return n;
}

static void put_metas(Compiler *c, Node *all, Meta *m) {
    for (; m; m = m->next) {
        if (!strcmp(m->name->s, ":pure") || !strcmp(m->name->s, ":realPath") ||
            !strcmp(m->name->s, ":used"))
            continue;
        Node *n = add_meta(c, all, m->name->s, NULL);
        for (int i = 0; i < m->params.n; i++)
            add_text(c, add_kid(c, n, "e"), expr_text(c, m->params.v[i]));
    }
}

/* The text of a comment without the space around it, its lines ended by \n. */
static void put_doc(Compiler *c, Node *n, const Atom *doc) {
    if (!doc)
        return;
    const char *s = doc->s, *end = doc->s + doc->len;
    while (s < end && strchr(" \t\r\n", *s))
        s++;
    while (end > s && strchr(" \t\r\n", end[-1]))
        end--;
    char *text = arena_alloc(CA(c), (size_t)(end - s) + 1), *w = text;
    for (; s < end; s++) {
        if (*s != '\r') {
            *w++ = *s;
            continue;
        }
        *w++ = '\n';
        if (s + 1 < end && s[1] == '\n')
            s++;
    }
    *w = 0;
    add_text(c, add_kid(c, n, "haxe_doc"), text);
}

/* ---- fields ---- */
static const char *param_names(Compiler *c, const TParams *p) {
    const char *names = "";
    for (int i = 0; i < p->n; i++)
        names = hx_sprintf(c->k, "%s%s%s", names, i ? ":" : "", p->v[i].d->name->s);
    return names;
}

/* The line of a position as text. */
static const char *line_text(Compiler *c, Pos p) {
    return hx_sprintf(c->k, "%d", src_line(p.f, p.lo));
}

/* How a variable is read or written, NULL for normal access. */
static const char *access_text(AccKind a) {
    switch (a) {
    case ACC_NO:
    case ACC_NEVER:
        return "null";
    case ACC_CALL:
        return "accessor";
    case ACC_INLINE:
        return "inline";
    default:
        return NULL;
    }
}

static void put_variable_access(Compiler *c, Node *n, const Field *f, const Decl *of) {
    const char *get = access_text(f->read), *set = access_text(f->write);
    if (f->read == ACC_INLINE)
        set = "null";
    else if (f->flags & FF_FINAL && of)
        set = f->flags & FF_STATIC ? "null" : NULL;
    if (get)
        add_attr(c, n, "get", get);
    if (set)
        add_attr(c, n, "set", set);
}

static void put_method_access(Compiler *c, Node *n, const Field *f) {
    const char *set = "method";
    if (f->meth == M_INLINE) {
        add_attr(c, n, "get", "inline");
        set = "null";
    } else if (f->meth == M_DYNAMIC)
        set = "dynamic";
    add_attr(c, n, "set", set);
}

static bool has_parent_member(Compiler *c, const Decl *d, Atom *name) {
    if (d->k != D_CLASS)
        return false;
    for (const Type *up = d->super; up; up = up->i.d->super) {
        if (decl_member(c, up->i.d, name))
            return true;
    }
    return false;
}

/* The compiler describes the arguments of a method in metadata: :haxe.arguments when one of them
 * has metadata itself, and :value with their default values. */
static void put_argument_metas(Compiler *c, Node *all, const Field *f, const Func *fn) {
    Expr *values = mk_expr(c->k, E_OBJECT, f->pos), *signature = NULL;
    for (int i = fn->args.n - 1; i >= 0; i--) {
        const FunArg *arg = &fn->args.v[i];
        if (arg->meta && !signature) {
            signature = mk_expr(c->k, E_FUNCTION, f->pos);
            signature->fn = ANEW(CA(c), Func);
            signature->fn->args = fn->args;
        }
        if (arg->value) {
            ObjField value = {.name = arg->name, .e = arg->value};
            VPUSH(CA(c), &values->fields, value);
        }
    }
    if (signature)
        add_meta(c, all, ":haxe.arguments", signature);
    if (values->fields.n)
        add_meta(c, all, ":value", values);
}

/* `of` is the class declaring the field, or NULL inside a structure. */
static void put_field(Compiler *c, Node *up, Field *f, Decl *of) {
    Node *n = add_kid(c, up, f->name->s);
    bool is_static = of && f->flags & FF_STATIC, is_ctor = of && f == of->ctor;
    Expr *init = f->ast && f->ast->kind != FD_FUN ? f->ast->init : NULL;
    const Func *fn = f->ast ? f->ast->fn : NULL;
    add_flag(c, n, "abstract", f->flags & FF_ABSTRACT);
    add_flag(c, n, "final", f->flags & FF_FINAL);
    add_flag(c, n, "public", of && f->flags & FF_PUBLIC);
    if (f->params.n)
        add_attr(c, n, "params", param_names(c, &f->params));

    /* the line is that of the value or the body, and only given when there is one */
    Pos at = f->pos;
    bool has_line;
    if (f->kind == F_VAR) {
        put_variable_access(c, n, f, of);
        if (init) {
            add_attr(c, n, "expr", expr_text(c, init));
            at = init->pos;
        }
        has_line = init != NULL;
    } else {
        put_method_access(c, n, f);
        if (fn && fn->body)
            at = fn->body->pos;
        has_line = of && of->k != D_INTERFACE && !(f->flags & (FF_ABSTRACT | FF_EXTERN));
    }
    if (has_line && at.f)
        add_attr(c, n, "line", line_text(c, at));
    add_flag(c, n, "static", is_static);
    add_flag(c, n, "override", of && !is_static && !is_ctor && has_parent_member(c, of, f->name));
    put_type(c, n, f->type, f);

    Node *all = new_node(c, "meta");
    if (f->flags & FF_UNTYPED)
        add_meta(c, all, ":has_untyped", NULL);
    if (init && !meta_has(f->meta, ":value"))
        add_meta(c, all, ":value", init);
    if (of && fn)
        put_argument_metas(c, all, f, fn);
    put_metas(c, all, f->meta);
    if (is_static && f->name == ATOM(c, "main") &&
        of->path == ATOM(c, c->main_name ? c->main_name : ""))
        add_meta(c, all, ":keep", NULL);
    if (all->kids.n)
        VPUSH(CA(c), &n->kids, all);
    if (f->ast)
        put_doc(c, n, f->ast->doc);
}

static void put_parent(Compiler *c, Node *up, const char *how, Type *t) {
    t = ty_follow(c, t);
    if (t->k != TY_INST)
        return;
    Node *n = add_kid(c, up, how);
    add_attr(c, n, "path", t->i.d->path->s);
    for (int i = 0; i < t->i.d->params.n; i++)
        put_type(c, n, t->i.p[i], NULL);
}

/* Whether a field exists at run time, which is what the description is about. */
static bool is_listed(const Field *f) {
    if (f->kind == F_METHOD && f->meth == M_MACRO)
        return false;
    if (f->flags & FF_LOCAL_STATIC || TEMPLATE_F(f))
        return false;
    return !(f->flags & FF_EXTERN && f->meth == M_INLINE);
}

static void put_listed(Compiler *c, Node *n, Field *const *fields, int count, Decl *of) {
    for (int i = 0; i < count; i++) {
        if (is_listed(fields[i]))
            put_field(c, n, fields[i], of);
    }
}

/* ---- members that nobody wrote ---- */

static Node *put_implied_method(Compiler *c, Node *up, const char *name, Type *t,
                                const char *line) {
    Node *n = add_kid(c, up, name);
    add_attr(c, n, "public", "1");
    add_attr(c, n, "set", "method");
    if (line)
        add_attr(c, n, "line", line);
    put_type(c, n, t, NULL);
    return n;
}

/* Whether the class or a parent has a variable with a value, which a constructor has to assign. */
static bool has_initializers(Compiler *c, const Decl *d) {
    for (;;) {
        for (int i = 0; i < d->fields.n; i++) {
            const Field *f = d->fields.v[i];
            if (f->kind == F_VAR && f->ast && f->ast->init)
                return true;
        }
        if (!d->super)
            return false;
        d = ty_follow(c, d->super)->i.d;
    }
}

/* The constructor of a class that declares none: the parent's, or one for its initializers. */
static void put_implied_ctor(Compiler *c, Node *up, const Decl *d) {
    const char *line = d->pos.f ? line_text(c, d->pos) : NULL;
    Type *owner = NULL;
    Field *inherited = d->super ? find_ctor(c, d->super, &owner) : NULL;
    if (inherited) {
        put_implied_method(c, up, "new", field_type_in(c, inherited, owner), line);
        return;
    }
    if (!has_initializers(c, d))
        return;
    Node *n = put_implied_method(c, up, "new", ty_fun(c, NULL, 0, c->t_void), line);
    add_meta(c, add_kid(c, n, "meta"), ":compilerGenerated", NULL);
}

/* Accessors an interface asks for without naming them: get_x():T and set_x(value:T):T. */
static void put_implied_accessors(Compiler *c, Node *up, Decl *d) {
    for (int i = 0; i < d->fields.n; i++) {
        for (int set = 0; set < 2; set++) {
            const Field *f = d->fields.v[i];
            if (f->kind != F_VAR || (set ? f->write : f->read) != ACC_CALL)
                continue;
            const char *name = hx_sprintf(c->k, "%s_%s", set ? "set" : "get", f->name->s);
            if (decl_member(c, d, ATOM(c, name)))
                continue;
            TArg *value = ANEW(CA(c), TArg);
            value->name = ATOM(c, "value");
            value->t = f->type;
            Type *t = ty_fun(c, value, set ? 1 : 0, f->type);
            Node *all = add_kid(c, put_implied_method(c, up, name, t, NULL), "meta");
            add_meta(c, all, ":compilerGenerated", NULL);
            add_meta(c, all, ":noCompletion", NULL);
        }
    }
}

/* ---- classes ---- */

static const char *class_text(Compiler *c, Decl *d) {
    Node *n = new_node(c, "class");
    bool is_interface = d->k == D_INTERFACE;
    add_attr(c, n, "path", d->path->s);
    add_attr(c, n, "params", param_names(c, &d->params));
    add_flag(c, n, "private", d->flags & DF_PRIVATE);
    if (strcmp(d->mod->path->s, d->path->s))
        add_attr(c, n, "module", d->mod->path->s);
    add_flag(c, n, "extern", d->flags & DF_EXTERN);
    add_flag(c, n, "interface", is_interface);
    add_flag(c, n, "final", d->flags & DF_FINAL);
    add_flag(c, n, "abstract", d->flags & DF_ABSTRACT);

    if (d->super)
        put_parent(c, n, "extends", d->super);
    for (int i = 0; i < d->impl.n; i++)
        put_parent(c, n, is_interface ? "extends" : "implements", d->impl.v[i]);
    put_listed(c, n, d->statics.v, d->statics.n, d);
    if (is_interface)
        put_implied_accessors(c, n, d);
    put_listed(c, n, d->fields.v, d->fields.n, d);
    if (d->ctor)
        put_field(c, n, d->ctor, d);
    else if (!is_interface)
        put_implied_ctor(c, n, d);
    if (d->ast)
        put_doc(c, n, d->ast->doc);

    Node *all = new_node(c, "meta");
    if (d->as_value)
        add_meta(c, all, ":directlyUsed", NULL);
    put_metas(c, all, d->meta);
    if (all->kids.n)
        VPUSH(CA(c), &n->kids, all);

    Buf b;
    buf_init(&b, c->k->mem);
    write_node(&b, n, 0);
    const char *s = arena_strndup(CA(c), buf_cstr(&b), b.n);
    buf_free(&b);
    return s;
}

/* @:rtti is inherited. */
static bool wants_rtti(Compiler *c, const Decl *d) {
    while (!meta_has(d->meta, ":rtti")) {
        if (!d->super)
            return false;
        d = ty_follow(c, d->super)->i.d;
    }
    return true;
}

/* Gives every class that wants one its description, unless it has a field of that name. */
void add_rtti(Compiler *c) {
    Atom *name = ATOM(c, "__rtti");
    int n = c->decls.n;
    for (int i = 0; i < n; i++) {
        Decl *d = c->decls.v[i];
        if ((d->k != D_CLASS && d->k != D_INTERFACE) || TEMPLATE(d))
            continue;
        if (!wants_rtti(c, d) || decl_static(c, d, name))
            continue;
        Field *f = new_field(c, name, c->t_string, d->pos, F_VAR);
        f->flags |= FF_STATIC;
        f->owner = d;
        f->body = BODY_DONE; /* nothing left to type */
        f->expr = tx(c, X_STRING, c->t_string, d->pos);
        f->expr->s = ATOM(c, class_text(c, d));
        VPUSH(CA(c), &d->statics, f);
    }
}
