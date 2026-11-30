#include "uri_profile.h"

#include "error_detail.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

enum class ProfileQuery { Absent, Valid, BadValue };

/* A malformed value fails, never falls back to the scheme's default: a
 * typo'd raw would decode */
ProfileQuery query_profile(const ecuio_uri_query& q, char* out_val)
{
    bool found = false;
    for (size_t i = 0; i < q.count; ++i) {
        const ecuio_uri::param& p = q.params[i];
        if (!p.is("profile")) {
            continue;
        }
        if (p.val_len == 0 || p.val_len > ECUIO_PROFILE_NAME_MAX) {
            return ProfileQuery::BadValue;
        }
        memcpy(out_val, p.val, p.val_len);
        out_val[p.val_len] = '\0';
        found = true;
    }
    return found ? ProfileQuery::Valid : ProfileQuery::Absent;
}

void join_keys(const char* const* keys, char* out, size_t cap)
{
    size_t n = 0;
    while (keys[n] != nullptr) {
        ++n;
    }
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < n && used < cap; ++i) {
        const char* sep = (i == 0) ? "" : (i + 1 == n) ? " and " : ", ";
        const int w = snprintf(out + used, cap - used, "%s%s", sep, keys[i]);
        if (w < 0) {
            break;
        }
        used += static_cast<size_t>(w);
    }
}

struct Scheme {
    const char* prefix;
    const char* const* keys;
    const char* profile;
    ecuio_uri::scheme kind;
    bool here;
};

#ifdef _WIN32
constexpr bool kJ2534Here = true;
#else
constexpr bool kJ2534Here = false;
#endif

const Scheme kSchemes[] = {
    {"mock://", ecuio_mock_query_keys, "mock", ecuio_uri::scheme::mock, true},
    {"replay://", ecuio_replay_query_keys, "raw", ecuio_uri::scheme::replay,
     true},
    {"elm327://", ecuio_elm327_query_keys, "obd2", ecuio_uri::scheme::elm327,
     true},
    {"socketcan://", ecuio_socketcan_query_keys, "raw",
     ecuio_uri::scheme::socketcan, ECUIO_HAVE_SOCKETCAN != 0},
    {"j2534://", ecuio_j2534_query_keys, "obd2", ecuio_uri::scheme::j2534,
     kJ2534Here},
};

bool starts(const char* uri, const char* prefix, bool any_case)
{
    for (; *prefix != '\0'; ++uri, ++prefix) {
        const bool same =
            any_case ? std::tolower(static_cast<unsigned char>(*uri)) ==
                           static_cast<unsigned char>(*prefix)
                     : *uri == *prefix;
        if (!same) {
            return false;
        }
    }
    return true;
}

ecuio_status_t refuse_scheme(const char* uri, bool say)
{
    if (!say) {
        return ECUIO_ERR_NO_TRANSPORT;
    }
    if (starts(uri, "j2534://", false)) {
        ecuio_detail_set("j2534:// needs Windows, where J2534 adapters "
                         "have their drivers");
    } else if (starts(uri, "socketcan://", false)) {
        ecuio_detail_set("socketcan:// needs Linux, where a CAN "
                         "interface is a network device");
    } else {
        ecuio_detail_set("unsupported URI scheme: expected mock://, "
                         "replay://, j2534://, elm327:// or socketcan://");
    }
    return ECUIO_ERR_NO_TRANSPORT;
}

ecuio_status_t refuse_query(ecuio_uri::split_result r, bool say)
{
    if (say && r == ecuio_uri::split_result::malformed) {
        ecuio_detail_set("malformed query: expected key=value pairs "
                         "joined by '&'");
    } else if (say) {
        ecuio_detail_set("the query has more than %d key=value pairs",
                         static_cast<int>(ECUIO_URI_MAX_PARAMS));
    }
    return ECUIO_ERR_BAD_URI;
}

} // namespace

namespace ecuio_uri {

ecuio_status_t choose(const char* uri, bool recorded, bool say, choice* out)
{
    const Scheme* s = nullptr;
    for (const Scheme& k : kSchemes) {
        if ((k.here || recorded) && starts(uri, k.prefix, recorded)) {
            s = &k;
            break;
        }
    }
    if (s == nullptr && !recorded) {
        return refuse_scheme(uri, say);
    }
    out->kind = s != nullptr ? s->kind : scheme::other;
    out->prefix = s != nullptr ? s->prefix : nullptr;
    const char* rest = s != nullptr ? uri + strlen(s->prefix) : uri;
    const split_result split_as = split(query_of(rest), &out->query);
    if (split_as != split_result::ok) {
        return refuse_query(split_as, say);
    }
    if (!recorded) {
        if (const param* bad = first_unknown(out->query, s->keys)) {
            if (say) {
                char known[ECUIO_QUERY_KEYS_TEXT_MAX];
                join_keys(s->keys, known, sizeof(known));
                ecuio_detail_set("%s takes no query key '%.*s', only %s",
                                 s->prefix, static_cast<int>(bad->key_len),
                                 bad->key, known);
            }
            return ECUIO_ERR_BAD_URI;
        }
    }
    switch (query_profile(out->query, out->profile)) {
    case ProfileQuery::Valid:
        return ECUIO_OK;
    case ProfileQuery::BadValue:
        if (say) {
            ecuio_detail_set("?profile= needs a profile name of 1 to %d "
                             "characters",
                             ECUIO_PROFILE_NAME_MAX);
        }
        return ECUIO_ERR_BAD_URI;
    case ProfileQuery::Absent:
    default:
        break;
    }
    const char* fallback = s != nullptr ? s->profile : "raw";
    memcpy(out->profile, fallback, strlen(fallback) + 1);
    return ECUIO_OK;
}

} // namespace ecuio_uri

extern "C" ecuio_status_t ecuio_uri_profile(const char* uri, uint32_t flags,
                                            char* buf, size_t len)
{
    if (uri == nullptr || buf == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if ((flags & ~ECUIO_URI_PROFILE_RECORDED) != 0 ||
        len <= ECUIO_PROFILE_NAME_MAX) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_uri::choice c;
    const ecuio_status_t rc = ecuio_uri::choose(
        uri, (flags & ECUIO_URI_PROFILE_RECORDED) != 0, false, &c);
    if (rc != ECUIO_OK) {
        buf[0] = '\0';
        return rc;
    }
    memcpy(buf, c.profile, strlen(c.profile) + 1);
    return ECUIO_OK;
}
