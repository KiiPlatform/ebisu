#include "kii.h"
#include "kii_impl.h"

kii_code_t kii_set_clock(kii_t* kii, ebisu_clock_t* clock)
{
    if (clock != NULL && (clock->ops == NULL || clock->ops->now == NULL)) {
        return KII_ERR_FAIL;
    }
    kii->_clock = clock;
    kii->_clock_set = true;
    return KII_ERR_OK;
}

#ifndef EBISU_NO_LOG
/* Warns, once, that a kii_t no clock was set on doesn't give the system's
 * clock the time, when that one takes it from servers: most likely the
 * application meant to set it on the kii_t too, and forgot. The kii_t doesn't
 * give it the time all the same: whether the time can be trusted depends on
 * whether the socket checks the server's certificate, which only the
 * application knows. */
static void _warn_no_clock(kii_t* kii)
{
    if (kii->_clock_set || kii->_clock_warned || kii->_system == NULL) {
        return;
    }
    ebisu_clock_t* system_clock = ebisu_system_clock(kii->_system);
    if (system_clock == NULL || system_clock->ops->stated == NULL) {
        return;
    }
    kii->_clock_warned = true;
    _kii_log(kii, EBISU_LOG_WARNING,
            "no clock set with kii_set_clock(): the server's time isn't given to "
            "the system's clock (set NULL if that's meant)");
}
#else
#define _warn_no_clock(kii) ((void)0)
#endif

void _kii_clock_record(kii_t* kii)
{
    /* A time is only as good as the connection it came through: none from
     * plain HTTP, where anyone on the way can write it. */
    if (kii->_insecure_http) {
        return;
    }
    int64_t date = ebisu_http_date_get(&kii->_resp.date);
    if (date < 0) {
        return;
    }
    if (kii->_clock == NULL) {
        _warn_no_clock(kii);
    } else if (kii->_clock->ops->stated != NULL) {
        kii->_clock->ops->stated(kii->_clock, date);
    }
}
