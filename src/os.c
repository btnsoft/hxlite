/* What sys.FileSystem and Sys need beyond ISO C: folders, file details, the current folder, the
 * environment, commands, single keys and the standard input. This is the only file that calls the
 * operating system.
 *
 * Which code serves which system:
 *
 *   OS_WINDOWS   _WIN32. The C runtime and a few functions of kernel32, declared here.
 *   OS_POSIX     __unix__ or __APPLE__. macOS differs in the names of the environment and of the
 *                file times only.
 *   neither      HXL_NO_OS, or a system this file does not know. The natives report UNSUPPORTED,
 *                files.c finds out by opening files what it can, and the library is plain ISO C17.
 *
 * Each section below has the two systems side by side under #ifdef OS_WINDOWS, followed by the
 * natives both share. A new native needs an entry in os_native and a line in the list of NONE.
 *
 * Sections: system calls, paths, folders and details, environment, commands, standard streams,
 * without a system, table. */
#if !defined(HXL_NO_OS) && !defined(_WIN32) && !defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700 /* the declarations below, under -std=c17 */
#endif
#include "vm.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The spaces after the "#" matter here and wherever this file has them: tools/Amalgamate.hx moves
 * every "#include <" it finds to the top of dist/libhxl.c, and it ends every "#define" with the
 * file. Written like this, both stay inside their condition. */
#if defined(HXL_NO_OS)
#elif defined(_WIN32)
#  define OS_WINDOWS
#  include <conio.h>
#  include <direct.h>
#  include <io.h>
#  include <sys/types.h>
#  include <sys/stat.h>
#elif defined(__unix__) || defined(__APPLE__)
#  define OS_POSIX
#  include <dirent.h>
#  include <fcntl.h>
#  include <poll.h>
#  include <signal.h>
#  include <spawn.h>
#  include <sys/types.h>
#  include <sys/stat.h>
#  include <sys/wait.h>
#  include <termios.h>
#  include <unistd.h>
#  if defined(__APPLE__)
#    include <crt_externs.h>
#  else
extern char **environ;
#  endif
#endif

#define FN(name) static bool name(VM *vm, Value *a, int n, Value *ret)
#define UNUSED (void)vm, (void)a, (void)n, (void)ret

#if defined(OS_WINDOWS) || defined(OS_POSIX)

#define NEED_S(i)                                                                                  \
    do {                                                                                           \
        if (!is_obj(a[i], O_STR))                                                                  \
            return vm_throw(vm, "Null Access");                                                    \
    } while (0)
#define S(i) (AS(Str, a[i])->s)

/* ---- system calls ----
 * Both systems provide the same functions on UTF-8 paths: read_info, make_dir, remove_dir,
 * read_cwd, resolve_path, change_dir, os_open, os_unlink and os_rename. Those that return an int
 * follow the C library: 0, or not 0 with errno. */

#ifdef OS_WINDOWS
/* The few system calls the C runtime has no name for. windows.h would bring thousands of names into
 * the single file of dist/, so they are declared here. */
typedef struct {
    unsigned long low, high;
} WinTime;

typedef struct {
    unsigned long attributes;
    WinTime created, accessed, written;
    unsigned long volume, size_high, size_low, links, index_high, index_low;
} WinInfo;

__declspec(dllimport) void *__stdcall CreateFileW(const wchar_t *, unsigned long, unsigned long,
                                                  void *, unsigned long, unsigned long, void *);
__declspec(dllimport) int __stdcall CloseHandle(void *);
__declspec(dllimport) int __stdcall GetFileInformationByHandle(void *, WinInfo *);
__declspec(dllimport) int __stdcall MoveFileExW(const wchar_t *, const wchar_t *, unsigned long);
__declspec(dllimport) unsigned long __stdcall GetLastError(void);

typedef struct {
    unsigned long size;
    void *security;
    int inherit;
} WinSecurity;

typedef struct {
    unsigned long size;
    wchar_t *reserved, *desktop, *title;
    unsigned long x, y, width, height, columns, rows, fill, flags;
    unsigned short show, reserved_size;
    unsigned char *reserved_data;
    void *in, *out, *err;
} WinStart;

typedef struct {
    void *process, *thread;
    unsigned long process_id, thread_id;
} WinProcess;

__declspec(dllimport) int __stdcall CreatePipe(void **, void **, WinSecurity *, unsigned long);
__declspec(dllimport) int __stdcall SetHandleInformation(void *, unsigned long, unsigned long);
__declspec(dllimport) int __stdcall CreateProcessW(const wchar_t *, wchar_t *, void *, void *, int,
                                                   unsigned long, void *, const wchar_t *,
                                                   WinStart *, WinProcess *);
__declspec(dllimport) int __stdcall PeekNamedPipe(void *, void *, unsigned long, unsigned long *,
                                                  unsigned long *, unsigned long *);
__declspec(dllimport) int __stdcall WriteFile(void *, const void *, unsigned long, unsigned long *,
                                              void *);
__declspec(dllimport) int __stdcall ReadFile(void *, void *, unsigned long, unsigned long *,
                                             void *);
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *, unsigned long);
__declspec(dllimport) int __stdcall GetExitCodeProcess(void *, unsigned long *);
__declspec(dllimport) void __stdcall Sleep(unsigned long);
__declspec(dllimport) unsigned __stdcall GetConsoleOutputCP(void);
__declspec(dllimport) int __stdcall SetConsoleOutputCP(unsigned);
__declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableW(const wchar_t *, wchar_t *,
                                                                      unsigned long);
__declspec(dllimport) wchar_t *__stdcall GetEnvironmentStringsW(void);
__declspec(dllimport) int __stdcall FreeEnvironmentStringsW(wchar_t *);
__declspec(dllimport) int __stdcall MultiByteToWideChar(unsigned, unsigned long, const char *, int,
                                                        wchar_t *, int);
__declspec(dllimport) int __stdcall WideCharToMultiByte(unsigned, unsigned long, const wchar_t *,
                                                        int, char *, int, const char *, int *);

#define PATH_ROOM 4096

/* Paths are UTF-8 in a program and UTF-16 in the system. What is not UTF-8 came from the command
 * line and is in the code page of the system. The numbers: 65001 is the code page of UTF-8, 0 the
 * one of the system, and the flag 8 refuses invalid text. */
static bool to_utf16(const char *s, wchar_t *w) {
    if (MultiByteToWideChar(65001, 8, s, -1, w, PATH_ROOM) ||
        MultiByteToWideChar(0, 0, s, -1, w, PATH_ROOM))
        return true;
    errno = ENOENT;
    return false;
}

static bool to_utf8(const wchar_t *w, char *s, size_t cap) {
    if (WideCharToMultiByte(65001, 0, w, -1, s, (int)cap, NULL, NULL))
        return true;
    errno = ERANGE;
    return false;
}

typedef struct {
    struct _stat64 s;
    unsigned long index;    /* what the system has in place of an inode */
    double accessed, written, created;
} Info;

/* From ticks of 100 ns since 1601 to seconds since 1970. */
static double win_time(WinTime t) {
    return ((double)t.high * 4294967296.0 + (double)t.low - 116444736000000000.0) / 1e7;
}

static int read_info(const char *path, Info *out) {
    wchar_t w[PATH_ROOM];
    if (!to_utf16(path, w) || _wstat64(w, &out->s))
        return -1;
    out->index = 0;
    out->accessed = (double)out->s.st_atime;
    out->written = (double)out->s.st_mtime;
    out->created = (double)out->s.st_ctime;
    /* details only, shared with everybody, an existing file, folders too */
    void *h = CreateFileW(w, 0x80, 7, NULL, 3, 0x02000000, NULL);
    if (h == (void *)(intptr_t)-1)
        return 0;
    WinInfo i;
    if (GetFileInformationByHandle(h, &i)) {
        out->accessed = win_time(i.accessed);
        out->written = win_time(i.written);
        out->created = win_time(i.created);
        out->s.st_nlink = (short)i.links;
        out->s.st_dev = out->s.st_rdev = i.volume;
        out->index = i.index_low;
    }
    CloseHandle(h);
    return 0;
}

static int make_dir(const char *path) {
    wchar_t w[PATH_ROOM];
    return to_utf16(path, w) ? _wmkdir(w) : -1;
}

static int remove_dir(const char *path) {
    wchar_t w[PATH_ROOM];
    return to_utf16(path, w) ? _wrmdir(w) : -1;
}

static bool read_cwd(char *b, size_t cap) {
    wchar_t w[PATH_ROOM];
    return _wgetcwd(w, PATH_ROOM) && to_utf8(w, b, cap);
}

/* As the system call behind it, this also names what does not exist. */
static bool resolve_path(const char *path, char *b) {
    wchar_t w[PATH_ROOM], full[PATH_ROOM];
    return *path && to_utf16(path, w) && _wfullpath(full, w, PATH_ROOM) &&
           to_utf8(full, b, PATH_ROOM);
}

FILE *os_open(const char *path, const char *mode) {
    wchar_t w[PATH_ROOM], m[8];
    size_t k = 0;
    for (; mode[k] && k < 7; k++)
        m[k] = (wchar_t)mode[k];
    m[k] = 0;
    return to_utf16(path, w) ? _wfopen(w, m) : NULL;
}

int os_unlink(const char *path) {
    wchar_t w[PATH_ROOM];
    return to_utf16(path, w) ? _wunlink(w) : -1;
}

static int change_dir(const char *path) {
    wchar_t w[PATH_ROOM];
    return to_utf16(path, w) ? _wchdir(w) : -1;
}

int os_rename(const char *from, const char *to) {
    wchar_t a[PATH_ROOM], b[PATH_ROOM];
    if (!to_utf16(from, a) || !to_utf16(to, b))
        return -1;
    /* replaces a file, may copy, waits for the disk */
    if (MoveFileExW(a, b, 11))
        return 0;
    /* not there: file, folder, impossible name; refused: rights, in use, locked; there already */
    unsigned long e = GetLastError();
    errno = e == 2 || e == 3 || e == 123   ? ENOENT
            : e == 5 || e == 32 || e == 33 ? EACCES
            : e == 80 || e == 183          ? EEXIST
                                           : EINVAL;
    return -1;
}

#define DETAILS(i) (i).s
#define IS_DIR(m) (((m) & _S_IFMT) == _S_IFDIR)

#else /* OS_POSIX */
#ifdef PATH_MAX
#define PATH_ROOM PATH_MAX
#else
#define PATH_ROOM 4096
#endif

typedef struct stat Info;

static int read_info(const char *path, Info *out) {
    return stat(path, out);
}

static int make_dir(const char *path) {
    return mkdir(path, 0755);
}

static int remove_dir(const char *path) {
    return rmdir(path);
}

static bool read_cwd(char *b, size_t cap) {
    return getcwd(b, cap) != NULL;
}

static bool resolve_path(const char *path, char *b) {
    return realpath(path, b) != NULL;
}

FILE *os_open(const char *path, const char *mode) {
    return fopen(path, mode);
}

int os_unlink(const char *path) {
    return unlink(path);
}

static int change_dir(const char *path) {
    return chdir(path);
}

int os_rename(const char *from, const char *to) {
    return rename(from, to);
}

#define DETAILS(i) (i)
#define IS_DIR(m) S_ISDIR(m)
#endif

/* ---- paths ---- */

static bool is_slash(char c) {
    return c == '/' || c == '\\';
}

/* The path without the slashes at its end, "/" and a drive such as "C:/" excepted. The caller frees
 * it. */
static char *trim_path(VM *vm, const char *path) {
    size_t n = strlen(path);
    char *trimmed = mem_alloc(&vm->mem, n + 2);
    memcpy(trimmed, path, n + 1);
    if (n > 1 && n <= 3 && trimmed[1] == ':') {
        if (!is_slash(trimmed[n - 1])) {
            trimmed[n] = '/';
            trimmed[n + 1] = 0;
        }
        return trimmed;
    }
    if (strcmp(trimmed, "/")) {
        while (n && is_slash(trimmed[n - 1]))
            trimmed[--n] = 0;
    }
    return trimmed;
}

int os_kind(VM *vm, const char *path) {
    char *trimmed = trim_path(vm, path);
    Info info;
    int kind = 0;
    if (!read_info(trimmed, &info))
        kind = IS_DIR(DETAILS(info).st_mode) ? 2 : 1;
    mem_free(&vm->mem, trimmed);
    return kind;
}

bool os_drop(VM *vm, const char *path) {
    return !remove_dir(path) || vm_throw(vm, "%s(rmdir, %s)", strerror(errno), path);
}

/* The current folder with a slash at its end. */
FN(os_cwd) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "Sys.getCwd");
    for (size_t cap = 256;; cap *= 2) {
        char *folder = mem_alloc(&vm->mem, cap + 1);
        errno = 0;
        if (read_cwd(folder, cap)) {
            size_t length = strlen(folder);
            if (!length) {
                strcpy(folder, "./");
                length = 2;
            } else if (!is_slash(folder[length - 1])) {
                folder[length++] = '/';
                folder[length] = 0;
            }
            *ret = OBJV(str_new(vm, folder, length));
            mem_free(&vm->mem, folder);
            return true;
        }
        int why = errno;
        mem_free(&vm->mem, folder);
        if (why != ERANGE || cap > 1 << 20)
            return vm_throw(vm, "%s(getcwd, )", strerror(why));
    }
}

/* False leaves *ret alone. */
static bool return_real_path(VM *vm, const char *path, Value *ret) {
    char b[PATH_ROOM + 1];
    if (!resolve_path(path, b))
        return false;
    *ret = OBJV(str_new(vm, b, strlen(b)));
    return true;
}

FN(os_full) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "FileSystem.fullPath");
    /* The reference shows the raw text of its own exception for null. */
    if (!is_obj(a[0], O_STR))
        return vm_throw(vm, "EvalContext.RunTimeException(_, _, _)");
    return return_real_path(vm, S(0), ret) || vm_throw(vm, "Failure(\"get_full_path\")");
}

/* The file of the main class; null for a program that came from memory. */
FN(os_program) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "Sys.programPath");
    if (vm->pr.file && os_kind(vm, vm->pr.file) > 0)
        return_real_path(vm, vm->pr.file, ret);
    return true;
}

/* ---- folders and details ---- */

/* Makes every folder of the path that is not there yet. */
FN(os_make) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_WRITE, "FileSystem.createDirectory");
    NEED_S(0);
    const char *path = S(0);
    char *made = mem_alloc(&vm->mem, strlen(path) + 1); /* the path up to the folder in question */
    size_t length = 0;
    bool ok = true;
    for (size_t i = 0; ok && path[i];) {
        if (is_slash(path[i])) {
            made[length++] = '/';
            while (is_slash(path[i]))
                i++;
        }
        size_t name = length;
        while (path[i] && !is_slash(path[i]))
            made[length++] = path[i++];
        made[length] = 0;

        bool is_drive = length == 2 && made[1] == ':';
        Info info;
        if (length == name || is_drive || !read_info(made, &info) || !make_dir(made))
            continue;
        char why[128];
        snprintf(why, sizeof why, "%s", strerror(errno));
        ok = vm_throw(vm, "%s(mkdir, %s)", why, made);
    }
    mem_free(&vm->mem, made);
    return ok;
}

/* gid, uid, dev, ino, nlink, rdev, size, permissions, then the times of access, change of contents
 * and change of details in seconds. sys.FileSystem.stat reads them by position. */
FN(os_info) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "FileSystem.stat");
    NEED_S(0);
    char *path = trim_path(vm, S(0));
    Info s;
    if (read_info(path, &s)) {
        vm_throw(vm, "%s(stat, %s)", strerror(errno), path);
        mem_free(&vm->mem, path);
        return false;
    }
    mem_free(&vm->mem, path);
#ifdef OS_WINDOWS
    unsigned long id = s.index;
    double at = s.accessed, mt = s.written, ct = s.created;
#else
#ifdef __APPLE__
#define WHEN(t) ((double)s.t##espec.tv_sec + (double)s.t##espec.tv_nsec / 1e9)
#else
#define WHEN(t) ((double)s.t.tv_sec + (double)s.t.tv_nsec / 1e9)
#endif
    ino_t id = s.st_ino;
    double at = WHEN(st_atim), mt = WHEN(st_mtim), ct = WHEN(st_ctim);
#undef WHEN
#endif
    Arr *r = arr_new(vm, 11); /* room for everything: pushing collects nothing */
#define D DETAILS(s)
#define NUM(x) arr_push(vm, r, INTV((int32_t)(uint32_t)(x)))
    NUM(D.st_gid);
    NUM(D.st_uid);
    NUM(D.st_dev);
    NUM(id);
    NUM(D.st_nlink);
    NUM(D.st_rdev);
    NUM(D.st_size);
    NUM(D.st_mode & 07777);
#undef NUM
#undef D
    arr_push(vm, r, FLOATV(at));
    arr_push(vm, r, FLOATV(mt));
    arr_push(vm, r, FLOATV(ct));
    *ret = OBJV(r);
    return true;
}

/* The names in a folder one after the other, each with its zero, as far as they fit; "." and ".."
 * are left out. Returns the size all of them take, or -1 with errno. Nothing is allocated here:
 * running out of memory must not leave the folder open. */
long os_names(const char *path, char *names, size_t cap) {
    size_t used = 0;
#define TAKE(name)                                                                                 \
    do {                                                                                           \
        const char *s_ = (name);                                                                   \
        size_t k_ = strlen(s_) + 1;                                                                \
        if (strcmp(s_, ".") && strcmp(s_, "..")) {                                                 \
            if (used <= cap && k_ <= cap - used)                                                   \
                memcpy(names + used, s_, k_);                                                      \
            used += k_;                                                                            \
        }                                                                                          \
    } while (0)
#ifdef OS_WINDOWS
    wchar_t w[PATH_ROOM + 3];
    if (!to_utf16(path, w))
        return -1;
    size_t k = wcslen(w);
    wcscpy(w + k, k && (w[k - 1] == L'/' || w[k - 1] == L'\\') ? L"*" : L"/*");
    struct _wfinddata_t e;
    char name[1024]; /* longer than any name of the system in UTF-8 */
    errno = 0;
    intptr_t h = _wfindfirst(w, &e);
    if (h == -1)
        return errno == ENOENT ? 0 : -1;
    do {
        if (to_utf8(e.name, name, sizeof name))
            TAKE(name);
    } while (!_wfindnext(h, &e));
    _findclose(h);
#else
    DIR *d = opendir(path);
    if (!d)
        return -1;
    for (struct dirent *e; (e = readdir(d));)
        TAKE(e->d_name);
    closedir(d);
#endif
#undef TAKE
    return used > LONG_MAX ? -1 : (long)used;
}

FN(os_list) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_FILE_READ, "FileSystem.readDirectory");
    NEED_S(0);
    char *path = trim_path(vm, S(0));
    Info info;
    if (read_info(path, &info)) {
        vm_throw(vm, "%s: %s", path, strerror(errno));
        mem_free(&vm->mem, path);
        return false;
    }
    mem_free(&vm->mem, path);
    if (!IS_DIR(DETAILS(info).st_mode))
        return vm_throw(vm, "No such directory");

    /* The first round measures, a folder that grows meanwhile gets another one. */
    char *names = NULL;
    long cap = 0, used;
    while ((used = os_names(S(0), names, (size_t)cap)) > cap) {
        if (names)
            mem_free(&vm->mem, names);
        cap = used;
        names = mem_alloc(&vm->mem, (size_t)cap);
    }
    if (used < 0) {
        int why = errno;
        if (names)
            mem_free(&vm->mem, names);
        return vm_throw(vm, "%s: %s", S(0), strerror(why));
    }
    Arr *r = arr_new(vm, 0);
    for (long i = 0; i < used; i += (long)strlen(names + i) + 1)
        arr_push(vm, r, OBJV(str_new(vm, names + i, strlen(names + i))));
    if (names)
        mem_free(&vm->mem, names);
    *ret = OBJV(r);
    return true;
}

FN(os_enter) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_SET_CWD, "Sys.setCwd");
    NEED_S(0);
    return !change_dir(S(0)) || vm_throw(vm, "%s(chdir, %s)", strerror(errno), S(0));
}

/* ---- environment ----
 * Both systems provide os_get_env, set_env, unset_env and push_environment. */

/* A text with a zero inside would be cut there by the system. */
static bool has_zero(Value v) {
    return strlen(AS(Str, v)->s) != AS(Str, v)->len;
}

#ifdef OS_WINDOWS
/* Text of any length; the caller frees it. */
static wchar_t *new_utf16(VM *vm, const char *s) {
    unsigned page = 65001;
    int n = MultiByteToWideChar(page, 8, s, -1, NULL, 0);
    if (!n)
        n = MultiByteToWideChar(page = 0, 0, s, -1, NULL, 0);
    wchar_t *w = mem_alloc(&vm->mem, sizeof *w * ((size_t)n + 1));
    w[0] = 0;
    MultiByteToWideChar(page, 0, s, -1, w, n);
    return w;
}

static Value utf8_value(VM *vm, const wchar_t *w, int n) {
    int k = n ? WideCharToMultiByte(65001, 0, w, n, NULL, 0, NULL, NULL) : 0;
    char *b = mem_alloc(&vm->mem, (size_t)k + 1);
    if (k)
        WideCharToMultiByte(65001, 0, w, n, b, k, NULL, NULL);
    Value r = OBJV(str_new(vm, b, (size_t)k));
    mem_free(&vm->mem, b);
    return r;
}

bool os_get_env(VM *vm, Value name, Value *ret) {
    if (has_zero(name))
        return true;
    wchar_t *w = new_utf16(vm, AS(Str, name)->s), *b = NULL;
    unsigned long cap = 0, n;
    /* the answer is the length when the text fits and the room it needs otherwise */
    while ((n = GetEnvironmentVariableW(w, b, cap)) >= cap && n) {
        if (b)
            mem_free(&vm->mem, b);
        b = mem_alloc(&vm->mem, sizeof *b * (cap = n + 1));
    }
    if (b && (n || GetLastError() != 203)) /* 203: there is no such variable */
        *ret = utf8_value(vm, b, (int)n);
    if (b)
        mem_free(&vm->mem, b);
    mem_free(&vm->mem, w);
    return true;
}

/* name=value, where the first "=" counts; nothing after it removes the name, as everywhere in the
 * system. */
static int set_env(VM *vm, char *text) {
    wchar_t *w = new_utf16(vm, text);
    errno = 0;
    int r = _wputenv(w);
    if (r && !errno)
        errno = EINVAL;
    mem_free(&vm->mem, w);
    return r;
}

static void unset_env(VM *vm, const char *name) {
    size_t n = strlen(name);
    if (!n || strchr(name, '='))
        return;
    char *b = mem_alloc(&vm->mem, n + 2);
    memcpy(b, name, n);
    strcpy(b + n, "=");
    set_env(vm, b);
    mem_free(&vm->mem, b);
}

static void push_environment(VM *vm, Arr *r) {
    wchar_t *all = NULL;
    for (size_t cap = 0;;) {
        wchar_t *sys = GetEnvironmentStringsW();
        size_t n = 0;
        if (!sys)
            break;
        while (sys[n])
            n += wcslen(sys + n) + 1;
        n++;
        if (n <= cap)
            memcpy(all, sys, n * sizeof *all);
        FreeEnvironmentStringsW(sys);
        if (n <= cap)
            break;
        if (all)
            mem_free(&vm->mem, all);
        all = mem_alloc(&vm->mem, sizeof *all * (cap = n));
    }
    for (wchar_t *e = all; e && *e; e += wcslen(e) + 1) {
        wchar_t *eq = wcschr(e, L'=');
        if (!eq)
            continue;
        arr_push(vm, r, utf8_value(vm, e, (int)(eq - e)));
        arr_push(vm, r, utf8_value(vm, eq + 1, (int)wcslen(eq + 1)));
    }
    if (all)
        mem_free(&vm->mem, all);
}

#else /* OS_POSIX */
bool os_get_env(VM *vm, Value name, Value *ret) {
    const char *s = has_zero(name) ? NULL : getenv(AS(Str, name)->s);
    if (s)
        *ret = OBJV(str_new(vm, s, strlen(s)));
    return true;
}

/* name=value, where the first "=" counts. An empty name works with putenv only, which keeps the
 * text. */
static int set_env(VM *vm, char *text) {
    char *eq = strchr(text, '=');
    (void)vm;
    if (eq == text) {
        char *keep = malloc(strlen(text) + 1);
        return keep ? putenv(strcpy(keep, text)) : -1;
    }
    *eq = 0;
    return setenv(text, eq + 1, 1);
}

static void unset_env(VM *vm, const char *name) {
    (void)vm;
    unsetenv(name);
}

static void push_environment(VM *vm, Arr *r) {
#ifdef __APPLE__
    char **e = *_NSGetEnviron();
#else
    char **e = environ;
#endif
    for (; e && *e; e++) {
        const char *eq = strchr(*e, '=');
        if (!eq)
            continue;
        arr_push(vm, r, OBJV(str_new(vm, *e, (size_t)(eq - *e))));
        arr_push(vm, r, OBJV(str_new(vm, eq + 1, strlen(eq + 1))));
    }
}

#endif

/* name, value or null to remove it */
FN(os_put_env) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_ENV_WRITE, "Sys.putEnv");
    NEED_S(0);
    if (a[1].t == V_NULL) {
        if (!has_zero(a[0]))
            unset_env(vm, S(0));
        return true;
    }
    NEED_S(1);
    if (has_zero(a[0]) || has_zero(a[1]))
        return vm_throw(vm, "%s(putenv, %s)", strerror(EINVAL), S(0));
    size_t name_length = strlen(S(0)), value_length = strlen(S(1));
    char *text = mem_alloc(&vm->mem, name_length + value_length + 2);
    memcpy(text, S(0), name_length);
    text[name_length] = '=';
    memcpy(text + name_length + 1, S(1), value_length + 1);
    int failed = set_env(vm, text);
    int why = errno;
    mem_free(&vm->mem, text);
    return !failed || vm_throw(vm, "%s(putenv, %s)", strerror(why), S(0));
}

/* name, value, name, value ... */
FN(os_env) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_ENV_READ, "Sys.environment");
    Arr *r = arr_new(vm, 0);
    *ret = OBJV(r);
    push_environment(vm, r);
    return true;
}

/* ---- commands ----
 * What a command writes comes through pipes, so that it reaches the output function of the host
 * like everything the program prints itself. Its input is empty. Both systems provide run_command:
 * false with errno when the command could not be started, otherwise its exit code is in *code. */
#ifdef OS_WINDOWS
/* The pipes are read as text: "\r\n" is one end of a line. held says that a "\r" waits for the next
 * piece. */
static void forward_text(VM *vm, char *b, size_t n, int fd, bool *held) {
    char out[2050];
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (*held && b[i] != '\n')
            out[k++] = '\r';
        *held = b[i] == '\r';
        if (!*held)
            out[k++] = b[i];
    }
    if (k)
        vm_put(vm, out, k, fd);
}

static bool run_command(VM *vm, const char *cmd, int *code) {
    WinSecurity share = {sizeof share, NULL, 1};
    void *in[2] = {0}, *out[2] = {0}, *err[2] = {0};
    char b[1024];
    wchar_t *shell = NULL, *tail = new_utf16(vm, cmd), *line;

    /* the command line: the shell, " /c " and the command */
    unsigned long cap = GetEnvironmentVariableW(L"COMSPEC", NULL, 0);
    shell = mem_alloc(&vm->mem, sizeof *shell * ((size_t)cap + 8));
    unsigned long got = cap ? GetEnvironmentVariableW(L"COMSPEC", shell, cap) : 0;
    if (!got || got >= cap)
        wcscpy(shell, L"cmd.exe");
    line = mem_alloc(&vm->mem, sizeof *line * (wcslen(shell) + wcslen(tail) + 5));
    wcscpy(line, shell);
    wcscat(line, L" /c ");
    wcscat(line, tail);
    mem_free(&vm->mem, shell);
    mem_free(&vm->mem, tail);

    /* Commands write in the code page of the console: UTF-8 as long as this one runs. */
    unsigned page = GetConsoleOutputCP();
    WinProcess p = {0};
    WinStart s = {0};
    bool ok = CreatePipe(&in[0], &in[1], &share, 0) && CreatePipe(&out[0], &out[1], &share, 0) &&
              CreatePipe(&err[0], &err[1], &share, 0);
    if (ok) {
        if (page)
            SetConsoleOutputCP(65001);
        /* our ends stay with us */
        SetHandleInformation(in[1], 1, 0);
        SetHandleInformation(out[0], 1, 0);
        SetHandleInformation(err[0], 1, 0);
        s.size = sizeof s;
        s.flags = 0x100; /* use the three handles */
        s.in = in[0];
        s.out = out[1];
        s.err = err[1];
        /* a program without a console must not open one: that is 0x08000000 */
        ok = CreateProcessW(NULL, line, NULL, NULL, 1, page ? 0 : 0x08000000, NULL, NULL, &s, &p);
    }
    mem_free(&vm->mem, line);
    if (in[0])
        CloseHandle(in[0]);
    if (in[1])
        CloseHandle(in[1]);
    if (out[1])
        CloseHandle(out[1]);
    if (err[1])
        CloseHandle(err[1]);

    if (ok) {
        void *from[2] = {out[0], err[0]};
        bool open[2] = {true, true}, held[2] = {false, false};
        while (open[0] || open[1]) {
            bool idle = true;
            for (int i = 0; i < 2; i++) {
                unsigned long n = 0;
                if (!open[i])
                    continue;
                if (!PeekNamedPipe(from[i], NULL, 0, NULL, &n, NULL)) {
                    open[i] = false;
                    continue;
                }
                if (!n)
                    continue;
                idle = false;
                if (!ReadFile(from[i], b, sizeof b, &n, NULL))
                    open[i] = false;
                else
                    forward_text(vm, b, n, i + 1, &held[i]);
            }
            if (idle && (open[0] || open[1]))
                Sleep(1);
        }
        for (int i = 0; i < 2; i++) {
            if (held[i])
                vm_put(vm, "\r", 1, i + 1);
        }

        unsigned long r = 0;
        WaitForSingleObject(p.process, 0xFFFFFFFF);
        GetExitCodeProcess(p.process, &r);
        *code = (int)(int32_t)(uint32_t)r;
        CloseHandle(p.process);
        CloseHandle(p.thread);
    }

    if (page)
        SetConsoleOutputCP(page);
    if (out[0])
        CloseHandle(out[0]);
    if (err[0])
        CloseHandle(err[0]);
    errno = ENOENT;
    return ok;
}

#else /* OS_POSIX */
/* The exit code of a command that a signal has ended. The reference numbers the signals in its own
 * way, from -1 down in this order; one it has no name for keeps the number of the system. */
static int signal_code(int s) {
    static const int known[] = {
        SIGABRT, SIGALRM, SIGFPE,  SIGHUP,    SIGILL,  SIGINT,  SIGKILL, SIGPIPE,
        SIGQUIT, SIGSEGV, SIGTERM, SIGUSR1,   SIGUSR2, SIGCHLD, SIGCONT, SIGSTOP,
        SIGTSTP, SIGTTIN, SIGTTOU, SIGVTALRM, SIGPROF, SIGBUS,
#ifdef SIGPOLL
        SIGPOLL,
#else
        0, /* no signal has this number, its place still counts */
#endif
        SIGSYS,  SIGTRAP, SIGURG,  SIGXCPU,   SIGXFSZ,
    };
    for (int i = 0; i < (int)(sizeof known / sizeof *known); i++) {
        if (known[i] == s)
            return -i - 1;
    }
    return s;
}

enum { READ_END, WRITE_END };

/* A pipe the command does not inherit by itself, away from the numbers of the standard streams.
 * False with errno; an end that was made all the same is in p and has to be closed. */
static bool open_pipe(int p[2]) {
    int low[2];
    if (pipe(low))
        return false;
    for (int i = 0; i < 2; i++)
        p[i] = fcntl(low[i], F_DUPFD_CLOEXEC, 3);
    int why = errno;
    close(low[0]);
    close(low[1]);
    errno = why;
    return p[0] >= 0 && p[1] >= 0;
}

static void close_end(int fd) {
    if (fd >= 0)
        close(fd);
}

/* Starts the shell with its ends of the three pipes as standard streams. Returns 0 or an errno. */
static int spawn_shell(char *cmd, int pipes[3][2], pid_t *id) {
    char shell[] = "/bin/sh", option[] = "-c";
    char *args[] = {shell, option, cmd, NULL};
#ifdef __APPLE__
    char **env = *_NSGetEnviron();
#else
    char **env = environ;
#endif
    posix_spawn_file_actions_t streams;
    int why = posix_spawn_file_actions_init(&streams);
    if (why)
        return why;
    why = posix_spawn_file_actions_adddup2(&streams, pipes[0][READ_END], 0);
    if (!why)
        why = posix_spawn_file_actions_adddup2(&streams, pipes[1][WRITE_END], 1);
    if (!why)
        why = posix_spawn_file_actions_adddup2(&streams, pipes[2][WRITE_END], 2);

    posix_spawnattr_t how;
    if (!why && !(why = posix_spawnattr_init(&how))) {
        /* commands can be interrupted even where this process, say in the background, cannot */
        sigset_t usual;
        sigemptyset(&usual);
        sigaddset(&usual, SIGINT);
        why = posix_spawnattr_setsigdefault(&how, &usual);
        if (!why)
            why = posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGDEF);
        if (!why)
            why = posix_spawn(id, "/bin/sh", &streams, &how, args, env);
        posix_spawnattr_destroy(&how);
    }
    posix_spawn_file_actions_destroy(&streams);
    return why;
}

/* Passes on what comes through both pipes, in the order of its arrival, until both have ended. */
static void forward_output(VM *vm, int out, int err) {
    char bytes[1024];
    struct pollfd from[2] = {{out, POLLIN, 0}, {err, POLLIN, 0}};
    while (from[0].fd >= 0 || from[1].fd >= 0) {
        if (poll(from, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            return;
        }
        for (int i = 0; i < 2; i++) {
            if (from[i].fd < 0 || !from[i].revents)
                continue;
            ssize_t n = read(from[i].fd, bytes, sizeof bytes);
            if (n > 0)
                vm_put(vm, bytes, (size_t)n, i + 1);
            else if (!n || errno != EINTR)
                from[i].fd = -1; /* poll passes over it from now on */
        }
    }
}

static bool run_command(VM *vm, const char *cmd, int *code) {
    int pipes[3][2] = {{-1, -1}, {-1, -1}, {-1, -1}}; /* by the number of the stream */
    /* The arguments of a process are not const. Copied before the pipes are open: running out of
     * memory leaves by longjmp. */
    char *text = mem_alloc(&vm->mem, strlen(cmd) + 1);
    strcpy(text, cmd);
    pid_t id = -1;
    int why = 0;
    for (int i = 0; i < 3 && !why; i++) {
        if (!open_pipe(pipes[i]))
            why = errno;
    }
    if (!why)
        why = spawn_shell(text, pipes, &id);
    mem_free(&vm->mem, text);

    /* The input ends at once. An output ends when the last process that holds it is gone, so this
     * one has to let go. */
    close_end(pipes[0][READ_END]);
    close_end(pipes[0][WRITE_END]);
    close_end(pipes[1][WRITE_END]);
    close_end(pipes[2][WRITE_END]);
    if (!why)
        forward_output(vm, pipes[1][READ_END], pipes[2][READ_END]);
    close_end(pipes[1][READ_END]);
    close_end(pipes[2][READ_END]);

    if (!why) {
        int status = 0;
        pid_t ended;
        do
            ended = waitpid(id, &status, 0);
        while (ended < 0 && errno == EINTR);
        if (ended < 0)
            why = errno;
        else
            *code = WIFEXITED(status) ? WEXITSTATUS(status) : signal_code(WTERMSIG(status));
    }
    errno = why;
    return !why;
}

#endif

FN(os_command) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_COMMAND, "Sys.command");
    NEED_S(0);
    /* The reference changes its own folder for these. */
    if (AS(Str, a[0])->len > 3 && !strncmp(S(0), "cd ", 3)) {
        *ret = INTV(0);
        return !change_dir(S(0) + 3) || vm_throw(vm, "%s: %s", S(0) + 3, strerror(errno));
    }
    if (has_zero(a[0]))
        return vm_throw(vm, "%s(command, %s)", strerror(EINVAL), S(0));
    int code = 0;
    if (!run_command(vm, S(0), &code))
        return vm_throw(vm, "%s(command, %s)", strerror(errno), S(0));
    *ret = INTV(code);
    return true;
}

/* ---- standard streams ---- */

/* One byte of the standard input, from a terminal without waiting for the end of the line; -1 at
 * the end. */
static int read_key(void) {
#ifdef OS_WINDOWS
    return _getch();
#else
    const int fd = fileno(stdin);
    struct termios old, raw;
    if (tcgetattr(fd, &old))
        return getchar();
    raw = old;
    raw.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    raw.c_oflag &= ~(tcflag_t)OPOST;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    raw.c_cflag = (raw.c_cflag & ~(tcflag_t)(CSIZE | PARENB)) | CS8;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(fd, TCSANOW, &raw);
    int c = getchar();
    tcsetattr(fd, TCSANOW, &old);
    return c;
#endif
}

/* Sys.stdin() reads ahead on its own: what Sys.getChar has taken from the system is not seen here,
 * nor the other way round. The input belongs to the process, so the buffer does too; stdin's lock
 * guards it. */
static struct {
    unsigned char b[65536];
    size_t at, n;       /* b[at..n) was not handed out yet */
    long end;           /* the place in the input after b */
    bool known;         /* end was asked for already */
} heard;

#ifdef OS_WINDOWS
#  define flockfile _lock_file
#  define funlockfile _unlock_file
#  define read(fd, to, n) _read(fd, to, (unsigned)(n))
#  define lseek _lseek
#  define FD_IN _fileno(stdin)
#else
#  define FD_IN fileno(stdin)
#endif

/* Under the lock, before the first use of heard. end is -1 for a pipe. */
static void locate_input(void) {
    if (!heard.known)
        heard.end = (long)lseek(FD_IN, 0, SEEK_CUR);
    heard.known = true;
}

/* whether to show it -> the byte, -1 at the end */
FN(os_key) {
    UNUSED;
    REQUIRE_PERMISSION(vm, HXL_STDIN, "Sys.getChar");
    if (a[0].t != V_BOOL)
        return vm_throw(vm, "Null Access");
    if (!vm->out)
        os_say_flush(vm);
    flockfile(stdin);
    locate_input();
    funlockfile(stdin);
#ifdef OS_WINDOWS
    int c = a[0].u.i && !vm->out ? _getche() : read_key();
#else
    int c = read_key();
    if (a[0].u.i && !vm->out) {
        /* the C library shows it when it empties its buffer, as in the reference; the end is a byte
         * too */
        putchar(c);
        vm->echoed = true;
    }
#endif
    if (a[0].u.i && vm->out && c >= 0) {
        char shown = (char)c;
        vm_put(vm, &shown, 1, 1);
    }
    *ret = INTV(c);
    return true;
}

/* Text written after a key was shown goes past the C library, whose buffer still holds the key. */
bool os_say(VM *vm, const char *s, size_t n) {
    if (!vm->echoed)
        return fwrite(s, 1, n, stdout) == n;
#ifdef OS_POSIX
    while (n) {
        ssize_t k = write(fileno(stdout), s, n);
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0)
            return false;
        s += k;
        n -= (size_t)k;
    }
#endif
    return true;
}

bool os_say_flush(VM *vm) {
    return vm->echoed || !fflush(stdout);
}

#ifndef HXL_SINGLE_FILE
bool os_cli_enter(const char *path) {
    return change_dir(path) == 0;
}

char *os_cli_absolute(const char *path) {
    char buf[PATH_ROOM];
    if (!resolve_path(path, buf))
        return NULL;
    char *name = malloc(strlen(buf) + 1);
    return name ? strcpy(name, buf) : NULL;
}
#endif

/* Up to n bytes from what was read ahead. The system is only asked when nothing of it is left. */
long os_hear(VM *vm, void *to, size_t n) {
    flockfile(stdin);
    locate_input();
    if (n && heard.at == heard.n) {
        if (!vm->out)
            os_say_flush(vm); /* the question before the answer */
        long got;
        do
            got = (long)read(FD_IN, heard.b, sizeof heard.b);
        while (got < 0 && errno == EINTR);
        heard.at = 0;
        heard.n = got > 0 ? (size_t)got : 0;
        heard.end += (long)heard.n;
    }
    if (n > heard.n - heard.at)
        n = heard.n - heard.at;
    if (n)
        memcpy(to, heard.b + heard.at, n);
    heard.at += n;
    funlockfile(stdin);
    return (long)n;
}

/* Moves there and returns the new place, or -1 when the input cannot move. A whence below 0 only
 * tells the place. The system is not asked as long as the target is in the buffer. */
long os_hear_at(long offset, int whence) {
    flockfile(stdin);
    locate_input();
    long at = heard.end - (long)(heard.n - heard.at);
    bool ok = true;
    if (whence >= 0) {
        if (whence == SEEK_END) {
            at = (long)lseek(FD_IN, 0, SEEK_END);
            ok = at >= 0 && lseek(FD_IN, heard.end, SEEK_SET) >= 0;
        } else if (whence == SEEK_SET) {
            at = 0;
        }
        at += offset;
#ifdef OS_WINDOWS
        /* line ends are changed on the way in, so the buffer cannot be counted */
        const bool is_buffered = false;
#else
        const bool is_buffered = at >= heard.end - (long)heard.n && at <= heard.end;
#endif
        if (ok && is_buffered) {
            heard.at = heard.n - (size_t)(heard.end - at);
        } else if (ok && (ok = lseek(FD_IN, at, SEEK_SET) >= 0)) {
            heard.end = at;
            heard.at = heard.n = 0;
        }
    }
    funlockfile(stdin);
    return ok ? at : -1;
}

#ifdef OS_WINDOWS
#  undef flockfile
#  undef funlockfile
#  undef read
#  undef lseek
#endif
#undef FD_IN

#undef NEED_S
#undef S
#undef IS_DIR
#undef DETAILS
#undef PATH_ROOM

#else /* neither OS_WINDOWS nor OS_POSIX */

/* ---- without a system ---- */

#define NONE(name, what)                                                                           \
    FN(name) {                                                                                     \
        UNUSED;                                                                                    \
        return vm_throw(vm, "UNSUPPORTED: %s needs more than the standard C library", what);       \
    }

NONE(os_cwd, "Sys.getCwd")
NONE(os_full, "sys.FileSystem.fullPath")
NONE(os_program, "Sys.programPath")
NONE(os_make, "sys.FileSystem.createDirectory")
NONE(os_info, "sys.FileSystem.stat")
NONE(os_list, "sys.FileSystem.readDirectory")
NONE(os_enter, "Sys.setCwd")
NONE(os_put_env, "Sys.putEnv")
NONE(os_env, "Sys.environment")
NONE(os_command, "Sys.command")
NONE(os_key, "Sys.getChar")
#undef NONE

FILE *os_open(const char *path, const char *mode) {
    return fopen(path, mode);
}

bool os_say(VM *vm, const char *s, size_t n) {
    (void)vm;
    return fwrite(s, 1, n, stdout) == n;
}

bool os_say_flush(VM *vm) {
    (void)vm;
    return !fflush(stdout);
}

#ifndef HXL_SINGLE_FILE
bool os_cli_enter(const char *path) {
    (void)path;
    return false;
}

char *os_cli_absolute(const char *path) {
    (void)path;
    return NULL;
}
#endif

long os_hear(VM *vm, void *to, size_t n) {
    (void)vm;
    return (long)fread(to, 1, n, stdin);
}

long os_hear_at(long offset, int whence) {
    return whence < 0 ? ftell(stdin) : fseek(stdin, offset, whence) ? -1 : 0;
}

int os_unlink(const char *path) {
    return remove(path);
}

int os_rename(const char *from, const char *to) {
    return rename(from, to);
}

int os_kind(VM *vm, const char *path) {
    (void)vm, (void)path;
    return -1;
}

long os_names(const char *path, char *names, size_t cap) {
    (void)path, (void)names, (void)cap;
    return -1;
}

bool os_get_env(VM *vm, Value name, Value *ret) {
    const Str *n = AS(Str, name);
    const char *s = strlen(n->s) == n->len ? getenv(n->s) : NULL;
    if (s)
        *ret = OBJV(str_new(vm, s, strlen(s)));
    return true;
}

bool os_drop(VM *vm, const char *path) {
    (void)path;
    return vm_throw(vm, "UNSUPPORTED");
}

#endif

/* Whether os_names can list folders. */
bool os_lists(void) {
#if defined(OS_WINDOWS) || defined(OS_POSIX)
    return true;
#else
    return false;
#endif
}

/* ---- table ---- */

/* The native behind a method of sys.io.OpenFiles that file_native does not know. */
Native os_native(const char *name) {
    static const struct {
        const char *name;
        Native native;
    } natives[] = {
        {"cwd", os_cwd},
        {"fullPath", os_full},
        {"program", os_program},
        {"makeDirectory", os_make},
        {"info", os_info},
        {"list", os_list},
        {"enter", os_enter},
        {"putEnv", os_put_env},
        {"environment", os_env},
        {"command", os_command},
        {"key", os_key},
    };
    for (size_t i = 0; i < sizeof natives / sizeof *natives; i++) {
        if (!strcmp(natives[i].name, name))
            return natives[i].native;
    }
    return NULL;
}

/* Sys.stderr() is a byte stream. Avoid CRLF expansion without changing the
 * hosting process's CRT mode, including when stderr points at a pipe. */
void os_stderr_bytes(const char *s, size_t n) {
#ifdef OS_WINDOWS
    int fd = _fileno(stderr);
    if (fd < 0 || fflush(stderr) != 0)
        return;
    intptr_t handle = _get_osfhandle(fd);
    if (handle == -1 || handle == -2)
        return;
    while (n) {
        unsigned long written = 0;
        unsigned long chunk = n > 32768 ? 32768 : (unsigned long)n;
        if (!WriteFile((void *)handle, s, chunk, &written, NULL) || !written)
            return;
        s += written;
        n -= written;
    }
#else
    fwrite(s, 1, n, stderr);
    fflush(stderr);
#endif
}
