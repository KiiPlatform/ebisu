#ifndef EBISU_CATCH_RUNNER_H
#define EBISU_CATCH_RUNNER_H

/* What a Catch suite's firmware here sets up before its suite runs, such as
   the partition of its files, or lwIP's interfaces: catch_runner.cpp's
   app_main() calls it first. */
void esp32_suite_start(void);

#endif /* EBISU_CATCH_RUNNER_H */
