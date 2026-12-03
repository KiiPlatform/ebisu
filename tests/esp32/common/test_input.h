#ifndef EBISU_TEST_INPUT_H
#define EBISU_TEST_INPUT_H

#ifdef __cplusplus
extern "C" {
#endif

/* What a test's firmware takes from tests/esp32/run_test.py, which there is no
   semihosting to read: NAME=value lines on the console's input, which the
   runner writes once the firmware asks with a line "ebisu-test-input:", ended
   by an empty one. Each line is given to on_line, without its end, and wiped
   once it returns, as lines may hold secrets. */
typedef void (*test_input_line_t)(const char* name, const char* value, void* userdata);

void test_input_read(test_input_line_t on_line, void* userdata);

#ifdef __cplusplus
}
#endif

#endif /* EBISU_TEST_INPUT_H */
