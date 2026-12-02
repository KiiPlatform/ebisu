#include "ebisu_socket_options.h"

#include <string.h>

void ebisu_socket_options_init(ebisu_socket_options_t* options)
{
    memset(options, 0, sizeof(*options));
}

void ebisu_tls_options_init(ebisu_tls_options_t* options)
{
    memset(options, 0, sizeof(*options));
}
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
