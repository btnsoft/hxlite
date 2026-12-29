/* Small checks that stay active in every build type. */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>
#include <string.h>

static int check_failed, check_count;
#define CHECK(x) do { check_count++; if (!(x)) { check_failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); } } while (0)
#define CHECK_STR(a, b) do { const char *a_ = (a), *b_ = (b); check_count++; \
    if (strcmp(a_, b_)) { check_failed++; \
        fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n", __FILE__, __LINE__, a_, b_); } } while (0)
#define CHECK_INT(a, b) do { long a_ = (long)(a), b_ = (long)(b); check_count++; \
    if (a_ != b_) { check_failed++; \
        fprintf(stderr, "%s:%d: got %ld, expected %ld (%s)\n", __FILE__, __LINE__, a_, b_, #a); } } while (0)
#define CHECK_DONE() (printf("%d checks, %d failed\n", check_count, check_failed), check_failed || !check_count)
#endif
