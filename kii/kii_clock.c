#include "kii.h"
#include "kii_impl.h"

kii_code_t kii_set_clock(kii_t* kii, ebisu_clock_t* clock)
{
    if (clock != NULL && (clock->ops == NULL || clock->ops->now == NULL)) {
        return KII_ERR_FAIL;
    }
    kii->_clock = clock;
    return KII_ERR_OK;
}

void _kii_clock_record(kii_t* kii)
{
    /* A time is only as good as the connection it came through: none from
     * plain HTTP, where anyone on the way can write it. */
    if (kii->_clock == NULL || kii->_clock->ops->stated == NULL ||
            kii->_insecure_http) {
        return;
    }
    int64_t date = ebisu_http_date_get(&kii->_resp.date);
    if (date >= 0) {
        kii->_clock->ops->stated(kii->_clock, date);
    }
}
