#pragma once
#include <stdio.h>

static int _total = 0, _passed = 0;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #expr); \
        return 1; \
    } \
} while(0)

#define RUN(fn) do { \
    printf("  %-40s", #fn); \
    _total++; \
    if (fn() == 0) { _passed++; printf("PASS\n"); } \
} while(0)

#define SUMMARY() do { \
    printf("\n%d/%d passed\n", _passed, _total); \
    return (_passed == _total) ? 0 : 1; \
} while(0)
