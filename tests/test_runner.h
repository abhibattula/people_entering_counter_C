#pragma once
#include <stdio.h>

static int _tr_total = 0, _tr_passed = 0;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #expr); \
        return 1; \
    } \
} while(0)

#define RUN(fn) do { \
    printf("  %-40s", #fn); \
    _tr_total++; \
    if (fn() == 0) { _tr_passed++; printf("PASS\n"); } \
} while(0)

#define SUMMARY() do { \
    printf("\n%d/%d passed\n", _tr_passed, _tr_total); \
    return (_tr_passed == _tr_total) ? 0 : 1; \
} while(0)
