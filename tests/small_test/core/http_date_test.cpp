#include "catch_amalgamated.hpp"
#include <ebisu_http_date.h>
#include <ebisu_time.h>
// For EBISU_DATE_CEILING_YEARS as the library has it, defaulted there when a
// build doesn't define it, as tests/freertos_small's suites aren't given it.
#include "ebisu_http_date_impl.h"
#include "ebisu_version.h"

#include <stdio.h>
#include <string>

// What ebisu_http_date.h keeps of a response's header lines. How each form is
// read is in khc's http_date_test.cpp, which reads them through the same code.

namespace {

const char* const DAY_NAMES[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
const char* const MONTH_NAMES[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

// A Date header line for seconds since the epoch, in IMF-fixdate.
std::string date_line(int64_t seconds) {
    ebisu_civil_time_t c;
    REQUIRE( ebisu_time_to_civil(seconds, &c) );
    // 1970-01-01 was a Thursday.
    int weekday = (int)((seconds / 86400 + 4) % 7);
    char s[64];
    snprintf(s, sizeof(s), "Date: %s, %02d %s %04d %02d:%02d:%02d GMT", DAY_NAMES[weekday],
            c.day, MONTH_NAMES[c.month - 1], c.year, c.hour, c.minute, c.second);
    return s;
}

void header(ebisu_http_date_t* date, const std::string& line) {
    ebisu_http_date_header(date, line.data(), line.size());
}

const std::string NOV_1994 = "Date: Sun, 06 Nov 1994 08:49:37 GMT";
const int64_t NOV_1994_SECONDS = 784111777;
const std::string FEB_2024 = "Date: Thu, 29 Feb 2024 12:00:00 GMT";

// Most of these dates are from before the source: unless asked, refuse
// nothing earlier.
ebisu_http_date_t unbounded() {
    ebisu_http_date_t date;
    ebisu_http_date_init(&date);
    date._floor = 0;
    return date;
}

} // namespace

TEST_CASE( "ebisu_http_date_init() sets no date, and a floor a week before the source" ) {
    ebisu_http_date_t date;
    ebisu_http_date_init(&date);
    CHECK( ebisu_http_date_get(&date) == -1 );
    CHECK( date._floor == EBISU_SOURCE_TIME - 7 * 86400 );
}

TEST_CASE( "A Date header line gives the date, and other lines leave it" ) {
    ebisu_http_date_t date = unbounded();
    header(&date, "Content-Type: application/json");
    CHECK( ebisu_http_date_get(&date) == -1 );
    header(&date, NOV_1994);
    CHECK( ebisu_http_date_get(&date) == NOV_1994_SECONDS );
    header(&date, "Content-Length: 2");
    CHECK( ebisu_http_date_get(&date) == NOV_1994_SECONDS );
    // No line at all.
    ebisu_http_date_header(&date, NULL, 0);
    ebisu_http_date_header(&date, NULL, 35);
    CHECK( ebisu_http_date_get(&date) == NOV_1994_SECONDS );
}

TEST_CASE( "The same Date twice is the date, and two that disagree are none" ) {
    ebisu_http_date_t date = unbounded();
    header(&date, NOV_1994);
    header(&date, NOV_1994);
    CHECK( ebisu_http_date_get(&date) == NOV_1994_SECONDS );
    header(&date, FEB_2024);
    CHECK( ebisu_http_date_get(&date) == -1 );
    // Not whichever came last, nor the first again.
    header(&date, FEB_2024);
    CHECK( ebisu_http_date_get(&date) == -1 );
    header(&date, NOV_1994);
    CHECK( ebisu_http_date_get(&date) == -1 );
}

TEST_CASE( "A malformed Date leaves the response without one, whatever comes after" ) {
    SECTION( "before a good one" ) {
        ebisu_http_date_t date = unbounded();
        header(&date, "Date: 1994-11-06T08:49:37Z");
        CHECK( ebisu_http_date_get(&date) == -1 );
        header(&date, NOV_1994);
        CHECK( ebisu_http_date_get(&date) == -1 );
    }
    SECTION( "after a good one" ) {
        ebisu_http_date_t date = unbounded();
        header(&date, NOV_1994);
        header(&date, "Date: tomorrow");
        CHECK( ebisu_http_date_get(&date) == -1 );
    }
}

TEST_CASE( "Resetting clears the date, a malformed one's too, and keeps the floor" ) {
    ebisu_http_date_t date;
    ebisu_http_date_init(&date);
    date._floor = 12345;
    header(&date, NOV_1994);
    ebisu_http_date_reset(&date);
    CHECK( ebisu_http_date_get(&date) == -1 );
    CHECK( date._floor == 12345 );
    // The next response's Date stands on its own.
    header(&date, FEB_2024);
    CHECK( ebisu_http_date_get(&date) == 1709208000 );

    header(&date, "Date: tomorrow");
    ebisu_http_date_reset(&date);
    header(&date, NOV_1994);
    CHECK( ebisu_http_date_get(&date) == NOV_1994_SECONDS );
}

TEST_CASE( "A date before the floor is none" ) {
    ebisu_http_date_t date;
    ebisu_http_date_init(&date);
    // 1994 is before any source of this library.
    header(&date, NOV_1994);
    CHECK( ebisu_http_date_get(&date) == -1 );

    ebisu_http_date_reset(&date);
    const int64_t after = EBISU_SOURCE_TIME + 86400;
    header(&date, date_line(after));
    CHECK( ebisu_http_date_get(&date) == after );

    // Taken for none, it doesn't let a later good one through either.
    ebisu_http_date_reset(&date);
    header(&date, date_line(EBISU_SOURCE_TIME - 30 * 86400));
    header(&date, date_line(after));
    CHECK( ebisu_http_date_get(&date) == -1 );
}

TEST_CASE( "A date more than EBISU_DATE_CEILING_YEARS after the source is none" ) {
#if EBISU_DATE_CEILING_YEARS > 0
    const int64_t ceiling = EBISU_SOURCE_TIME + (int64_t)EBISU_DATE_CEILING_YEARS * 31556952;
    ebisu_http_date_t date;
    ebisu_http_date_init(&date);
    header(&date, date_line(ceiling));
    CHECK( ebisu_http_date_get(&date) == ceiling );

    ebisu_http_date_reset(&date);
    header(&date, date_line(ceiling + 1));
    CHECK( ebisu_http_date_get(&date) == -1 );
    header(&date, date_line(ceiling));
    CHECK( ebisu_http_date_get(&date) == -1 );
#else
    // No ceiling: the last second of 9999 is a date.
    ebisu_http_date_t date;
    ebisu_http_date_init(&date);
    header(&date, date_line(253402300799LL));
    CHECK( ebisu_http_date_get(&date) == 253402300799LL );
#endif
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
