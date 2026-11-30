#ifndef ECUIO_URI_PROFILE_H
#define ECUIO_URI_PROFILE_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "uri_query.h"

namespace ecuio_uri {

enum class scheme { other, mock, replay, elm327, socketcan, j2534 };

struct choice {
    scheme kind = scheme::other;
    const char* prefix = nullptr;
    ecuio_uri_query query{};
    char profile[ECUIO_PROFILE_NAME_MAX + 1] = {};
};

ecuio_status_t choose(const char* uri, bool recorded, bool say, choice* out);

} // namespace ecuio_uri

#endif // ECUIO_URI_PROFILE_H
