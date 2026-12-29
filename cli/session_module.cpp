#include "session_module.h"

#include "ecuio/core.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace cmd {

namespace {

bool has_module(const ecuio_session_t* session,
                const ecuio_session_info_t& info, uint32_t rx)
{
    uint32_t channel = 0;
    return find_module(session, info, rx, channel);
}

std::string with_module(const char* uri, uint32_t rx)
{
    std::string u = uri;
    char entry[32];
    std::snprintf(entry, sizeof entry, "did=%X:F190",
                  static_cast<unsigned>(rx));
    const bool has_profile = u.find("?profile=") != std::string::npos ||
                             u.find("&profile=") != std::string::npos;
    u += u.find('?') == std::string::npos ? '?' : '&';
    if (!has_profile) {
        u += "profile=uds-generic&";
    }
    return u + entry;
}

}

Adopt adopt_named_module(Output& out, const char* uri, uint32_t rx,
                         ecuio_session_t** session, ecuio_session_info_t* info)
{
    if (has_module(*session, *info, rx)) {
        return Adopt::found;
    }
    ecuio_session_destroy(*session);
    *session = nullptr;
    const std::string with = with_module(uri, rx);
    std::string detail;
    const ecuio_status_t st =
        create_within(out, with.c_str(), session, &detail, false);
    if (st == ECUIO_ERR_BAD_URI) {
        std::fprintf(stderr,
                     "havne-cli: --ecu 0x%X can't be addressed on this "
                     "URI%s%s\n",
                     static_cast<unsigned>(rx), detail.empty() ? "" : ": ",
                     detail.c_str());
        *session = nullptr;
        return Adopt::unaddressable;
    }
    if (st != ECUIO_OK) {
        write_error(out, st, detail.c_str());
        *session = nullptr;
        return Adopt::failed;
    }
    std::memset(info, 0, sizeof *info);
    ecuio_session_get_info(*session, info);
    if (has_module(*session, *info, rx)) {
        return Adopt::found;
    }
    ecuio_session_destroy(*session);
    *session = nullptr;
    return Adopt::absent;
}

}
