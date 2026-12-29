/* The two halves of the command line: hxml.c expands projects, main.c runs one compilation. */
#ifndef HXL_HXML_H
#define HXL_HXML_H

#include <stdbool.h>

/* A single compilation after expanding includes and --each. The original
   arguments remain available to macros independently of the CLI adapter.
   Everything here is borrowed and only has to live until cli_build returns. */
typedef struct HxmlBuild {
    char **args;            /* expanded options, as macros see them */
    int nargs;
    const char **modules;   /* dotted names compiled besides the main file */
    int nmodules;
    bool main;              /* the file is an entry point, not merely a module to compile */
    bool no_target;         /* no --interp, and nobody asked for a run */
} HxmlBuild;

/* Options that hxl reads itself. Each one takes the next argument as its value. */
typedef enum CliOption {
    OPTION_NONE,
    OPTION_DEFINE,
    OPTION_DCE,
    OPTION_MACRO,
    OPTION_CLASS_PATH,
    OPTION_RESOURCE
} CliOption;

/* The option with this spelling, or OPTION_NONE. */
CliOption find_cli_option(const char *spelling);

/* Compiles, and for "run" also starts, one program: argv is "hxl check|run [options] FILE [args]".
   project adds what an HXML file asked for and is NULL otherwise. Returns the exit code. */
int cli_build(int argc, char **argv, const HxmlBuild *project);

/* Whether the first argument that is neither an option nor the value of one names an .hxml file. */
bool hxml_requested(int argc, char **argv);
/* Runs every step of the project in order and stops at the first failure. Returns the exit code. */
int hxml_main(int argc, char **argv);

#endif
