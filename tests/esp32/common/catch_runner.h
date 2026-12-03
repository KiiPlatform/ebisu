#ifndef EBISU_CATCH_RUNNER_H
#define EBISU_CATCH_RUNNER_H

/* What a Catch suite's firmware here sets up before its suite runs, such as
   the partition of its files, or lwIP's interfaces: catch_runner.cpp's
   app_main() calls it first. */
void esp32_suite_start(void);

/* Takes a variable of the input tests/esp32/run_test.py gives, other than
   EBISU_TEST_ARGS, which catch_runner.cpp takes itself: such as TIME, the
   host's time of day. catch_runner.cpp calls it for each, after
   esp32_suite_start() and before the suite runs. A firmware without one of its
   own has catch_runner.cpp's, which ignores them. */
void esp32_suite_input(const char* name, const char* value);

#endif /* EBISU_CATCH_RUNNER_H */
