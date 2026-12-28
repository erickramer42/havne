#ifndef HAVNE_TESTS_CLI_WRITE_PLUGINS_H
#define HAVNE_TESTS_CLI_WRITE_PLUGINS_H

#include "../core/operation/session_flash_support.h"

#include <string>

namespace write_plugins {

// trap: a coverage stall of about 1 s outlasts a 1000 ms seed-to-key window
inline std::string windowed(std::string text)
{
    const std::string from = R"("key_window_ms": 1000)";
    for (size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at)) {
        text.replace(at, from.size(), R"("key_window_ms": 4000)");
    }
    return text;
}

inline void bound_by_hardware(flash_test::Flash& f)
{
    f.map.did = "D220";
    f.map.values = R"(["4841564E4553494D2D48572D30303031"])";
}

inline std::string flash_plugin()
{
    flash_test::Flash f = session_flash::restoring_flash();
    bound_by_hardware(f);
    f.op_extra = R"(, "leave": "reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])";
    return session_flash::flash_made(f).json();
}

inline std::string pinned_plugin()
{
    flash_test::Flash f = session_flash::restoring_flash();
    bound_by_hardware(f);
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}])";
    return session_flash::flash_made(f).json();
}

}

#endif
