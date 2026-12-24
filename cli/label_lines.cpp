
#include "label_lines.h"

#include "common.h"
#include "jsonl.h"
#include "key_field.h"
#include "profile_source.h"

#include "ecuio/profile.h"

#include <algorithm>

namespace cmd {

LabelWatch::LabelWatch(const ecuio_signal_set_t* set)
{
    const uint32_t count =
        set != nullptr && set->defs != nullptr ? set->count : 0;
    if (count == 0) {
        return;
    }
    m_keys = cli::set_keys(set, session_signal_file());
    m_last.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        m_last.emplace_back(set->defs[i].name);
    }
    m_set = set;
}

void LabelWatch::poll(Output& out, const ecuio_session_t* session,
                      uint64_t t_us)
{
    if (m_set == nullptr) {
        return;
    }
    for (uint32_t i = 0; i < m_last.size(); ++i) {
        const ecuio_signal_def_t& d = m_set->defs[i];
        char label[32] = {};
        uint32_t length = 0;
        if (ecuio_session_get_signal_label(session, d.id, label, sizeof label,
                                           &length) != ECUIO_OK ||
            m_last[i] == label) {
            continue;
        }
        m_last[i] = label;
        char buf[256];
        cli::Line l(buf, sizeof buf);
        l.raw("{\"type\":\"label\"");
        l.key("id");
        l.u64(d.id);
        cli::key_field(l, i < m_keys.size() ? m_keys[i].text : nullptr,
                       sizeof m_keys[i].text);
        l.key("label");
        l.string(label, std::min<size_t>(length, sizeof label - 1));
        l.key("t_us");
        l.u64(t_us);
        l.ch('}');
        write_line(out, l);
    }
}

}
