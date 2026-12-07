#ifndef HAVNE_CLI_URI_SCHEME_H
#define HAVNE_CLI_URI_SCHEME_H

#include "ecuio/core.h"

namespace cli {

inline ecuio_uri_scheme_t uri_scheme(const char* uri)
{
    ecuio_uri_scheme_t s{};
    (void)ecuio_uri_scheme(uri, &s);
    return s;
}

inline bool live_uri(const char* uri)
{
    return (uri_scheme(uri).flags & ECUIO_URI_SCHEME_LIVE) != 0;
}

inline bool uri_is(const char* uri, uint32_t backend)
{
    return uri_scheme(uri).backend == backend;
}

} // namespace cli

#endif // HAVNE_CLI_URI_SCHEME_H
