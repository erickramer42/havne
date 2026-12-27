#ifndef HAVNE_CLI_URI_SCHEME_H
#define HAVNE_CLI_URI_SCHEME_H

#include "ecuio/core.h"

#include <cstring>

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

// trap: only the scheme takes any case; core opens no stream for "BT:"
inline const char* elm327_link(const char* uri)
{
    const ecuio_uri_scheme_t s = uri_scheme(uri);
    if (s.backend != ECUIO_BACKEND_ELM327 && s.backend != ECUIO_BACKEND_DVI) {
        return nullptr;
    }
    const char* body = uri + s.prefix_len;
    static const char* const links[] = {"bt", "ble"};
    for (const char* link : links) {
        const size_t n = std::strlen(link);
        if (std::strncmp(body, link, n) == 0 && body[n] == ':') {
            return link;
        }
    }
    return nullptr;
}

} // namespace cli

#endif // HAVNE_CLI_URI_SCHEME_H
