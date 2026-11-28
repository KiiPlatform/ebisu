#ifndef EBISU_HTTP_DATE_IMPL_H
#define EBISU_HTTP_DATE_IMPL_H

#include "ebisu_http_date.h"

/* The latest date taken from a response, in years after the library's source,
 * EBISU_SOURCE_TIME: a build setting, -DEBISU_DATE_CEILING_YEARS=<n> in CMake
 * or the definition elsewhere. 0 takes any. */
#ifndef EBISU_DATE_CEILING_YEARS
#define EBISU_DATE_CEILING_YEARS 15
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/* Seconds since the epoch of a Date header line, as ebisu_http_date_header()
 * is given it. -1 when the line is not a Date header, -2 when it is one whose
 * value is in none of RFC 9110's three forms, or earlier than floor. */
int64_t _ebisu_http_date_parse(const char* header, size_t header_len, int64_t floor);

#ifdef __cplusplus
}
#endif
#endif /* EBISU_HTTP_DATE_IMPL_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
