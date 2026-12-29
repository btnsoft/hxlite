/* hxl check [options] FILE | hxl run [options] FILE [args]
 *
 * One compilation from the command line: read the options, find and read the main file, compile it,
 * run it, turn the outcome into an exit code. HXML projects arrive here too, already expanded by
 * hxml.c into one such command line per step.
 *
 * Exit codes: 2 for a wrong command line or an unreadable file, 1 for a failed compilation, an
 * uncaught exception or a bad option value, otherwise what the program gave to Sys.exit.
 *
 * Sections: files, class paths, package of the main file, resources, options, one build. */
#include "driver.h"
#include "hxml.h"

#include <stdio.h>
#include <stdlib.h>

static void report_out_of_memory(void) {
    fputs("hxl: out of memory\n", stderr);
}

/* ---- files ---- */

/* The first `limit` bytes of a file at most, NULL when it cannot be read. The caller frees them. */
static char *read_whole_file(const char *path, size_t *length, size_t limit) {
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    size_t capacity = 4096, used = 0;
    char *bytes = malloc(capacity);
    while (bytes) {
        size_t count = fread(bytes + used, 1, capacity - used, file);
        used += count;
        if (count == 0 || used == limit)
            break;
        if (used == capacity) {
            capacity = capacity > limit / 2 ? limit : capacity * 2;
            char *grown = realloc(bytes, capacity);
            if (!grown)
                free(bytes);
            bytes = grown;
        }
    }
    if (bytes && ferror(file)) {
        free(bytes);
        bytes = NULL;
    }
    fclose(file);
    *length = used;
    return bytes;
}

static char *join_path(const char *folder, const char *path) {
    size_t length = strlen(folder);
    const char *separator = length && folder[length - 1] == '/' ? "" : "/";
    char *full = malloc(length + strlen(path) + 2);
    if (full)
        sprintf(full, "%s%s%s", folder, separator, path);
    return full;
}

/* ---- class paths ---- */

/* The folders given with -cp in the order of the command line. They are searched from the last one
   to the first, then comes the current folder. The array has room for one more, see
   add_package_root. */
typedef struct Paths {
    const char **dir;
    int n;
} Paths;

/* The folder without "./" in front and "/" behind; the current one is empty. */
static const char *normalize_folder(const char *folder, size_t *length) {
    while (folder[0] == '.' && folder[1] == '/') {
        folder += 2;
        while (*folder == '/')
            folder++;
    }
    if (!strcmp(folder, "."))
        folder++;
    size_t n = strlen(folder);
    while (n > 1 && folder[n - 1] == '/')
        n--;
    *length = n;
    return folder;
}

/* The class path that is the same folder, as it was spelled, or NULL. "x", "x/" and "./x" are one
   folder. */
static const char *find_class_path(const Paths *paths, const char *folder) {
    size_t length, other_length;
    folder = normalize_folder(folder, &length);
    for (int i = 0; i < paths->n; i++) {
        const char *other = normalize_folder(paths->dir[i], &other_length);
        if (other_length == length && !memcmp(other, folder, length))
            return paths->dir[i];
    }
    return NULL;
}

/* Reads a file from the class paths, those that c can see when it is given. *found receives the
   path it was read from, for the caller to free, or NULL when that is `path` itself in the current
   folder. */
static char *read_from_paths(const Paths *paths, Compiler *c, const char *path, size_t *length,
                             char **found) {
    for (int i = paths->n - 1; i >= 0; i--) {
        if (c && hides_folder(c, paths->dir[i]))
            continue;
        *found = join_path(paths->dir[i], path);
        if (!*found)
            return NULL;
        char *bytes = read_whole_file(*found, length, SIZE_MAX);
        if (bytes)
            return bytes;
        free(*found);
    }
    *found = NULL;
    return read_whole_file(path, length, SIZE_MAX);
}

/* FileLoader.read: a module, searched in the class paths. */
static bool read_module(void *ud, Compiler *c, const char *path, const char **text, size_t *len) {
    char *found;
    char *bytes = read_from_paths(ud, c, path, len, &found);
    if (!bytes)
        return false;
    c->found_at = found ? arena_strndup(&c->k->arena, found, strlen(found)) : NULL;
    free(found);
    *text = arena_strndup(&c->k->arena, bytes, *len);
    free(bytes);
    return true;
}

/* FileLoader.open: the file with exactly this name. */
static bool open_file(void *ud, Compiler *c, const char *path, const char **text, size_t *len) {
    (void)ud;
    char *bytes = read_whole_file(path, len, SIZE_MAX);
    if (!bytes)
        return false;
    *text = arena_strndup(&c->k->arena, bytes, *len);
    free(bytes);
    return true;
}

/* ---- package of the main file ---- */

static bool is_blank(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* Skips blanks and comments. An open block comment reaches to the end. */
static const char *skip_trivia(const char *s, const char *end) {
    for (;;) {
        while (s < end && is_blank(*s))
            s++;
        if (end - s < 2 || *s != '/')
            return s;
        if (s[1] == '/') {
            while (s < end && *s != '\n' && *s != '\r')
                s++;
        } else if (s[1] == '*') {
            s += 2;
            while (end - s >= 2 && !(s[0] == '*' && s[1] == '/'))
                s++;
            s = end - s >= 2 ? s + 2 : end;
        } else {
            return s;
        }
    }
}

/* Finds the folder that "package a.b;" is relative to: "x" for x/a/b/Main.hx. Returns the length of
   that part of `file`. 0 when there is none, or when the folders do not fit the package, which is
   left for the compiler to report. */
static size_t find_package_root(const char *file, const char *text, size_t length) {
    const char *slash = strrchr(file, '/');
    if (!slash)
        return 0;
    size_t folder = (size_t)(slash - file);
    if (*file == '/' && folder == 0)
        return 0;

    const char *end = text + length;
    if (length >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3))
        text += 3;
    text = skip_trivia(text, end);
    if (end - text < 8 || memcmp(text, "package", 7) || !(is_blank(text[7]) || text[7] == ';'))
        return folder;

    const char *names = text + 7;
    const char *rest = names;
    while (rest < end && *rest != ';')
        rest++;

    /* Take the names from the last to the first, and with each one a folder from the path. */
    size_t root = folder;
    bool is_last = true;
    while (rest > names) {
        const char *name_end = rest;
        while (rest > names && rest[-1] != '.')
            rest--;
        const char *name = rest;
        while (name < name_end && is_blank(*name))
            name++;
        while (name_end > name && is_blank(name_end[-1]))
            name_end--;
        size_t n = (size_t)(name_end - name);
        if (n == 0) {
            bool is_unnamed = is_last && rest == names; /* "package ;" */
            return is_unnamed ? folder : 0;
        }
        if (root < n || memcmp(file + root - n, name, n))
            return 0;
        if (root > n && file[root - n - 1] != '/')
            return 0;
        root -= n;
        if (root)
            root--; /* the slash before the folder */
        is_last = false;
        if (rest > names)
            rest--; /* the dot before the name */
    }
    return root;
}

/* ---- resources ---- */

/* Haxe caches the names in each directory it visits. ISO C cannot list a
   directory. Retain the search order of the visited roots per relative
   directory instead. A later -cp only takes precedence over unvisited roots. */
typedef struct ResourceSearch {
    const char *arg;        /* begins with the directory; NULL in a free record */
    size_t prefix;          /* bytes of arg that are the directory, with its slash */
    const char **roots;     /* visited roots, then the others; NULL is the current folder */
    int visited;
} ResourceSearch;

/* The record for a relative directory, new or known. There is one for each argument, so a free one
   always exists. */
static ResourceSearch *ensure_search(ResourceSearch *searches, const char *arg, size_t prefix) {
    while (searches->arg && (searches->prefix != prefix || memcmp(searches->arg, arg, prefix)))
        searches++;
    searches->arg = arg;
    searches->prefix = prefix;
    return searches;
}

/* Reads the file `path`, which is the beginning of `arg`. *found is NULL on entry and receives the
   path below a class path, for the caller to free; it can be set although the result is NULL. */
static char *read_resource(const Paths *paths, ResourceSearch *searches, const char *arg,
                           const char *path, size_t *length, char **found, size_t limit) {
    const char *slash = strrchr(path, '/');
    bool is_in_dot_folder = slash && slash == path + 1 && path[0] == '.';
    if (path[0] == '/' || is_in_dot_folder)
        return read_whole_file(path, length, limit);

    size_t prefix = slash ? (size_t)(slash + 1 - path) : 0;
    ResourceSearch *search = ensure_search(searches, arg, prefix);
    const char **roots = realloc(search->roots, ((size_t)paths->n + 1) * sizeof *roots);
    if (!roots)
        return NULL;
    search->roots = roots;

    /* The visited roots keep their places; the others follow, the last class path first. */
    int count = search->visited;
    for (int i = paths->n - 1; i >= -1; i--) {
        const char *root = i >= 0 ? paths->dir[i] : NULL;
        int j = 0;
        while (j < search->visited && roots[j] != root)
            j++;
        if (j == search->visited)
            roots[count++] = root;
    }

    for (int i = 0; i < count; i++) {
        if (search->visited <= i)
            search->visited = i + 1;
        if (roots[i]) {
            *found = join_path(roots[i], path);
            if (!*found)
                return NULL;
        }
        char *bytes = read_whole_file(*found ? *found : path, length, limit);
        if (bytes)
            return bytes;
        free(*found);
        *found = NULL;
    }
    return NULL;
}

/* Adds the resource of "-r FILE[@NAME]" to the `count` ones before it. The resource sees only class
   paths already specified on the command line. A failure is reported here and adds nothing. */
static bool load_resource(const Paths *paths, ResourceSearch *searches, InputResource *items,
                          int count, const char *arg) {
    const char *at = strchr(arg, '@');
    const char *name = at ? at + 1 : arg;
    if (!*arg || strchr(name, '@')) {
        fputs("Error: : Invalid Resource format, expected file@name.\n", stderr);
        return false;
    }
    size_t path_length = at ? (size_t)(at - arg) : strlen(arg);
    char *path = malloc(path_length + 1);
    if (!path) {
        report_out_of_memory();
        return false;
    }
    memcpy(path, arg, path_length);
    path[path_length] = 0;

    /* Read one byte past the limit to distinguish a full file from a larger one. */
    enum { MAX_RESOURCE = 12000000 };
    char *found = NULL;
    size_t length = 0;
    char *bytes = read_resource(paths, searches, arg, path, &length, &found, MAX_RESOURCE + 1);
    if (!bytes)
        fprintf(stderr, "Error: Resource file not found: %s\n", path);
    else if (length > MAX_RESOURCE)
        fprintf(stderr, "Error: Resource '%s' excess the maximum size of 12MB\n",
                found ? found : path);
    free(found);
    free(path);
    if (!bytes || length > MAX_RESOURCE) {
        free(bytes);
        return false;
    }

    for (int i = 0; i < count; i++) {
        if (!strcmp(items[i].name, name)) {
            fprintf(stderr, "Error: Duplicate resource name %s\n", name);
            free(bytes);
            return false;
        }
    }
    items[count] = (InputResource){name, (unsigned char *)bytes, (int)length};
    return true;
}

/* ---- options ---- */

static int show_usage(void) {
    fputs("Usage: hxl check [options] FILE.hx\n"
          "       hxl run [options] FILE.hx [arguments]\n"
          "       hxl [check | run] [options] PROJECT.hxml [-- arguments]\n"
          "Options: -D NAME[=VALUE]   define a conditional compilation flag\n"
          "         -dce MODE         eval dead code elimination (std | full | no)\n"
          "         -cp DIR           look for modules in DIR as well\n"
          "         -r FILE[@NAME]    embed binary data as a resource (--resource)\n"
          "         --macro CALL      call a macro before anything is typed\n",
          stderr);
    return 2;
}

CliOption find_cli_option(const char *spelling) {
    static const struct {
        const char *spelling;
        CliOption option;
    } options[] = {
        {"-D", OPTION_DEFINE},
        {"--define", OPTION_DEFINE},
        {"-dce", OPTION_DCE},
        {"--dce", OPTION_DCE},
        {"--macro", OPTION_MACRO},
        {"-cp", OPTION_CLASS_PATH},
        {"-p", OPTION_CLASS_PATH},
        {"--class-path", OPTION_CLASS_PATH},
        {"-r", OPTION_RESOURCE},
        {"-resource", OPTION_RESOURCE},
        {"--resource", OPTION_RESOURCE},
    };
    for (size_t i = 0; i < sizeof options / sizeof *options; i++) {
        if (!strcmp(options[i].spelling, spelling))
            return options[i].option;
    }
    return OPTION_NONE;
}

/* What the options collect. Every array has room for all arguments; the texts belong to argv. */
typedef struct Inputs {
    const char **defines;
    const char **macros;
    Paths paths;
    InputResource *resources;     /* their data is ours */
    ResourceSearch *searches;
} Inputs;

/* The define an eliminator mode stands for, NULL when there is no such mode. */
static const char *find_dce_define(const char *mode) {
    if (!strcmp(mode, "std"))
        return "dce=std";
    if (!strcmp(mode, "full"))
        return "dce=full";
    if (!strcmp(mode, "no"))
        return "dce=no";
    return NULL;
}

/* Reads pairs of an option and its value from argv[2] on. Returns the index of the first argument
   that starts no pair, usually the file, or 0 when a value was refused, which is reported here. */
static int parse_options(int argc, char **argv, Inputs *in, BuildOptions *opt) {
    int at = 2;
    for (; at + 1 < argc && argv[at][0] == '-'; at += 2) {
        const char *value = argv[at + 1];
        switch (find_cli_option(argv[at])) {
        case OPTION_NONE:
            return at;
        case OPTION_DEFINE:
            in->defines[opt->ndefines++] = value;
            break;
        case OPTION_DCE: {
            const char *define = find_dce_define(value);
            if (!define) {
                fputs("Error: : Invalid DCE mode, expected std | full | no.\n", stderr);
                return 0;
            }
            in->defines[opt->ndefines++] = define;
            break;
        }
        case OPTION_MACRO:
            in->macros[opt->nmacros++] = value;
            break;
        case OPTION_CLASS_PATH:
            in->paths.dir[in->paths.n++] = value;
            break;
        case OPTION_RESOURCE:
            if (!load_resource(&in->paths, in->searches, in->resources, opt->nresources, value))
                return 0;
            opt->nresources++;
            break;
        }
    }
    return at;
}

/* The compiler takes any text for the modes of its messages, only the command line checks them. */
static bool check_message_mode(const char *define, const Atom *value) {
    if (!value || !strcmp(value->s, "classic") || !strcmp(value->s, "pretty") ||
        !strcmp(value->s, "indent"))
        return true;
    fprintf(stderr,
            "Invalid message reporting mode: \"%s\", expected classic | pretty | indent"
            " (for -D %s).\n",
            value->s, define);
    return false;
}

/* ---- one build ---- */

/* The program to compile. `file` is NULL for a build that only calls macros. */
typedef struct MainFile {
    const char *file;       /* path below its class path; its folders are the package */
    const char *shown;      /* path in messages, borrowed from `found` or the command line */
    char *text;             /* owned, only needed until the program is compiled */
    size_t length;
    char *found;            /* owned: path in the class path it was found in, or NULL */
    char *root;             /* owned: the folder of its root package, or NULL */
} MainFile;

static void free_main_file(MainFile *program) {
    free(program->text);
    free(program->found);
    free(program->root);
}

/* The folder of the root package becomes a class path, so that the other modules next to the
   program are found, and `file` is shortened to the path below it. False when out of memory. */
static bool add_package_root(Paths *paths, MainFile *program) {
    size_t root_length = find_package_root(program->file, program->text, program->length);
    if (!root_length)
        return true;
    size_t before = strlen(program->shown) - strlen(program->file); /* the class path in front */
    program->root = malloc(before + root_length + 1);
    if (!program->root)
        return false;
    memcpy(program->root, program->shown, before + root_length);
    program->root[before + root_length] = 0;
    program->file += root_length + 1;

    const char *given = find_class_path(paths, program->root);
    if (!given) {
        paths->dir[paths->n++] = program->root;
        return true;
    }
    /* the name of the folder is the one it was given by */
    char *again = join_path(given, program->file);
    if (!again)
        return false;
    free(program->found);
    program->shown = program->found = again;
    return true;
}

/* Finds and reads the program and completes the class paths. Returns 0 or, after a report, an exit
   code. The caller frees `program` in both cases. */
static int load_main_file(Paths *paths, const char *name, bool is_project, MainFile *program) {
    while (!strncmp(name, "./", 2))
        name += 2;
    program->file = name;
    program->text = read_from_paths(paths, NULL, name, &program->length, &program->found);
    if (!program->text) {
        fprintf(stderr, "hxl: cannot read %s\n", name);
        return is_project ? 1 : 2;
    }
    /* files of the current folder go by their mere names */
    const char *found = program->found;
    bool is_here = !found || (!strncmp(found, "./", 2) && !strcmp(found + 2, name));
    program->shown = is_here ? name : found;
    if (!add_package_root(paths, program)) {
        report_out_of_memory();
        return 2;
    }
    return 0;
}

/* Reports how the program ended, after everything it has written itself. Returns the exit code. */
static int report_outcome(VM *vm, bool ok, const MessageModes *modes) {
    int status = vm->exit_code;
    if (!ok && !vm->exiting) {
        fprintf(stderr, "%s\n", hxl_error(vm));
        status = 1;
    }
    os_say_flush(vm);
    /* Mode errors follow program diagnostics and do not override Sys.exit. */
    bool reporting_ok = check_message_mode("message.reporting", modes->reporting);
    bool log_format_ok = check_message_mode("message.log_format", modes->log_format);
    if (!(reporting_ok && log_format_ok) && !vm->exiting)
        status = 1;
    return status;
}

static int run_command(int argc, char **argv, Inputs *in, const HxmlBuild *project) {
    bool run = !strcmp(argv[1], "run");
    if (!run && strcmp(argv[1], "check"))
        return show_usage();

    MessageModes modes = {0};
    BuildOptions opt = {
        .defines = in->defines,
        .macros = in->macros,
        .resources = in->resources,
        .message_modes = &modes,
        .check_only = !run,
    };
    int at = parse_options(argc, argv, in, &opt);
    if (!at)
        return 1;
    bool macro_only = project && !project->main && opt.nmacros && at == argc;
    bool has_file = at < argc && argv[at][0] != '-';
    bool has_more = at + 1 < argc; /* arguments of the program, which "check" does not start */
    if (!macro_only && (!has_file || (!run && has_more)))
        return show_usage();

    opt.cli_args = argv + 2;
    opt.ncli_args = at - 2;
    if (project) {
        opt.cli_args = project->args;
        opt.ncli_args = project->nargs;
        opt.project_args = true;
        opt.module_only = !project->main;
        opt.no_target = project->no_target;
        opt.library = project->no_target ? getenv("HAXE_STD_PATH") : NULL;
        opt.modules = project->modules;
        opt.nmodules = project->nmodules;
    }

    MainFile program = {0};
    if (!macro_only) {
        int failure = load_main_file(&in->paths, argv[at], project != NULL, &program);
        if (failure) {
            free_main_file(&program);
            return failure;
        }
    }
    opt.shown = program.shown;

    HxlVM *vm = hxl_new();
    if (!vm) {
        free_main_file(&program);
        report_out_of_memory();
        return 2;
    }
    vm->invocation = argv[0];
    bool ran = false; /* the build runs main itself when a macro waits for the end of the program */
    if (run) {
        opt.ran_main = &ran;
        vm->args = argv + at + 1;
        vm->nargs = argc - at - 1;
    }
    FileLoader loader = {
        .read = read_module,
        .open = open_file,
        .ud = &in->paths,
        .dirs = in->paths.dir,
        .ndirs = in->paths.n,
    };
    bool ok = hxl_build_with(vm, program.file, program.text, program.length, &loader, &opt);
    free(program.text);
    program.text = NULL;

    int status;
    if (ok && project && project->main && !run && vm->pr.no_main) {
        fprintf(stderr, "%s\n", vm->pr.no_main);
        status = 1;
    } else {
        if (ok && run && !ran)
            ok = hxl_main(vm);
        status = report_outcome(vm, ok, &modes);
    }
    hxl_free(vm);
    free_main_file(&program);
    return status;
}

int cli_build(int argc, char **argv, const HxmlBuild *project) {
    if (argc < 3)
        return show_usage();
    size_t room = (size_t)argc;
    const char **texts = calloc(room, 3 * sizeof *texts);
    Inputs in = {
        .resources = calloc(room, sizeof *in.resources),
        .searches = calloc(room, sizeof *in.searches),
    };
    int status = 2;
    if (texts && in.resources && in.searches) {
        in.defines = texts;
        in.macros = texts + argc;
        in.paths.dir = texts + 2 * argc;
        status = run_command(argc, argv, &in, project);
        for (int i = 0; i < argc && in.resources[i].data; i++)
            free(in.resources[i].data);
        for (int i = 0; i < argc && in.searches[i].arg; i++)
            free(in.searches[i].roots);
    } else {
        report_out_of_memory();
    }
    free(in.searches);
    free(in.resources);
    free(texts);
    return status;
}

int main(int argc, char **argv) {
    if (hxml_requested(argc, argv))
        return hxml_main(argc, argv);
    return cli_build(argc, argv, NULL);
}
