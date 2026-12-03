#ifndef SAMPLE_LOG_H
#define SAMPLE_LOG_H

#include <ebisu_log.h>

/* A logger that writes to ESP-IDF's log, under the sample's tag, at the level
   ebisu gives: what the ports say of the connections, such as why one
   failed. */
ebisu_logger_t* sample_logger(void);

#endif /* SAMPLE_LOG_H */
