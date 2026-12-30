/* Reusing a larger array buffer must keep its place in the live block list.
 * Allocation failure must leave the old buffer, list and counters intact. */
#include "vm.h"
#include "check.h"

static Mem mem;
static MemJump guard;

static void denied(void *p) {
    MemJump here;
    mem.oom = &here;
    if (!mem_setjmp(here)) {
        mem_grow_array(&mem, p, 512);
        CHECK(false);
    }
    mem.oom = &guard;
}

int main(void) {
    mem_init(&mem);
    mem.oom = &guard;
    if (mem_setjmp(guard))
        return 1;

    void *tail = mem_alloc(&mem, 7);
    unsigned char *p = mem_grow_array(&mem, NULL, 256);
    memset(p, 42, 256);
    void *head = mem_alloc(&mem, 9);
    void *large = mem_grow_array(&mem, NULL, 512);
    mem_free_array(&mem, large);
    size_t used = mem.used, idle = mem.idle;
    mem.fail_after = 0;
    denied(p);
    mem.fail_after = -1;
    CHECK(mem.used == used && mem.idle == idle);
    mem.limit = used + 255;
    denied(p);
    CHECK(mem.used == used && mem.idle == idle);
    CHECK(p[0] == 42 && p[255] == 42);
    mem.limit = 0;
    p = mem_grow_array(&mem, p, 512);
    CHECK(mem.used == used + 256);
    CHECK(p[0] == 42 && p[255] == 42);
    MemHdr *h = (MemHdr *)p - 1;
    CHECK(h->prev == (MemHdr *)head - 1);
    CHECK(h->next == (MemHdr *)tail - 1);
    CHECK(mem.head.next->next == h && mem.head.prev->prev == h);
    if (check_failed)
        return CHECK_DONE();

    mem_free_array(&mem, p);
    mem_drop_arrays(&mem);
    CHECK(mem.idle == 0);
    CHECK(mem.used == 16 + 2 * sizeof(MemHdr));
    mem_free(&mem, tail);
    mem_free(&mem, head);
    CHECK(mem.used == 0);
    CHECK(mem.head.next == &mem.head && mem.head.prev == &mem.head);
    mem_free_all(&mem);
    CHECK(mem.idle == 0);

    /* A tighter budget must reclaim idle storage before asking the system.
     * The explicit host collection must also release large spare buffers. */
    HxlVM *vm = hxl_new();
    CHECK(vm != NULL);
    if (!vm)
        return 1;
    vm->mem.oom = &guard;
    arr_new(vm, 1024);
    vm_gc(vm);
    hxl_limit_memory(vm, vm->mem.used + 1024);
    void *block = mem_alloc(&vm->mem, 768);
    CHECK(vm->mem.used + vm->mem.idle <= vm->mem.limit);
    mem_free(&vm->mem, block);
    hxl_limit_memory(vm, 0);
    arr_new(vm, 8192);
    vm_gc(vm);
    hxl_collect(vm);
#if HXL_ARRAY_POOL
    for (size_t i = 0; i < sizeof vm->mem.arrays / sizeof *vm->mem.arrays; i++)
        CHECK(vm->mem.arrays[i] == NULL);
#endif
    vm->mem.oom = NULL;
    hxl_free(vm);
    return CHECK_DONE();
}
