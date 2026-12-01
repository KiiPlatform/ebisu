#ifndef EBISU_TEST_TASK_NEEDS_H
#define EBISU_TEST_TASK_NEEDS_H

#include "kii.h"
#include "test_http_script.h"
#include "test_mqtt_ctx.h"

namespace test_task_needs {

// What starting the updater's task checks is set, for a test that doesn't run
// it, or runs it without its making a request: none of it is called.
inline void set_updater_needs(kii_t* kii, char* buff, size_t buff_size) {
    kii_set_buff(kii, buff, buff_size);
    kii_set_system(kii, test_callbacks::delay_only_system());
    kii_set_http(kii, test_http_script::unused_http());
}

// The same for the push task, which has an MQTT client as well, and a message
// callback.
inline void set_push_needs(kii_t* kii, char* buff, size_t buff_size) {
    set_updater_needs(kii, buff, buff_size);
    kii_set_mqtt(kii, test_mqtt_ctx::unused_mqtt());
    kii_set_cb_mqtt_message(kii, test_callbacks::cb_push, NULL);
}

}

#endif
