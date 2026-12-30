#ifndef LIBHXL_H
#define LIBHXL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* hxlite, embedded. Each VM owns its compiled program, its values and its diagnostics; nothing is
 * shared between two of them. A VM belongs to one thread at a time. That thread needs 1 MB of stack to
 * run programs and 2 MB to compile any source; macOS gives secondary threads less unless told so.
 *
 * Functions that return bool answer false on failure. hxl_error then holds the reason until the
 * next operation on the same VM, and the VM stays usable. */
typedef struct HxlVM HxlVM;

typedef enum {
    HXL_VOID = 0,         /* no result */
    HXL_INT,              /* as.i32 */
    HXL_BOOL,             /* as.boolean */
    HXL_NULL,
    HXL_FLOAT,            /* as.f64 */
    HXL_STRING,           /* as.string: UTF-8, may contain zero bytes */
    HXL_ARRAY,            /* as.ref, like all that follow */
    HXL_OBJECT,           /* a structure or an instance of a class */
    HXL_FUNCTION,
    HXL_NATIVE,           /* a pointer of the host, see hxl_native */
    HXL_OTHER             /* enum values, maps, classes: may be stored and passed on */
} HxlKind;

/* Names a value inside the VM it came from. Use in another VM, after the end of its life, or under
 * another kind is noticed and refused. */
typedef struct {
    const void *vm;
    uint64_t stamp;
    uint32_t slot;
} HxlRef;

typedef struct {
    HxlKind kind;
    union {
        int32_t i32;
        bool boolean;
        double f64;
        struct { const char *bytes; size_t length; } string;
        HxlRef ref;
    } as;
} HxlValue;

HxlVM *hxl_new(void);
void hxl_free(HxlVM *vm);         /* ignored while the VM is running, that is inside a host function */

/* Borrowed diagnostic. After failure it is nonempty until the next operation.
 * A failed compilation lists every error it found, each starting on a new line with
 * "file:line:column: error[CODE]". Lines that start otherwise belong to the error above them.
 * Uncaught script exceptions include available callers, innermost first. */
const char *hxl_error(const HxlVM *vm);

/* New VMs allow all of these operations. Pass zero or a combination of flags to replace
 * that set while the VM is idle. Set it before compiling to cover macros as well.
 * Reload preserves the set. Denied operations throw a catchable Haxe exception.
 * Commands run with the host's privileges. Host callbacks (including output and module
 * resolution) are outside these checks. These flags do not isolate the process. */
enum {
    HXL_FILE_READ  = 1u << 0,  /* includes directories, metadata, cwd and program path */
    HXL_FILE_WRITE = 1u << 1,  /* includes creation, deletion and rename */
    HXL_ENV_READ   = 1u << 2,
    HXL_ENV_WRITE  = 1u << 3,
    HXL_COMMAND    = 1u << 4,  /* Sys.command and sys.io.Process, including its streams */
    HXL_SET_CWD    = 1u << 5,
    HXL_STDIN      = 1u << 6,  /* includes Sys.getChar */
    HXL_ALL_PERMISSIONS = (1u << 7) - 1
};
bool hxl_permissions(HxlVM *vm, unsigned flags);

/* ---- compiling ---- */

/* "game/Main.hx" is the module game.Main and has to say so: give the name below the root of the
 * sources, not a path of the system. The source may be discarded after this call. Compilation must not run main. It replaces the
 * previous program even when it fails, and ends every reference; hxl_reload is the careful way. */
bool hxl_compile(HxlVM *vm, const char *filename, const char *source, size_t length);

/* Another module for later compilations, such as "game/Enemy.hx". The text is copied. The same name
 * again replaces it, a NULL source takes it away. */
bool hxl_source(HxlVM *vm, const char *filename, const char *source, size_t length);

/* Asked during a compilation for modules hxl_source does not have, by the same names. Returns the text,
 * which has to stay until the compilation ends, and its length, or NULL when there is no such module.
 * It is also asked for what need not exist, such as "import.hx" and the modules of the standard library,
 * which it may replace. It may not use the VM. NULL takes the function away. */
typedef const char *(*HxlResolve)(void *user_data, const char *filename, size_t *length);
void hxl_resolver(HxlVM *vm, HxlResolve fn, void *user_data);

/* A flag for "#if name" in later compilations, with the value "1" when value is "". The same name again
 * replaces it, a NULL value takes it away. */
bool hxl_define(HxlVM *vm, const char *name, const char *value);

/* ---- calling hxlite ---- */

/* "Main.tick" names a static function. The number and the types of the arguments are checked before
 * anything runs. An Int is accepted for a Float. Optional parameters at the end may be left out; for
 * a rest parameter any number of values or one array follows. The contents of arrays and structures
 * are not checked. A result that is not of the declared type is a failure, null always passes; *out
 * is only written on success.
 *
 * The first call runs the static initializers. When they fail, so does the call, and the next one
 * starts them again from nothing. */
bool hxl_call(HxlVM *vm, const char *name, size_t argc, const HxlValue *argv, HxlValue *out);

/* Whether the program has this static function. The signature is written "(Int, ?Float) -> String";
 * NULL accepts any. */
bool hxl_has(HxlVM *vm, const char *name, const char *signature);

/* One round of what haxe.Timer, haxe.MainLoop and threads have waiting: runs what is due now and never
 * waits for the rest. *next, which may be NULL, becomes the seconds until something is due again, 0 for at
 * once and a negative number when nothing is left. An event that throws makes the call fail; those after it
 * run in the next round. A program without events succeeds. Events do not survive hxl_reload. */
bool hxl_events(HxlVM *vm, double *next);

/* ---- calling the host ---- */

/* The caller keeps user_data alive until the VM is destroyed. */
typedef bool (*HxlNativeI32)(void *user_data, int32_t argument, int32_t *out);

/* A qualified name such as "Host.twice" denotes an extern static function. */
bool hxl_bind_i32(HxlVM *vm, const char *name, HxlNativeI32 fn, void *user_data);

/* The arguments have the declared kinds, those left out are HXL_NULL. *out starts as HXL_VOID and is
 * checked against the declared result. Returning false throws an exception in the script, with the
 * text given to hxl_fail. The function may use the VM, calls into the script included, but may not
 * compile, reload or free it. A rest parameter arrives as one array. */
typedef bool (*HxlNative)(HxlVM *vm, void *user_data, size_t argc, const HxlValue *argv, HxlValue *out);

/* The signature, unless NULL, has to agree with the extern declaration, or compilation fails. For a
 * program that is there already the call fails.
 * A method of an extern class receives the object first: "Body.move" with "(Float) -> Void" is called
 * with two arguments. "Body.new" makes the object. */
bool hxl_bind(HxlVM *vm, const char *name, const char *signature, HxlNative fn, void *user_data);
/* The functions nobody has bound of the extern classes the program uses, called or not: index 0, 1, ... until
 * the result is false.
 * Calling one throws. *signature is what hxl_bind takes, NULL for the accessors of properties. The texts
 * live as long as the program. name and signature may be NULL. */
bool hxl_unbound(HxlVM *vm, size_t index, const char **name, const char **signature);
bool hxl_fail(HxlVM *vm, const char *message);          /* always false */

/* Like hxl_fail with any value: an enum value, an object of a class that extends haxe.Exception, or what
 * hxl_exception gave. The script catches it by its own type. Always false. */
bool hxl_throw(HxlVM *vm, const HxlValue *value);

/* The value nobody caught when the last call into the script failed, borrowed like a result. False when
 * that call succeeded or failed for another reason: a wrong argument, a limit, Sys.exit. */
bool hxl_exception(HxlVM *vm, HxlValue *out);

/* ---- values ---- */

/* Strings and references that a function hands out are borrowed. Inside a host function they last
 * until it returns, elsewhere until the next hxl_call, hxl_method, hxl_apply or hxl_create has
 * finished (or hxl_get of a property), which may still use them. hxl_keep makes a reference last until hxl_release. Copy the bytes of a string
 * to keep them. Compiling and reloading end all references. */
bool hxl_keep(HxlVM *vm, const HxlValue *value);
bool hxl_release(HxlVM *vm, const HxlValue *value);     /* kept once or more, one release ends it */

/* A loop that borrows many values without a call in between, or inside one host function, ends them
 * itself: size_t scope = hxl_scope(vm); ... hxl_scope_end(vm, scope); Kept references stay. */
size_t hxl_scope(const HxlVM *vm);
void hxl_scope_end(HxlVM *vm, size_t scope);

HxlValue hxl_int(int32_t v);
HxlValue hxl_bool(bool v);
HxlValue hxl_float(double v);
HxlValue hxl_null(void);
HxlValue hxl_string(const char *text);                  /* borrows a terminated text */
HxlValue hxl_bytes(const char *text, size_t length);    /* the same with a length */

bool hxl_array(HxlVM *vm, HxlValue *out);               /* a new empty one */
bool hxl_length(HxlVM *vm, const HxlValue *array, size_t *out);
bool hxl_at(HxlVM *vm, const HxlValue *array, size_t index, HxlValue *out);
bool hxl_put(HxlVM *vm, const HxlValue *array, size_t index, const HxlValue *value);     /* index == length appends */

bool hxl_object(HxlVM *vm, HxlValue *out);              /* a new empty structure */
bool hxl_create(HxlVM *vm, const char *class_name, size_t argc, const HxlValue *argv, HxlValue *out);
bool hxl_get(HxlVM *vm, const HxlValue *object, const char *field, HxlValue *out);       /* calls get_field where there is no variable */
bool hxl_set(HxlVM *vm, const HxlValue *object, const char *field, const HxlValue *value);
bool hxl_method(HxlVM *vm, const HxlValue *object, const char *name, size_t argc, const HxlValue *argv, HxlValue *out);
bool hxl_apply(HxlVM *vm, const HxlValue *function, size_t argc, const HxlValue *argv, HxlValue *out);
const char *hxl_class(HxlVM *vm, const HxlValue *object);        /* name of its class or NULL */

/* Enum values, kind HXL_OTHER. hxl_enum answers the name of the constructor with its number and how
 * many parameters it has, or NULL when the value is something else. "Shape.Circle" names what
 * hxl_enum_create makes; the parameters are checked like the arguments of a function. */
const char *hxl_enum(HxlVM *vm, const HxlValue *value, size_t *index, size_t *count);
bool hxl_enum_get(HxlVM *vm, const HxlValue *value, size_t index, HxlValue *out);
bool hxl_enum_create(HxlVM *vm, const char *name, size_t argc, const HxlValue *argv, HxlValue *out);

/* A new array with the keys of a Map with Int, String or object keys, or with the names of the
 * variables of an object. The values of a map are reached with hxl_method: "get", "set", "exists". */
bool hxl_keys(HxlVM *vm, const HxlValue *object, HxlValue *out);

/* haxe.io.Bytes, when the program uses it. hxl_blob copies; without data the bytes are zero.
 * hxl_blob_data gives the bytes themselves, to read and to write, as long as the reference lasts. */
bool hxl_blob(HxlVM *vm, const void *data, size_t size, HxlValue *out);
void *hxl_blob_data(HxlVM *vm, const HxlValue *bytes, size_t *size);

/* Static variables, "Main.score". A property without storage goes through its get_score and set_score. */
bool hxl_get_static(HxlVM *vm, const char *name, HxlValue *out);
bool hxl_set_static(HxlVM *vm, const char *name, const HxlValue *value);

/* Wraps a pointer as an instance of an extern class; hxl_pointer accepts the names of its base classes. drop, unless NULL, runs once when the script no
 * longer reaches the object, or with the VM; it may not use the VM: calls made from it are refused. */
typedef void (*HxlDrop)(void *user_data, void *pointer);
bool hxl_native(HxlVM *vm, const char *class_name, void *pointer, HxlDrop drop, void *user_data, HxlValue *out);
void *hxl_pointer(HxlVM *vm, const HxlValue *native, const char *class_name);            /* NULL when it is something else */

/* ---- reloading ---- */

typedef struct {
    const char *const *functions;    /* pairs "Main.update", "(Float) -> Void" the new program must have */
    size_t function_count;           /* number of pairs */
    const char *const *state;        /* static variables carried over, "Main.score" */
    size_t state_count;
} HxlReload;

/* Compiles a candidate, runs its static initializers, checks it and moves the chosen state. Only then
 * does it take the place of the running program. After any failure the old program, its state and
 * all references are as before. State is copied by value: numbers, strings, arrays, structures, maps,
 * enum values, host objects and instances of classes whose fields have not changed. A variable needs
 * the same type in both programs. Functions cannot be carried over. */
bool hxl_reload(HxlVM *vm, const char *filename, const char *source, size_t length, const HxlReload *options);

/* ---- limits ---- */

/* Configure each script value stack before the first execution. Sizes in
 * bytes, multiples of 16, minimum 2048. Zero selects the default: 8 KiB
 * initially, up to 16 MiB on the main thread and 2 MiB on workers. An
 * explicit maximum applies to both. The maximum limits live logical slots,
 * including call headroom, not allocated bytes. For a total budget use
 * hxl_limit_memory. Successful reloads retain the configuration. For automatic
 * sizing, explicit collection may reuse a larger idle block (up to 64 KiB)
 * for the main stack. An explicit initial size keeps its original block. */
bool hxl_configure_stack(HxlVM *vm, size_t initial_bytes, size_t maximum_bytes);

/* Bytes the VM may hold at any time, compiler and macros included; 0 takes the limit away. Garbage is
 * collected before a limit is reported. A call or compilation that needs more fails. */
void hxl_limit_memory(HxlVM *vm, size_t bytes);
/* Loop turns and function calls of one call from the host, with everything it causes, or of the
 * macros of one compilation; 0 takes the limit away. Scripts cannot catch either failure.
 * Time spent in host functions and in the compiler itself is not counted. */
void hxl_limit_steps(HxlVM *vm, uint64_t steps);

typedef struct {
    size_t memory, peak_memory;      /* bytes held now and at most since hxl_new */
    uint64_t steps;                  /* of the last call */
    uint64_t collections;
    size_t references;               /* borrowed and kept */
} HxlUsage;
HxlUsage hxl_usage(const HxlVM *vm);
void hxl_collect(HxlVM *vm);         /* collect garbage and release spare stack blocks */

/* Receives what the program and its macros print. NULL goes back to the standard streams. The function
 * may read values, but may not compile or reload. */
typedef void (*HxlOutput)(void *user_data, const char *text, size_t length, bool error);
void hxl_output(HxlVM *vm, HxlOutput fn, void *user_data);

#ifdef __cplusplus
}
#endif

#endif
