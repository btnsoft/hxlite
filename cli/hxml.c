/* HXML is a sequence of arguments, not a shell script. A flag and its value occupy one line.
 * Includes and --cwd are processed in source order.
 *
 * The path of a token, whether it comes from the command line, an HXML file or a library:
 *
 *   accept_token   expands includes and -lib, applies --cwd, and collects everything else
 *   --each         makes what is collected so far the beginning of every later step
 *   --next         runs what is collected as one step, then goes back to the shared beginning
 *   run_step       sorts the collected options into a command line for cli_build in main.c
 *
 * A step runs as soon as its --next is read, so an error further down shows after its output.
 * The first error is reported with its place, sets Project.status and ends the project.
 *
 * Sections: project state, options, one step, libraries, tokens, files. */
#include "hxml.h"
#include "driver.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cli_files.inc is made by src/embed.c and holds LibraryPaths.hx only. */
typedef struct StdFile {
    const char *path;
    const unsigned char *text;
    size_t len;
} StdFile;
#include "cli_files.inc"

enum { MAX_DEPTH = 64, MAX_ARGS = 65536, MAX_TEXT = 16 * 1024 * 1024 };

/* ---- project state ---- */

/* A growing list of borrowed texts. */
typedef struct Words {
    char **v;
    int n, cap;
} Words;

typedef struct Text {
    struct Text *prev;
    char bytes[];
} Text;

/* What the first argument asks for. AUTO runs a step that has a main class and --interp. */
typedef enum Mode { AUTO, CHECK, RUN } Mode;

typedef struct Project {
    char *exe;
    Mode mode;
    int status;                 /* exit code, not 0 once anything has failed */

    /* the place for messages: file is NULL while the command line is read */
    const char *file;
    int line;

    Text *owned;                /* every text of the project, freed at its end */
    size_t bytes;

    const char *active[MAX_DEPTH]; /* files being read, the outer ones first, to find circles */
    int depth;

    Words args;                 /* the options of the step being collected */
    Words script;               /* arguments for the program, the same for every later step */
    Words libs;                 /* libraries this step has already */
    int shared_args;            /* how many of args and libs belong to every step, see --each */
    int shared_libs;
    int lib_depth;
    HxlVM *reader;              /* runs LibraryPaths.hx, made for the first library */

    const char *pending;        /* the option whose value is the next token, or NULL */
    bool script_args;           /* every token from here on is an argument of the program */
    int tokens, steps;          /* how many tokens were read and how many steps were started */
} Project;

static bool eq(const char *a, const char *b) {
    return !strcmp(a, b);
}

static bool has_suffix(const char *s, const char *suffix) {
    size_t n = strlen(s), k = strlen(suffix);
    return n >= k && eq(s + n - k, suffix);
}

/* Reports the first error of the project, later ones only follow from it. Always false. */
static bool error_at(Project *p, const char *fmt, ...) {
    if (p->status)
        return false;
    if (p->file)
        fprintf(stderr, "%s:%d: ", p->file, p->line);
    else
        fputs("hxl: ", stderr);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    p->status = 1;
    return false;
}

/* Tokens borrow their input buffers. In particular, --each may outlive
   the file where the common arguments were read. NULL after a report. */
static char *new_text(Project *p, size_t size) {
    if (size > MAX_TEXT - p->bytes) {
        error_at(p, "HXML input is too large");
        return NULL;
    }
    Text *text = malloc(sizeof *text + size);
    if (!text) {
        error_at(p, "out of memory");
        return NULL;
    }
    p->bytes += size;
    text->prev = p->owned;
    p->owned = text;
    return text->bytes;
}

static bool push_word(Project *p, Words *words, char *s) {
    if (words->n == words->cap) {
        int cap = words->cap ? words->cap * 2 : 32;
        char **v = realloc(words->v, sizeof *v * (size_t)cap);
        if (!v)
            return error_at(p, "out of memory");
        words->v = v;
        words->cap = cap;
    }
    words->v[words->n++] = s;
    return true;
}

/* ---- options ----
 * An option belongs to one of these groups:
 *   passed on with its value    find_cli_option in main.c
 *   main class                  is_main_option, and -x or --run, which also select the interpreter
 *   library                     is_library_option, replaced by what the library asks for
 *   directory                   --cwd or -C, applied while reading
 *   without a value             --interp, --no-output and those of find_define_flag
 * takes_value has to know every one of them that is followed by a value. */

static bool is_main_option(const char *s) {
    return eq(s, "-m") || eq(s, "-main") || eq(s, "--main");
}

static bool is_library_option(const char *s) {
    return eq(s, "-lib") || eq(s, "-L") || eq(s, "--library");
}

static bool takes_value(const char *s) {
    return find_cli_option(s) != OPTION_NONE || is_main_option(s) || is_library_option(s) ||
           eq(s, "--run") || eq(s, "-x") || eq(s, "--cwd") || eq(s, "-C");
}

/* The define an option without a value stands for, or NULL. */
static char *find_define_flag(const char *s) {
    if (eq(s, "--debug") || eq(s, "-debug"))
        return "debug";
    if (eq(s, "--no-opt"))
        return "no-opt";
    if (eq(s, "--no-inline"))
        return "no-inline";
    if (eq(s, "--no-traces"))
        return "no-traces";
    return NULL;
}

static Mode find_mode(const char *s) {
    return eq(s, "run") ? RUN : eq(s, "check") ? CHECK : AUTO;
}

bool hxml_requested(int argc, char **argv) {
    if (argc < 2)
        return false;
    /* Never interpret an argument of a running .hx file as a project. */
    for (int i = find_mode(argv[1]) == AUTO ? 1 : 2; i < argc; i++) {
        if (argv[i][0] != '-')
            return has_suffix(argv[i], ".hxml");
        if (takes_value(argv[i]))
            i++;
    }
    return false;
}

/* ---- one step ---- */

typedef enum NameForm { MODULE_PATH, SOURCE_FILE } NameForm;

/* Writes a module, given as "a.b.C" or "a/b/C.hx", in one of the two forms: "a.b.C" or "a/b/C.hx".
   A source file that was given as a path keeps its dots. NULL after a report. */
static char *convert_module_name(Project *p, const char *s, NameForm form) {
    size_t n = strlen(s);
    if (has_suffix(s, ".hx"))
        n -= 3;
    if (!n) {
        error_at(p, "empty module name");
        return NULL;
    }
    char *out = new_text(p, n + 4);
    if (!out)
        return NULL;
    bool is_path = strchr(s, '/') || strchr(s, '\\');
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (form == SOURCE_FILE && !is_path && c == '.')
            c = '/';
        if (form == MODULE_PATH && (c == '/' || c == '\\'))
            c = '.';
        out[i] = c;
    }
    strcpy(out + n, form == SOURCE_FILE ? ".hx" : "");
    return out;
}

/* The collected options of a step, sorted. The arrays are owned by run_step. */
typedef struct Step {
    char **argv;            /* for cli_build: the first two are filled in by build_step */
    int argc;
    const char **modules;   /* modules named without an option */
    int nmodules;
    char *main;             /* the class of --main or --run, or NULL */
    bool interp;            /* --interp or --run */
    bool no_output;
    bool has_macro;
} Step;

/* Does the name stand for a package? Types begin with a capital letter, after underscores. */
static bool is_package_name(const char *s) {
    for (const char *c = s; *c; c++) {
        if (*c == '.' || *c == '/' || *c == '\\')
            s = c + 1;
    }
    while (*s == '_')
        s++;
    return *s >= 'a' && *s <= 'z';
}

/* A package named without an option: the macro that adds all its modules. */
static bool include_package(Project *p, Step *step, const char *name) {
    const char *call = "include('%s', true, null, null, true)";
    size_t size = strlen(call) + strlen(name) + 1;
    char *text = new_text(p, size);
    if (!text)
        return false;
    snprintf(text, size, call, name);
    step->argv[step->argc++] = "--macro";
    step->argv[step->argc++] = text;
    step->has_macro = true;
    return true;
}

static bool select_interpreter(Project *p, Step *step) {
    if (step->interp)
        return error_at(p, "multiple targets");
    step->interp = true;
    return true;
}

/* Reads the options in p->args, where accept_token has left only known ones and their values. */
static bool sort_options(Project *p, Step *step) {
    const Words *args = &p->args;
    for (int i = 0; i < args->n; i++) {
        char *s = args->v[i];
        if (takes_value(s) && i + 1 == args->n)
            return error_at(p, "missing value for %s", s);

        if (is_main_option(s) || eq(s, "-x")) {
            if (step->main)
                return error_at(p, "multiple --main classes specified");
            step->main = args->v[++i];
            if (eq(s, "-x") && !select_interpreter(p, step))
                return false;
        } else if (eq(s, "--interp")) {
            if (!select_interpreter(p, step))
                return false;
        } else if (eq(s, "--no-output")) {
            step->no_output = true;
        } else if (eq(s, "--cwd")) {
            i++; /* already applied by accept_token */
        } else if (find_cli_option(s) != OPTION_NONE) {
            if (find_cli_option(s) == OPTION_MACRO)
                step->has_macro = true;
            step->argv[step->argc++] = s;
            step->argv[step->argc++] = args->v[++i];
        } else if (find_define_flag(s)) {
            char *define = find_define_flag(s);
            if (eq(s, "--no-inline") || eq(s, "--no-traces"))
                fprintf(stderr,
                        "Warning : (WDeprecated) %s has been deprecated, use -D %s instead\n", s,
                        define);
            step->argv[step->argc++] = "-D";
            step->argv[step->argc++] = define;
        } else if (is_package_name(s)) {
            if (!include_package(p, step, s))
                return false;
        } else if (s[0] != '-') {
            char *module = convert_module_name(p, s, MODULE_PATH);
            if (!module)
                return false;
            step->modules[step->nmodules++] = module;
        } else {
            return error_at(p, "unsupported HXML option %s", s);
        }
    }
    return true;
}

/* Chooses the main file and whether to run it, completes the command line and hands it over. */
static bool build_step(Project *p, Step *step) {
    if (!sort_options(p, step))
        return false;
    bool macro_only = !step->main && !step->nmodules;
    if (macro_only && !step->has_macro)
        return error_at(p, "HXML project has no main, module or macro");
    bool runs_itself = p->mode == AUTO && step->interp && step->main && !step->no_output;
    bool run = !macro_only && (p->mode == RUN || runs_itself);
    if (!step->main && run && step->nmodules > 1)
        return error_at(p, "choose the entry point with --main");

    char *file = NULL;
    if (!macro_only) {
        file = convert_module_name(p, step->main ? step->main : step->modules[0], SOURCE_FILE);
        if (!file)
            return false;
    }
    int first = !step->main && step->nmodules ? 1 : 0; /* the first module is the file itself */
    HxmlBuild project = {
        .args = p->args.v,
        .nargs = p->args.n,
        .modules = step->modules + first,
        .nmodules = step->nmodules - first,
        .main = step->main || run,
        .no_target = !step->interp && !run,
    };
    step->argv[0] = p->exe;
    step->argv[1] = run ? "run" : "check";
    if (file)
        step->argv[step->argc++] = file;
    /* With --interp Haxe exposes the expanded compiler arguments through
       Sys.args(). --run and the explicit hxlite run command take script args. */
    if (run) {
        const Words *params = p->script_args || p->mode == RUN ? &p->script : &p->args;
        for (int i = 0; i < params->n; i++)
            step->argv[step->argc++] = params->v[i];
    } else if (p->script.n && p->mode != CHECK) {
        return error_at(p, "script arguments require --interp or hxl run");
    }
    p->steps++;
    p->status = cli_build(step->argc, step->argv, &project);
    return !p->status;
}

/* Runs the collected options as one compilation. False when it failed, with p->status set. */
static bool run_step(Project *p) {
    /* An option may take two places instead of one, and the options may follow once more as the
       arguments of the program. The rest is "hxl", "run", the file and the closing NULL. */
    size_t room = (size_t)p->args.n * 3 + (size_t)p->script.n + 4;
    Step step = {
        .argv = calloc(room, sizeof *step.argv),
        .argc = 2,
        .modules = calloc((size_t)p->args.n + 1, sizeof *step.modules),
    };
    bool ok = step.argv && step.modules ? build_step(p, &step) : error_at(p, "out of memory");
    free(step.argv);
    free(step.modules);
    return ok;
}

/* ---- libraries ---- */

static bool accept_token(Project *p, char *s);

static bool ensure_library_reader(Project *p) {
    if (p->reader)
        return true;
    p->reader = hxl_new();
    if (!p->reader)
        return error_at(p, "out of memory");
    const StdFile *source = &std_files[0];
    if (!hxl_compile(p->reader, source->path, (const char *)source->text, source->len))
        return error_at(p, "cannot initialize library resolver: %s", hxl_error(p->reader));
    return true;
}

/* Asks LibraryPaths.hx which arguments a library stands for, its dependencies among them as further
   -lib options. The texts are copied here, before any nested dependency is expanded: a second VM
   call may invalidate the reader's borrowed strings. The caller frees `tokens` even on failure. */
static bool read_library(Project *p, const char *spec, Words *tokens) {
    HxlValue arg = hxl_string(spec), result;
    size_t count, scope = hxl_scope(p->reader);
    if (!hxl_call(p->reader, "LibraryPaths.resolve", 1, &arg, &result) ||
        !hxl_length(p->reader, &result, &count))
        return error_at(p, "%s: %s", spec, hxl_error(p->reader));
    bool ok = true;
    for (size_t i = 0; i < count && ok; i++) {
        HxlValue item;
        if (!hxl_at(p->reader, &result, i, &item) || item.kind != HXL_STRING ||
            memchr(item.as.string.bytes, 0, item.as.string.length)) {
            ok = error_at(p, "invalid metadata for library %s", spec);
            break;
        }
        size_t length = item.as.string.length;
        char *s = new_text(p, length + 1);
        if (!s) {
            ok = false;
            break;
        }
        memcpy(s, item.as.string.bytes, length);
        s[length] = 0;
        ok = push_word(p, tokens, s);
    }
    hxl_scope_end(p->reader, scope);
    return ok;
}

/* Puts the arguments of a library in place of "-lib spec", each spec once in a step. It is listed
   before it is expanded, so that libraries that need each other come to an end. */
static bool expand_library(Project *p, char *spec) {
    for (int i = 0; i < p->libs.n; i++) {
        if (eq(spec, p->libs.v[i]))
            return true;
    }
    if (p->lib_depth == MAX_DEPTH)
        return error_at(p, "too many nested libraries: %s", spec);
    if (!push_word(p, &p->libs, spec) || !ensure_library_reader(p))
        return false;

    Words tokens = {0};
    bool ok = read_library(p, spec, &tokens);
    p->lib_depth++;
    for (int i = 0; i < tokens.n && ok; i++)
        ok = accept_token(p, tokens.v[i]);
    p->lib_depth--;
    free(tokens.v);
    return ok;
}

/* ---- tokens ---- */

static bool include_file(Project *p, const char *name);

/* Takes the token after an option as its value, whatever it looks like. */
static bool accept_value(Project *p, char *value) {
    const char *option = p->pending;
    p->pending = NULL;
    if (!*value)
        return error_at(p, "empty value for %s", option);
    if (is_library_option(option))
        return expand_library(p, value);
    /* at once: the following includes are relative to it */
    if (eq(option, "--cwd") && !os_cli_enter(value))
        return error_at(p, "invalid directory: %s", value);
    if (eq(option, "--run"))
        p->script_args = true; /* the class is the last thing that is read as an option */
    return push_word(p, &p->args, value);
}

/* Takes the next token of the project. False ends it, with p->status set. */
static bool accept_token(Project *p, char *s) {
    if (++p->tokens > MAX_ARGS)
        return error_at(p, "too many HXML arguments");
    if (p->script_args)
        return push_word(p, &p->script, s);
    if (p->pending)
        return accept_value(p, s);

    if (eq(s, "--each")) {
        p->shared_args = p->args.n;
        p->shared_libs = p->libs.n;
        return true;
    }
    if (eq(s, "--next")) {
        /* nothing but the shared options is no step */
        if (p->args.n > p->shared_args && !run_step(p))
            return false;
        p->args.n = p->shared_args;
        p->libs.n = p->shared_libs;
        return true;
    }
    if (*s != '-' && has_suffix(s, ".hxml"))
        return include_file(p, s);

    if (eq(s, "-C"))
        s = "--cwd";
    if (takes_value(s))
        p->pending = s;
    else if (*s == '-' && !eq(s, "--no-output") && !eq(s, "--interp") && !find_define_flag(s))
        return error_at(p, "unsupported HXML option %s", s);
    if (is_library_option(s))
        return true; /* what the library stands for is collected instead */
    return push_word(p, &p->args, eq(s, "--run") ? "-x" : s);
}

/* ---- files ---- */

/* Removes one pair of quotes around the whole text, in place. */
static char *unquote(char *s) {
    size_t n = strlen(s);
    if (n >= 2 && (*s == '"' || *s == '\'') && *s == s[n - 1]) {
        s[n - 1] = 0;
        s++;
    }
    return s;
}

/* A line holds one token, or an option and its value: the rest of the line with its blanks.
   Lines that start with # are comments. */
static bool accept_line(Project *p, char *line) {
    line += strspn(line, " \t");
    size_t n = strlen(line);
    while (n && (line[n - 1] == ' ' || line[n - 1] == '\t'))
        line[--n] = 0;
    char *s = unquote(line);
    if (!*s || *s == '#')
        return true;
    char *value = NULL;
    if (*s == '-') {
        value = strpbrk(s, " \t");
        if (value) {
            *value++ = 0;
            value = unquote(value + strspn(value, " \t"));
        }
    }
    return accept_token(p, s) && (!value || accept_token(p, value));
}

/* Ends the line at *text with a zero and moves *text behind its "\n", "\r" or "\r\n". */
static char *cut_line(char **text) {
    char *line = *text;
    char *end = line + strcspn(line, "\r\n");
    if (*end) {
        bool is_cr = *end == '\r';
        *end++ = 0;
        if (is_cr && *end == '\n')
            end++;
    }
    *text = end;
    return line;
}

/* The text of an open file without a byte order mark, NULL after a report. */
static char *read_hxml(Project *p, FILE *f, const char *name) {
    long size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    if (size < 0 || size >= MAX_TEXT || fseek(f, 0, SEEK_SET)) {
        error_at(p, "invalid HXML file size: %s", name);
        return NULL;
    }
    size_t length = (size_t)size;
    char *text = new_text(p, length + 1);
    if (!text)
        return NULL;
    if (fread(text, 1, length, f) != length || memchr(text, 0, length)) {
        error_at(p, "invalid HXML text: %s", name);
        return NULL;
    }
    text[length] = 0;
    if (length >= 3 && !memcmp(text, "\xef\xbb\xbf", 3))
        text += 3;
    return text;
}

/* Reads the tokens of a file in place of its name. Errors in opening it belong to the line that
   names it. */
static bool include_file(Project *p, const char *name) {
    if (p->depth == MAX_DEPTH)
        return error_at(p, "too many nested HXML files: %s", name);
    char *path = os_cli_absolute(name);
    const char *id = path ? path : name;
    for (int i = 0; i < p->depth; i++) {
        if (eq(id, p->active[i])) {
            free(path);
            return error_at(p, "circular HXML include: %s", name);
        }
    }
    FILE *f = os_open(name, "rb");
    if (!f) {
        free(path);
        return error_at(p, "cannot read HXML file: %s", name);
    }
    char *text = read_hxml(p, f, name);
    fclose(f);
    if (!text) {
        free(path);
        return false;
    }

    const char *outer_file = p->file;
    int outer_line = p->line;
    p->active[p->depth++] = id;
    p->file = name;
    p->line = 0;
    bool ok = true;
    while (*text && ok) {
        p->line++;
        ok = accept_line(p, cut_line(&text));
    }
    p->file = outer_file;
    p->line = outer_line;
    p->depth--;
    free(path);
    return ok;
}

static void free_project(Project *p) {
    if (p->reader)
        hxl_free(p->reader);
    free(p->libs.v);
    free(p->args.v);
    free(p->script.v);
    while (p->owned) {
        Text *text = p->owned;
        p->owned = text->prev;
        free(text);
    }
}

int hxml_main(int argc, char **argv) {
    Project p = {.exe = argv[0], .mode = find_mode(argv[1])};
    bool seen_project = false;
    for (int i = p.mode == AUTO ? 1 : 2; i < argc; i++) {
        char *s = argv[i];
        if (!p.pending && !p.script_args) {
            if (eq(s, "--")) {
                p.script_args = true;
                continue;
            }
            /* "hxl run PROJECT.hxml a b": the arguments start without "--" as well */
            bool is_project = has_suffix(s, ".hxml");
            if (seen_project && p.mode == RUN && *s != '-' && !is_project)
                p.script_args = true;
            if (is_project)
                seen_project = true;
        }
        if (!accept_token(&p, s))
            break;
    }
    if (!p.status) {
        if (p.pending)
            error_at(&p, "missing value for %s", p.pending);
        else if (p.args.n > p.shared_args || !p.steps)
            run_step(&p); /* the last step has no --next, and a project has at least one */
    }
    free_project(&p);
    return p.status;
}
