/* Entry points used by the command line and native tests. */
#ifndef HXL_DRIVER_H
#define HXL_DRIVER_H
#include "code.h"

/* A file given with --resource. The data stays with the caller. */
typedef struct {
    const char *name;
    unsigned char *data;
    int length;
} InputResource;

/* How the final defines want messages to look, NULL for a define that is not set. */
typedef struct {
    Atom *reporting, *log_format;
} MessageModes;

/* What the command line adds to a compilation. Everything is borrowed for the time of the build. */
struct BuildOptions {
    const char *const *defines;      /* "name" or "name=value" */
    const char *const *macros;       /* calls made before anything is typed */
    const InputResource *resources;
    int ndefines, nmacros, nresources;
    char *const *cli_args;           /* original option pairs, valid only during this build */
    int ncli_args;
    bool module_only;                /* type the listed modules without selecting a main */
    bool project_args;               /* expanded HXML, including the target and main */
    const char *const *modules;      /* other modules explicitly requested in the project */
    int nmodules;
    MessageModes *message_modes;     /* optional output, interned for the life of the VM */
    bool check_only;
    bool no_target;      /* the project names none: types and macros only, as "cross" */
    const char *library; /* with no_target: the folder of the library the program sees */
    bool *ran_main;                  /* CLI run only: set when a hook made main run first */
    const char *shown;               /* where the program was found, NULL when that is its name */
};
typedef struct BuildOptions BuildOptions;

/* Compiles src as the program of vm. file names the main module; NULL builds macros only.
 * loader and opt may be NULL. On false hxl_error() has the message. */
bool hxl_build_with(VM *vm, const char *file, const char *src, size_t len, const FileLoader *loader,
                    const BuildOptions *opt);
#define hxl_build(vm, file, src, len, loader) hxl_build_with(vm, file, src, len, loader, NULL)

#ifndef HXL_SINGLE_FILE
/* Runs the compiled program with its event loop. Sys.exit counts as success, see VM.exit_code. */
bool hxl_main(VM *vm);
#endif
#endif
