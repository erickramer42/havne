#ifndef ECUIO_PLUGIN_OPERATION_READ_H
#define ECUIO_PLUGIN_OPERATION_READ_H

#include "operation_plan.h"
#include "plugin_loader.h"

#include <string>
#include <vector>

namespace ecuio_plugin_loader {

inline const Value& required(const Value& in, const char* key,
                             const std::string& what)
{
    const Value* v = in.find(key);
    if (v == nullptr) {
        refuse(in, what + " needs " + q(key));
    }
    return *v;
}

// trap: GCC's -Wdangling-reference flags a temporary string
inline const Value& required(const Value& in, const char* key, const char* what)
{
    return required(in, key, std::string(what));
}

inline int upper_hex(char c)
{
    return (c >= '0' && c <= '9')   ? c - '0'
           : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                    : -1;
}

std::vector<conversation_ecu> manifest_ecus(const Value& root);
void read_close(const Value& op, ecuio_operation::plan& out);
void read_closing(const Value& list, const std::vector<conversation_ecu>& ecus,
                  ecuio_operation::plan& out);
}

#endif
