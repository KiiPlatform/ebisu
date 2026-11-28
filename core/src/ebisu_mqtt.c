#include "ebisu_mqtt.h"

bool ebisu_mqtt_is_topic_name(const char* topic, size_t size)
{
    size_t i = 0;
    if (size == 0) {
        return false;
    }
    while (i < size) {
        const unsigned char c = (unsigned char)topic[i];
        size_t len = 0;
        unsigned long cp = 0;
        unsigned long min = 0;
        if (c == '\0' || c == '+' || c == '#') {
            return false;
        } else if (c < 0x80) {
            ++i;
            continue;
        } else if ((c & 0xe0) == 0xc0) {
            len = 2;
            cp = c & 0x1f;
            min = 0x80;
        } else if ((c & 0xf0) == 0xe0) {
            len = 3;
            cp = c & 0x0f;
            min = 0x800;
        } else if ((c & 0xf8) == 0xf0) {
            len = 4;
            cp = c & 0x07;
            min = 0x10000;
        } else {
            return false;
        }
        if (size - i < len) {
            return false;
        }
        for (size_t j = 1; j < len; ++j) {
            const unsigned char cc = (unsigned char)topic[i + j];
            if ((cc & 0xc0) != 0x80) {
                return false;
            }
            cp = (cp << 6) | (cc & 0x3f);
        }
        // Not written longer than it takes, not a surrogate, and within
        // Unicode.
        if (cp < min || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) {
            return false;
        }
        i += len;
    }
    return true;
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
