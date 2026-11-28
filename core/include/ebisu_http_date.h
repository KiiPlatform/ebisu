/**
 * @file ebisu_http_date.h
 * @brief The time a response's Date header states, kept as an HTTP client
 * reads the response's header lines.
 *
 * Servers state their time, to the second, in their responses. An HTTP client
 * that keeps it reads it this way, and so does whatever reads the header lines
 * a client hands it, so that each takes the same dates and refuses the same
 * ones.
 *
 * The three forms of RFC 9110, section 5.6.7, are taken: the one servers must
 * send, "Sun, 06 Nov 1994 08:49:37 GMT", and the obsolete RFC 850 and asctime()
 * ones, "Sunday, 06-Nov-94 08:49:37 GMT" and "Sun Nov  6 08:49:37 1994". UTC is
 * taken for GMT. RFC 850's two-digit year is read as RFC 9110 asks, against
 * the year the library's source dates from. Anything else counts as no Date
 * header, and so does a response with several that disagree or one in another
 * form, a date earlier than the source of the library, which no server running
 * properly can send, or one more than EBISU_DATE_CEILING_YEARS after it, 15
 * unless the build sets another, 0 for no limit: a server's clock that far
 * ahead is wrong too.
 */
#ifndef EBISU_HTTP_DATE_H
#define EBISU_HTTP_DATE_H

#include <stddef.h>
#include <stdint.h>

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what the shared object exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief The date of the response being read.
 *
 * Set up with ebisu_http_date_init(), cleared with ebisu_http_date_reset() as
 * each response starts, given each of its header lines with
 * ebisu_http_date_header(), and read with ebisu_http_date_get().
 */
typedef struct ebisu_http_date_t {
    /** \private Seconds since the epoch, -1 when the response has given no
     * Date header yet, -2 when it gave a malformed one or several that
     * disagree. */
    int64_t _date;
    /** \private Dates earlier than this are refused: shortly before the
     * source was built. */
    int64_t _floor;
} ebisu_http_date_t;

/**
 * \brief Sets up date, with no date yet.
 * \param [out] date The date.
 */
void ebisu_http_date_init(ebisu_http_date_t* date);

/**
 * \brief Clears the date, as a response starts: an interim 1xx response's
 * Date never stands for the final one's.
 * \param [in, out] date The date.
 */
void ebisu_http_date_reset(ebisu_http_date_t* date);

/**
 * \brief Reads a header line of the response, which sets the date if it is a
 * Date header and does nothing otherwise.
 * \param [in, out] date The date.
 * \param [in] line The line, "Name: value" without its CRLF, not terminated,
 * or NULL.
 * \param [in] line_len Its length.
 */
void ebisu_http_date_header(ebisu_http_date_t* date, const char* line, size_t line_len);

/**
 * \brief The time the response stated.
 *
 * It is when the server sent the response: read it once the response is
 * read, and count from there with the device's own clock.
 * \param [in] date The date.
 * \returns Seconds since 1970-01-01T00:00:00Z when the response had a Date
 * header taken as above, -1 otherwise.
 */
int64_t ebisu_http_date_get(const ebisu_http_date_t* date);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_HTTP_DATE_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
