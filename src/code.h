/* Code generator: typed declarations become the program of the VM. The entry points for the compile
 * time machine, code_add() and code_class(), are declared in macro.h. */
#ifndef HXL_CODE_H
#define HXL_CODE_H

#include "typer.h"
#include "vm.h"

/* Fills vm->pr from the typed program. main: the type whose static function "main" starts it, NULL
 * for none. FAILs for expressions that have no code. */
void generate(Compiler *c, VM *vm, Decl *main);
/* cross.c: a program without a target, for macros that write its code themselves */
void prepare_for_output(Compiler *c); /* before onGenerate */
void finish_for_output(Compiler *c);  /* before onAfterGenerate */
const char *explain_missing_entry(Compiler *c, Arena *arena, const Decl *main);

#endif
