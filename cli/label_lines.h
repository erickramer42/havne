//

#ifndef HAVNE_CLI_LABEL_LINES_H
#define HAVNE_CLI_LABEL_LINES_H

#include "key_field.h"

#include "ecuio/core.h"
#include "ecuio/signals.h"

#include <string>
#include <vector>

namespace cmd {

struct Output;

class LabelWatch
{
public:
    explicit LabelWatch(const ecuio_signal_set_t* set);
    void poll(Output& out, const ecuio_session_t* session, uint64_t t_us);

private:
    const ecuio_signal_set_t* m_set = nullptr;
    std::vector<ecuio_signal_key_t> m_keys;
    std::vector<std::string> m_last;
};

}

#endif
