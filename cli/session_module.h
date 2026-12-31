#ifndef HAVNE_CLI_SESSION_MODULE_H
#define HAVNE_CLI_SESSION_MODULE_H

#include "session_lines.h"

namespace cmd {

enum class Adopt { found, absent, unaddressable, failed };

Adopt adopt_named_module(Output& out, const char* uri, uint32_t rx,
                         ecuio_session_t** session, ecuio_session_info_t* info);

}

#endif
