#include "uri_profile.h"

#include "bounded_text.h"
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
        ecuio_append_text(out, cap, used, "%s%s", sep, keys[i]);
    }
}

#if ECUIO_HAVE_SOCKETCAN
constexpr ecuio_uri::attach_fn kSocketcanAttach =
    ecuio_socketcan_transport_attach;
#else
constexpr ecuio_uri::attach_fn kSocketcanAttach = nullptr;
#endif
#if ECUIO_HAVE_J2534
constexpr ecuio_uri::attach_fn kJ2534Attach = ecuio_j2534_transport_attach;
#else
constexpr ecuio_uri::attach_fn kJ2534Attach = nullptr;
#endif

const ecuio_uri::scheme_row kSchemes[] = {
    {"mock://", "mock", ECUIO_BACKEND_MOCK, false, ecuio_mock_transport_attach,
     nullptr, ecuio_mock_query_keys, "mock"},
    {"replay://", "replay", ECUIO_BACKEND_REPLAY, false,
     ecuio_replay_transport_attach, nullptr, ecuio_replay_query_keys, "raw"},
    {"elm327://", "elm327", ECUIO_BACKEND_ELM327, true,
     ecuio_elm327_transport_attach, nullptr, ecuio_elm327_query_keys, "obd2"},
    {"dvi://", "dvi", ECUIO_BACKEND_DVI, true, ecuio_dvi_transport_attach,
     nullptr, ecuio_dvi_query_keys, "obd2"},
    {"socketcan://", "socketcan", ECUIO_BACKEND_SOCKETCAN, true,
     kSocketcanAttach,
     "socketcan:// needs Linux, where a CAN interface is a network device",
     ecuio_socketcan_query_keys, "raw"},
    {"j2534://", "j2534", ECUIO_BACKEND_J2534_SURROGATE, true, kJ2534Attach,
     "j2534:// needs Windows or Linux, where J2534 adapters have their drivers",
     ecuio_j2534_query_keys, "obd2"},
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

ecuio_status_t refuse_scheme(const ecuio_uri::scheme_row* row, bool say)
{
    if (!say) {
        return ECUIO_ERR_NO_TRANSPORT;
    }
    if (row != nullptr && row->elsewhere != nullptr) {
        ecuio_detail_set("%s", row->elsewhere);
    } else {
        ecuio_detail_set("unsupported URI scheme: expected mock://, "
                         "replay://, j2534://, elm327://, dvi:// or socketcan://");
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
    const scheme_row* s = row_of_uri(uri, recorded);
    if (!recorded && (s == nullptr || s->attach == nullptr)) {
        return refuse_scheme(s, say);
    }
    out->row = s;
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

const scheme_row* row_of_uri(const char* uri, bool any_case)
{
    for (const scheme_row& k : kSchemes) {
        if (starts(uri, k.prefix, any_case)) {
            return &k;
        }
    }
    return nullptr;
}

const scheme_row* row_of_backend(uint32_t backend)
{
    for (const scheme_row& k : kSchemes) {
        if (k.backend == backend) {
            return &k;
        }
    }
    return nullptr;
}

bool simulated(const char* uri)
{
    const scheme_row* s = row_of_uri(uri, false);
    return s != nullptr && !s->live;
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

extern "C" ecuio_status_t ecuio_uri_scheme(const char* uri,
                                           ecuio_uri_scheme_t* out)
{
    if (uri == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = ecuio_uri_scheme_t{};
    const ecuio_uri::scheme_row* s = ecuio_uri::row_of_uri(uri, true);
    if (s == nullptr) {
        return ECUIO_ERR_NO_TRANSPORT;
    }
    out->backend = s->backend;
    out->flags = s->live ? ECUIO_URI_SCHEME_LIVE : 0u;
    out->prefix_len = static_cast<uint32_t>(strlen(s->prefix));
    return ECUIO_OK;
}
