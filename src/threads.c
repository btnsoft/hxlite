/* Threads of sys.thread. ISO C has no portable threads, so they take turns: each has a register
 * stack and frames of its own, and another one goes on wherever the running one waits. There is no
 * preemption; a thread that never waits keeps its turn.
 *
 * vm->threads lists them, the main thread first. The list exists from the first start of a thread
 * on; before that vm->cur is NULL. The machine works on the state of vm->cur directly, so the copy
 * in its Thread is stale until save_state.
 *
 * There is only one C stack. A thread whose own loop is the innermost one waits by leaving that
 * loop (vm->leaving) and keeps nothing on the C stack. One that waits inside a call made by a
 * native, and the main thread, cannot leave their place; the others then run on top of it
 * (run_turn). */
#include "vm.h"

#include <float.h>
#include <string.h>
#include <time.h>

/* The deepest recursion of a thread other than the main one. */
#define THREAD_FRAMES 4000

/* Seconds of the wall clock. */
double vm_now(void) {
    struct timespec t = {0};
#ifdef __ANDROID__
    /* Bionic only provides timespec_get starting at API level 29. */
    clock_gettime(CLOCK_REALTIME, &t);
#else
    timespec_get(&t, TIME_UTC);
#endif
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* The clock decides, not the sum of the naps: one may end early or the clock may be set meanwhile. */
static void idle_until(double time) {
    for (double left; (left = time - vm_now()) > 0;)
        os_nap(left < 60 ? left : 60);
}

/* ---- changing the thread ---- */

/* save_state and load_state have to name the same fields: everything of HxlVM that is per
 * thread. */
static void save_state(VM *vm) {
    Thread *t = vm->cur;
    t->stack = vm->stack;
    t->frames = vm->frames;
    t->nframes = vm->nframes;
    t->cap_frames = vm->cap_frames;
    t->max_frames = vm->max_frames;
    t->exc = vm->exc;
    t->noted = vm->noted;
    t->caught_at = vm->caught_at;
}

static void load_state(VM *vm, Thread *t) {
    vm->cur = t;
    vm->stack = t->stack;
    vm->frames = t->frames;
    vm->nframes = t->nframes;
    vm->cap_frames = t->cap_frames;
    vm->max_frames = t->max_frames;
    vm->exc = t->exc;
    vm->noted = t->noted;
    vm->caught_at = t->caught_at;
}

/* Not for the running thread, whose stack is the one in the machine. */
static void release_thread(VM *vm, Thread *t) {
    Thread **at = &vm->threads;
    while (*at != t)
        at = &(*at)->next;
    *at = t->next;
    vm_stack_free(vm, t->stack);
    mem_free(&vm->mem, t->frames);
    mem_free(&vm->mem, t);
}

/* Ends threading: only the main thread is left, with its own stack in place. */
void threads_drop(VM *vm) {
    if (!vm->threads)
        return;
    Thread *first = vm->threads;
    if (vm->cur != first) {
        save_state(vm);
        load_state(vm, first);
    }
    while (first->next)
        release_thread(vm, first->next);
    mem_free(&vm->mem, first);
    vm->threads = vm->cur = NULL;
    vm->leaving = false;
}

/* Memory ran out above a call of the host at this depth, and a longjmp has skipped the C frames
 * there. Threads whose loop was among them cannot go on, nor can one that t_start had not
 * completed. */
void threads_cut(VM *vm, int depth) {
    for (Thread *t = vm->threads ? vm->threads->next : NULL, *next; t; t = next) {
        next = t->next;
        if (!t->frames || (t->active && t->base > depth))
            release_thread(vm, t);
    }
}

/* Makes t the running thread again after such a jump; NULL stands for the main thread. */
void thread_return(VM *vm, Thread *t) {
    if (!vm->threads)
        return;
    if (!t)
        t = vm->threads;
    if (vm->cur != t) {
        save_state(vm);
        load_state(vm, t);
    }
}

/* ---- taking turns ---- */

static bool is_ready(const Thread *t, double now) {
    return t->woken || now >= t->until;
}

/* The next thread that can go on, starting behind `last` so that nobody starves, or NULL. Only `me`
 * and threads without a loop on the C stack come into question. *next becomes the earliest time at
 * which one of them is ready without being woken. */
static Thread *pick_ready(VM *vm, Thread *me, Thread *last, double *next) {
    double now = vm_now();
    *next = me->until;
    Thread *t = last;
    do {
        t = t->next ? t->next : vm->threads;
        if (t != me && (t->active || t == vm->threads))
            continue;
        if (is_ready(t, now))
            return t;
        if (t->until < *next)
            *next = t->until;
    } while (t != last);
    return NULL;
}

/* An exception that nobody caught ends its thread only. The report goes where trace writes to, or
 * to stderr. Its frames go first, because making the text may call a toString. */
static void report_uncaught(VM *vm) {
    Buf b;
    buf_init(&b, &vm->mem);
    vm_restore_frames(vm, 0);
    vm_report(vm, &b);
    buf_put(&b, "\n", 1);
    const char *text = buf_cstr(&b);
    if (vm->out)
        vm->out(vm->out_ud, text, strlen(text), 2);
    else {
        os_say_flush(vm);
        fputs(text, stderr);
    }
    buf_free(&b);
}

/* One turn of t on top of whatever is on the C stack. Afterwards the caller is the running thread
 * again, and t is gone if it has finished. False when the step budget is spent, with the exception
 * in vm->exc: that ends everybody, not only this thread. */
static bool run_turn(VM *vm, Thread *t) {
    Thread *back = vm->cur;
    int temps = vm->ntemps;
    bool fresh = !t->started, done;
    save_state(vm);
    load_state(vm, t);
    t->started = t->active = true;
    t->base = ++vm->depth;
    bool ok = vm_resume(vm, t->body, fresh, &done);
    vm->ntemps = temps;

    const bool spent = done && !ok && vm->hard;
    const Value why = vm->exc;
    if (done && !ok && !vm->exiting && !spent)
        report_uncaught(vm);

    vm->depth--;
    t->active = false;
    save_state(vm);
    load_state(vm, back);
    if (done)
        release_thread(vm, t);
    if (spent)
        vm->exc = why;
    return !spent;
}

/* The thread in front of `after`, or `me` when that has ended, too. NULL stands for the end of the
 * list. `after` may point to freed memory and is only compared. */
static Thread *find_before(VM *vm, Thread *after, Thread *me) {
    for (Thread *t = vm->threads; t; t = t->next) {
        if (t->next == after)
            return t;
    }
    return me;
}

/* The running thread waits until somebody wakes the threads or the time has come; an infinite
 * `until` is for ever. deaf: only the clock ends the wait. False with an exception when nobody
 * could ever go on. A true result may also mean that the thread leaves its loop (vm->leaving) or
 * that the program has ended (vm->exiting); the loop looks at both after every native. */
bool thread_wait(VM *vm, double until, bool deaf) {
    if (!(until > 0))
        until = 0; /* also what is not a number */
    Thread *me = vm->cur;
    if (!me) {
        if (until > DBL_MAX)
            return vm_throw(vm, "Deadlock: the only thread waits for another one");
        idle_until(until);
        return true;
    }

    me->until = until;
    me->deaf = deaf;
    me->woken = false;
    if (me != vm->threads && me->base == vm->depth)
        return vm->leaving = true;
    if (vm->depth > 170)
        return vm_throw(vm, MSG_STACK_OVERFLOW);

    Thread *last = me;
    for (;;) {
        double next;
        Thread *picked = pick_ready(vm, me, last, &next);
        if (picked == me)
            return true;
        if (!picked) {
            if (next > DBL_MAX)
                return vm_throw(vm, "Deadlock: every thread waits for another one");
            idle_until(next);
            continue;
        }
        Thread *after = picked->next;
        if (!run_turn(vm, picked))
            return false;
        if (vm->exiting)
            return true;
        /* picked may be gone, so the place in the round is found through its neighbour */
        last = find_before(vm, after, me);
    }
}

/* ---- eval.vm.NativeThread ---- */

#define FN(name) static bool name(VM *vm, Value *a, int n, Value *ret)
#define UNUSED (void)vm, (void)a, (void)n, (void)ret

/* Arguments: the object that stands for the thread, and what it does. The new thread is only
 * listed; it runs when somebody waits. It goes into the list first and gets its frames last, which
 * is how threads_cut knows one that is not complete. */
FN(t_start) {
    UNUSED;
    if (!is_obj(a[1], O_FUNC))
        return vm_throw(vm, MSG_NULL_ACCESS);
    if (!vm->threads) {
        Thread *first = mem_alloc(&vm->mem, sizeof *first);
        *first = (Thread){
            .obj = NULLV,
            .body = NULLV,
            .exc = NULLV,
            .started = true,
            .active = true,
        };
        vm->threads = vm->cur = first;
    }

    Thread *t = mem_alloc(&vm->mem, sizeof *t), *last = vm->threads;
    *t = (Thread){
        .obj = a[0],
        .body = a[1],
        .exc = NULLV,
        .woken = true,
        .max_frames = THREAD_FRAMES,
    };
    while (last->next)
        last = last->next;
    last->next = t;
    t->stack = vm_stack_root(vm, vm->stack_config.worker);
    t->cap_frames = 64;
    t->frames = mem_alloc(&vm->mem, sizeof *t->frames * 64);
    return true;
}

FN(t_running) {
    UNUSED;
    *ret = vm->cur ? vm->cur->obj : NULLV;
    return true;
}

/* Waits until the given time or until t_wake. */
FN(t_park) {
    UNUSED;
    return thread_wait(vm, a[0].t == V_INT ? a[0].u.i : a[0].u.f, false);
}

/* Wakes all of them; each looks for itself whether what it waits for has happened. */
FN(t_wake) {
    UNUSED;
    for (Thread *t = vm->threads; t; t = t->next) {
        if (!t->deaf)
            t->woken = true;
    }
    return true;
}

/* The native of that full name, NULL when there is none. */
Native thread_native(const char *name) {
    static const struct {
        const char *name;
        Native fn;
    } natives[] = {
        {"start", t_start},
        {"running", t_running},
        {"park", t_park},
        {"wake", t_wake},
    };
    if (strncmp(name, "eval.vm.NativeThread.", 21))
        return NULL;
    for (size_t i = 0; i < sizeof natives / sizeof *natives; i++) {
        if (!strcmp(natives[i].name, name + 21))
            return natives[i].fn;
    }
    return NULL;
}
