#ifndef ECUIO_URI_PROFILE_H
#define ECUIO_URI_PROFILE_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "uri_query.h"

namespace ecuio_uri {

using attach_fn = ecuio_status_t (*)(ecuio_session_t*, const char*,
                                     const ecuio_uri_query*);

struct scheme_row {
    const char* prefix;
    const char* word;
    uint32_t backend;
    bool live;
    attach_fn attach;
    const char* elsewhere;
    const char* const* keys;
    const char* profile;
};

struct choice {
    const scheme_row* row = nullptr;
    ecuio_uri_query query{};
    char profile[ECUIO_PROFILE_NAME_MAX + 1] = {};
};

ecuio_status_t choose(const char* uri, bool recorded, bool say, choice* out);

const scheme_row* row_of_uri(const char* uri, bool any_case);
const scheme_row* row_of_backend(uint32_t backend);
bool simulated(const char* uri);

} // namespace ecuio_uri

#endif // ECUIO_URI_PROFILE_H
