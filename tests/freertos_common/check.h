/* What the tests' firmwares of C check with, tests/freertos's and
   tests/freertos_tcp's: each check that fails prints a line on the board's
   console, and check_end() says how many there were and ends the program,
   with 1 if any failed, which QEMU exits with. For the one file of each
   firmware that has the checks. */
#ifndef EBISU_TEST_CHECK_H
#define EBISU_TEST_CHECK_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "board.h"

static int checks;
static int failures;

static inline void print(const char* format, ...) __attribute__((format(printf, 1, 2)));

static inline void print(const char* format, ...)
{
    char line[192];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (length < 0) {
        length = 0;
    } else if ((size_t)length >= sizeof(line)) {
        length = sizeof(line) - 1;
    }
    board_write(line, (size_t)length);
    board_write("\r\n", 2);
}

static inline void check(bool ok, const char* what, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        print("FAILED at line %d: %s", line, what);
    }
}

/* A comparison, with the values compared in a failure's line: as unsigned
   numbers, or as signed ones. */
static inline void check_unsigned(bool ok, const char* what, uint64_t left, uint64_t right,
        int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        print("FAILED at line %d: %s, with %llu and %llu", line, what,
                (unsigned long long)left, (unsigned long long)right);
    }
}

static inline void check_signed(bool ok, const char* what, long long left, long long right,
        int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        print("FAILED at line %d: %s, with %lld and %lld", line, what, left, right);
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)

static inline void check_end(void)
{
    print("%d checks, %d failed", checks, failures);
    board_exit(failures == 0 ? 0 : 1);
}

#endif /* EBISU_TEST_CHECK_H */
