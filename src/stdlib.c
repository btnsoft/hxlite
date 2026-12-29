/* The standard library, embedded as byte arrays. std_files.inc is made from src/std by embed.c at
 * build time; it defines std_files, sorted by path, so nothing is read from disk at run time. */
#include <stddef.h>
#include <string.h>

typedef struct StdFile {
    const char *path;             /* below src/std, "haxe/Json.hx" */
    const unsigned char *text;    /* a zero follows that len does not count */
    size_t len;
} StdFile;
#include "std_files.inc"

enum { STD_COUNT = sizeof std_files / sizeof *std_files };

/* Declared in typer.h, which this file does not need otherwise. */
const char *std_source(const char *path, size_t *len);
const char *std_path(size_t i);

const char *std_path(size_t i) {
    return i < STD_COUNT ? std_files[i].path : NULL;
}

const char *std_source(const char *path, size_t *len) {
    size_t low = 0, high = STD_COUNT; /* the place of path is in [low, high) */
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        const StdFile *file = &std_files[middle];
        int order = strcmp(file->path, path);
        if (order == 0) {
            *len = file->len;
            return (const char *)file->text;
        }
        if (order < 0)
            low = middle + 1;
        else
            high = middle;
    }
    return NULL;
}
