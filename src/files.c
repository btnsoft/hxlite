/* Natives of sys.io.OpenFiles that ISO C can provide: opening, reading, writing, seeking, and what
 * is known about a file by trying to open it. src/std/sys/io/OpenFiles.hx declares them all.
 * Folders, file details, the environment and commands need the operating system: os.c.
 *
 * Several oddities of the reference interpreter are kept on purpose and marked where they appear:
 * when Sys.stderr() is written, where the end of an output is for a seek, and what follows a failed
 * seek of an input.
 *
 * Sections: streams, open and close, output, input, position, paths, table. */
#include "vm.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define FN(name) static bool name(VM *vm, Value *a, int n, Value *ret)
#define UNUSED (void)vm, (void)a, (void)n, (void)ret
#define NEED_S(i)                                                                                  \
    do {                                                                                           \
        if (!is_obj(a[i], O_STR))                                                                  \
            return vm_throw(vm, "Null Access");                                                    \
    } while (0)
#define S(i) (AS(Str, a[i])->s)

enum {
    STDIN_FD,
    STDOUT_FD,
    STDERR_FD,
    FIRST_FILE_FD,          /* numbers from here on index VM.files */
    READ_AHEAD = 65536,     /* how many bytes the reference takes from an input at once */
    STDERR_ROOM = 65536     /* bytes written to Sys.stderr() that wait at most */
};

/* A file of the program. The slot is free when stream is NULL. */
typedef struct HxlFile {
    FILE *stream;
    unsigned permissions;   /* required by the mode, also checked after a policy change */
    /* Output: SeekEnd uses the extent before flushing pending writes. */
    long extent;            /* the end as of the last flush, -1 where the end is not tracked */
    long pending;           /* the position after writes that are not flushed yet, or -1 */
    /* Input: what the reference has consumed, and where its prefetched bytes end. */
    bool input;             /* opened for reading only */
    long read_at, read_end;
    long bias;              /* logical tell minus physical position */
} HxlFile;

/* ---- streams ---- */

/* The stream with this number, NULL when it is closed, unknown or no number at all. */
static FILE *find_stream(VM *vm, Value v) {
    int fd = v.t == V_INT ? v.u.i : -1;
    if (fd == STDIN_FD)
        return stdin;
    if (fd == STDOUT_FD)
        return stdout;
    if (fd == STDERR_FD)
        return stderr;
    if (fd < 0 || fd - FIRST_FILE_FD >= vm->nfiles)
        return NULL;
    return vm->files[fd - FIRST_FILE_FD].stream;
}

/* The slot behind a number that find_stream knows as a file of the program. */
static HxlFile *file_slot(VM *vm, int fd) {
    return &vm->files[fd - FIRST_FILE_FD];
}

/* The host can narrow the permissions between calls while a script still has a file open.
 * Standard output and error are the host's output channels. Only stdin supplies input. */
static bool allow_stream(VM *vm, Value handle, unsigned direction) {
    int fd = handle.t == V_INT ? handle.u.i : -1;
    if (fd == STDIN_FD) {
        REQUIRE_PERMISSION(vm, HXL_STDIN, "Sys.stdin");
        if (direction == HXL_FILE_WRITE)
            return vm_throw(vm, "Bad file descriptor");
    } else if (fd == STDOUT_FD || fd == STDERR_FD) {
        if (direction == HXL_FILE_READ)
            return vm_throw(vm, "Bad file descriptor");
    } else if (fd >= FIRST_FILE_FD && fd - FIRST_FILE_FD < vm->nfiles) {
        HxlFile *slot = file_slot(vm, fd);
        if (slot->stream)
            REQUIRE_PERMISSION(vm, slot->permissions | direction, "file access");
    }
    return true;
}

/* What errno says. ISO C does not promise that every failure sets it: clear it before the call. */
static const char *system_reason(const char *otherwise) {
    return errno ? strerror(errno) : otherwise;
}

/* Shows what waits for Sys.stderr(). done: the program ended by itself, and the standard output
   goes first. */
void errs_flush(VM *vm, bool done) {
    if (!vm->errs.n)
        return;
    if (done)
        os_say_flush(vm);
    os_stderr_bytes(vm->errs.s, vm->errs.n);
    buf_free(&vm->errs);
    buf_init(&vm->errs, &vm->mem);
}

/* ---- open and close ---- */

/* The index of a free slot. It is empty, so nothing has to be undone when opening fails. */
static int ensure_free_slot(VM *vm) {
    int slot = 0;
    while (slot < vm->nfiles && vm->files[slot].stream)
        slot++;
    if (slot == vm->nfiles) {
        vm->files = mem_realloc(&vm->mem, vm->files, sizeof *vm->files * ((size_t)slot + 1));
        vm->files[slot] = (HxlFile){0};
        vm->nfiles++;
    }
    return slot;
}

/* path, mode of fopen -> number */
FN(f_open) {
    UNUSED;
    NEED_S(0);
    NEED_S(1);
    const char *path = S(0), *mode = S(1);
    const bool updates = strchr(mode, '+') != NULL;
    unsigned access = mode[0] == 'r' ? HXL_FILE_READ : HXL_FILE_WRITE;
    if (updates)
        access = HXL_FILE_READ | HXL_FILE_WRITE;
    REQUIRE_PERMISSION(vm, access, "File.open");
    errno = 0;
    int slot = ensure_free_slot(vm);
    FILE *f = os_open(path, mode);
    if (!f && mode[0] == 'r' && updates) { /* an update creates the file it does not find */
        errno = 0;
        f = os_open(path, "w+b");
    }
    if (!f)
        return vm_throw(vm, "%s: %s", path, system_reason("Cannot open file"));

    long extent = mode[0] == 'w' ? 0 : -1;
    if ((mode[0] == 'a' || updates) && fseek(f, 0, SEEK_END) == 0) {
        extent = ftell(f);
        if (mode[0] != 'a')
            rewind(f);
    }
    vm->files[slot] = (HxlFile){
        .stream = f,
        .permissions = access,
        .extent = extent,
        .pending = -1,
        .input = mode[0] == 'r' && !updates,
    };
    *ret = INTV(slot + FIRST_FILE_FD);
    return true;
}

FN(f_close) {
    UNUSED;
    FILE *f = find_stream(vm, a[0]);
    if (f && a[0].u.i >= FIRST_FILE_FD) { /* the standard streams stay open */
        fclose(f);
        file_slot(vm, a[0].u.i)->stream = NULL;
    }
    return true;
}

/* The end of the VM: whatever the program has left open. */
void files_close(VM *vm) {
    for (int i = 0; i < vm->nfiles; i++) {
        if (vm->files[i].stream)
            fclose(vm->files[i].stream);
    }
    mem_free(&vm->mem, vm->files);
    vm->files = NULL;
    vm->nfiles = 0;
}

/* ---- output ---- */

/* number, bytes, offset, count */
FN(f_write) {
    UNUSED;
    if (!allow_stream(vm, a[0], HXL_FILE_WRITE))
        return false;
    if (!is_obj(a[1], O_BYTES) || AS(BytesO, a[1])->regex)
        return vm_throw(vm, "Null Access");
    NOT_NULL(1 << 2 | 1 << 3);
    BytesO *bytes = AS(BytesO, a[1]);
    int fd = a[0].u.i, offset = a[2].u.i, count = a[3].u.i;
    if (offset < 0 || count < 0 || offset > bytes->n - count)
        return vm_throw(vm, "Invalid range");
    const char *from = (const char *)bytes->b + offset;
    size_t length = (size_t)count;

    if (vm->out && (fd == STDOUT_FD || fd == STDERR_FD)) { /* the host takes both */
        vm->out(vm->out_ud, from, length, fd);
        return true;
    }
    FILE *f = find_stream(vm, a[0]);
    if (!f)
        return vm_throw(vm, "Bad file descriptor");
    if (fd == STDERR_FD) {
        /* waits for flush, a full buffer or the end of the program, as in the reference */
        if (vm->errs.n + length > STDERR_ROOM)
            errs_flush(vm, false);
        buf_put(&vm->errs, from, length);
        return true;
    }
    errno = 0;
    bool written =
        fd == STDOUT_FD ? os_say(vm, from, length) : fwrite(from, 1, length, f) == length;
    if (!written)
        return vm_throw(vm, "%s", system_reason("Cannot write to file"));
    if (fd >= FIRST_FILE_FD && count)
        file_slot(vm, fd)->pending = ftell(f);
    return true;
}

/* Pending writes have reached the file and count for its extent from now on. */
static void commit_extent(VM *vm, int fd) {
    if (fd < FIRST_FILE_FD)
        return;
    HxlFile *slot = file_slot(vm, fd);
    if (slot->extent >= 0 && slot->pending > slot->extent)
        slot->extent = slot->pending;
    slot->pending = -1;
}

FN(f_flush) {
    UNUSED;
    if (!allow_stream(vm, a[0], 0))
        return false;
    FILE *f = find_stream(vm, a[0]);
    if (f == stdout) {
        if (!vm->out)
            os_say_flush(vm);
    } else if (f == stderr) {
        if (!vm->out)
            errs_flush(vm, false);
    } else if (f && f != stdin && fflush(f) == 0) {
        commit_extent(vm, a[0].u.i);
    }
    return true;
}

/* ---- input ---- */

/* Follows the cursor of the reference after `count` bytes were read, see seek_input. The standard
   input keeps its own books in os.c. */
static void note_input_read(VM *vm, Value v, int count) {
    if (v.t != V_INT || v.u.i < FIRST_FILE_FD || count <= 0 || v.u.i - FIRST_FILE_FD >= vm->nfiles)
        return;
    HxlFile *slot = file_slot(vm, v.u.i);
    if (!slot->input || !slot->stream)
        return;
    if (slot->read_at > LONG_MAX - count)
        return;
    slot->read_at += count;
    long at = slot->read_at;
    if (at > slot->read_end) { /* the prefetched bytes were used up: the reference takes more */
        long base = at - count;
        if (base < slot->read_end)
            base = slot->read_end;
        bool fits = at - base < READ_AHEAD && base <= LONG_MAX - READ_AHEAD;
        slot->read_end = fits ? base + READ_AHEAD : at;
    }
}

/* Haxe code turns the result of an ended input into haxe.io.Eof. Where the program was compiled
   without that class, the reference fails here instead. */
static bool finish_input(VM *vm) {
    return !vm->pr.eof_elided || vm_eval_error(vm, "[0] Instance prototype not found: haxe.io.Eof");
}

/* number -> the next byte, -1 at the end */
FN(f_getc) {
    UNUSED;
    if (!allow_stream(vm, a[0], HXL_FILE_READ))
        return false;
    FILE *f = find_stream(vm, a[0]);
    int c = EOF;
    if (f == stdin) {
        unsigned char byte;
        if (os_hear(vm, &byte, 1) == 1)
            c = byte;
    } else if (f) {
        c = fgetc(f);
    }
    *ret = INTV(c == EOF ? -1 : c);
    if (c == EOF)
        return finish_input(vm);
    note_input_read(vm, a[0], 1);
    return true;
}

/* number, bytes, offset, count -> how many were read */
FN(f_read) {
    UNUSED;
    if (!allow_stream(vm, a[0], HXL_FILE_READ))
        return false;
    if (!is_obj(a[1], O_BYTES) || AS(BytesO, a[1])->regex)
        return vm_throw(vm, "Null Access");
    NOT_NULL(1 << 2 | 1 << 3);
    BytesO *bytes = AS(BytesO, a[1]);
    int offset = a[2].u.i, count = a[3].u.i;
    if (offset < 0 || count < 0 || offset > bytes->n - count)
        return vm_throw(vm, "Invalid range");
    FILE *f = find_stream(vm, a[0]);
    int got = 0;
    if (f == stdin)
        got = (int)os_hear(vm, bytes->b + offset, (size_t)count);
    else if (f)
        got = (int)fread(bytes->b + offset, 1, (size_t)count, f);
    *ret = INTV(got);
    if (got == 0)
        return finish_input(vm);
    note_input_read(vm, a[0], got);
    return true;
}

FN(f_eof) {
    UNUSED;
    if (!allow_stream(vm, a[0], 0))
        return false;
    FILE *f = find_stream(vm, a[0]);
    *ret = BOOLV(!f || feof(f));
    return true;
}

/* ---- position ---- */

enum { FROM_BEGIN, FROM_CURRENT, FROM_END };

/* Moves an input as the reference does. `current` is the position of the stream.
 *
 * A failed input seek to -1 has the same return value as the requested position on eval. The
 * logical cursor becomes -1 but the next read starts at the underlying stream position, past any
 * prefetched bytes. bias keeps the difference for tell and for the next seek from here. */
static bool seek_input(VM *vm, HxlFile *slot, long current, long offset, int from) {
    FILE *f = slot->stream;
    long size = -1; /* only needed, and only measured, where the target depends on it */
    if (from == FROM_END || offset < 0) {
        if (fseek(f, 0, SEEK_END))
            return vm_throw(vm, "%s", system_reason("Invalid position"));
        size = ftell(f);
        if (fseek(f, current, SEEK_SET) || size < 0)
            return vm_throw(vm, "Invalid position");
    }
    int64_t base = 0;
    if (from == FROM_CURRENT)
        base = current + slot->bias;
    else if (from == FROM_END)
        base = size;
    if (offset > 0 && base > LONG_MAX - offset)
        return vm_throw(vm, "Invalid position");

    int64_t target = base + offset;
    if (target < -1)
        return vm_eval_error(vm, "Sys_error(\"Invalid argument\")");
    if (target == -1) {
        long end = slot->read_end;
        if (size >= 0 && end > size)
            end = size;
        if (end < current)
            end = current;
        if (fseek(f, end, SEEK_SET))
            return vm_throw(vm, "Invalid position");
        slot->bias = -1 - end;
        slot->read_at = slot->read_end = end;
        return true;
    }
    if (fseek(f, (long)target, SEEK_SET))
        return vm_throw(vm, "%s", system_reason("Invalid position"));
    slot->bias = 0;
    slot->read_at = (long)target;
    /* a target among the prefetched bytes keeps them */
    if (target > slot->read_end || target < slot->read_end - READ_AHEAD)
        slot->read_end = (long)target;
    return true;
}

/* number, offset, FROM_* */
FN(f_seek) {
    UNUSED;
    if (!allow_stream(vm, a[0], 0))
        return false;
    NOT_NULL(1 << 1 | 1 << 2);
    FILE *f = find_stream(vm, a[0]);
    int fd = a[0].u.i, from = a[2].u.i;
    long offset = a[1].u.i;
    if (!f)
        return vm_throw(vm, "Bad file descriptor");
    if (from < FROM_BEGIN || from > FROM_END)
        return vm_throw(vm, "Invalid position");

    /* Programs of the command line follow the reference to the letter; hosts and macros do not. */
    if (fd >= FIRST_FILE_FD && file_slot(vm, fd)->input && vm->invocation && !vm->mac) {
        long current = ftell(f);
        if (current >= 0)
            return seek_input(vm, file_slot(vm, fd), current, offset, from);
    }
    if (from == FROM_END && fd >= FIRST_FILE_FD) {
        const HxlFile *slot = file_slot(vm, fd);
        if (slot->pending >= 0 && slot->extent >= 0) {
            if (offset > LONG_MAX - slot->extent)
                return vm_throw(vm, "Invalid position");
            offset += slot->extent;
            from = FROM_BEGIN;
        }
    }
    static const int whence[] = {
        [FROM_BEGIN] = SEEK_SET,
        [FROM_CURRENT] = SEEK_CUR,
        [FROM_END] = SEEK_END,
    };
    errno = 0;
    bool moved = f == stdin ? os_hear_at(offset, whence[from]) >= 0
                            : fseek(f, offset, whence[from]) == 0;
    if (!moved)
        return vm_throw(vm, "%s", system_reason("Invalid position"));
    commit_extent(vm, fd); /* moving a stream writes what was pending */
    return true;
}

FN(f_tell) {
    UNUSED;
    if (!allow_stream(vm, a[0], 0))
        return false;
    FILE *f = find_stream(vm, a[0]);
    long at = 0;
    if (f == stdin) {
        at = os_hear_at(0, -1); /* -1 is what the reference says of a pipe */
    } else if (f) {
        at = ftell(f);
        if (at < 0)
            at = 0;
        else if (a[0].u.i >= FIRST_FILE_FD)
            at += file_slot(vm, a[0].u.i)->bias;
    }
    *ret = INTV((int32_t)at);
    return true;
}

/* ---- paths ----
 * os_kind answers -1 in a library without the system, see HXL_NO_OS. The rest is found out by
 * opening the file then. */

static bool is_directory(VM *vm, const char *path) {
    int kind = os_kind(vm, path);
    if (kind >= 0)
        return kind == 2;
    /* A directory can be opened for reading on some systems, but nothing can be read from it. */
    FILE *f = os_open(path, "rb");
    if (!f)
        return false;
    fgetc(f);
    bool refused = ferror(f) != 0;
    fclose(f);
    return refused;
}

/* Whether the path can be opened for reading. errno tells why not. */
static bool can_open(const char *path) {
    FILE *f = os_open(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

FN(f_exists) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "FileSystem.exists");
    NEED_S(0);
    int kind = os_kind(vm, S(0));
    *ret = BOOLV(kind >= 0 ? kind > 0 : can_open(S(0)));
    return true;
}

FN(f_is_dir) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "FileSystem.isDirectory");
    NEED_S(0);
    *ret = BOOLV(is_directory(vm, S(0)));
    return true;
}

/* path, whether it is meant to be a directory */
FN(f_remove) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_WRITE, "FileSystem.delete");
    NEED_S(0);
    const char *path = S(0);
    const bool want_directory = a[1].u.i != 0;
    if (os_kind(vm, path) >= 0) {
        if (want_directory)
            return os_drop(vm, path);
        return !os_unlink(path) || vm_throw(vm, "%s: %s", path, strerror(errno));
    }

    const bool found_directory = is_directory(vm, path);
    const char *why;
    errno = 0;
    if (found_directory != want_directory) {
        if (!can_open(path))
            why = system_reason("No such file or directory");
        else
            why = found_directory ? "Operation not permitted" : "Not a directory";
    } else {
        if (!os_unlink(path))
            return true;
        why = system_reason(want_directory ? "Cannot remove directory" : "Cannot remove file");
    }
    if (want_directory)
        return vm_throw(vm, "%s(rmdir, %s)", why, path);
    return vm_throw(vm, "%s: %s", path, why);
}

FN(f_rename) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_WRITE, "FileSystem.rename");
    NEED_S(0);
    NEED_S(1);
    errno = 0;
    return !os_rename(S(0), S(1)) || vm_throw(vm, "%s", system_reason("Cannot rename file"));
}

/* ---- table ---- */

/* The native behind a method of OpenFiles. A new one needs its declaration there and an entry here,
   or in os_native when it calls the system. */
Native file_native(const char *name) {
    static const struct {
        const char *name;
        Native native;
    } natives[] = {
        {"open", f_open},
        {"close", f_close},
        {"write", f_write},
        {"flush", f_flush},
        {"getc", f_getc},
        {"read", f_read},
        {"seek", f_seek},
        {"tell", f_tell},
        {"eof", f_eof},
        {"exists", f_exists},
        {"isDirectory", f_is_dir},
        {"remove", f_remove},
        {"rename", f_rename},
    };
    static const char owner[] = "sys.io.OpenFiles.";
    if (strncmp(name, owner, sizeof owner - 1))
        return NULL;
    const char *method = name + sizeof owner - 1;
    for (size_t i = 0; i < sizeof natives / sizeof *natives; i++) {
        if (!strcmp(natives[i].name, method))
            return natives[i].native;
    }
    return os_native(method);
}
