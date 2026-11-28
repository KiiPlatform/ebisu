#ifndef KMQTT_IMPL_H
#define KMQTT_IMPL_H

#include "kmqtt.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* What kmqtt does as an ebisu_mqtt_t, which kmqtt_init() points its base at. */
extern const ebisu_mqtt_ops_t _kmqtt_ops;

/* MQTT's remaining length: written into buf, at most five bytes, of which it
 * returns how many; and read from it, returning how many bytes it took, or -1
 * for more than four, or for one written longer than it takes. */
int _kmqtt_encode(char* buf, unsigned long remaining_length);
int _kmqtt_decode(const char* buf, unsigned long* remaining_length);

#ifdef __cplusplus
}
#endif
#endif /* KMQTT_IMPL_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
