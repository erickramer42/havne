#ifndef ECUIO_PLUGIN_OPERATION_READ_H
#define ECUIO_PLUGIN_OPERATION_READ_H

#include "operation/operation_plan.h"
#include "plugin_loader.h"

#include <initializer_list>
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

uint64_t hex_of(const Value& v, size_t lo, size_t hi, const std::string& what);
size_t hex_bytes_of(const Value& v, size_t lo, size_t hi,
                    const std::string& what, uint8_t* out);
const std::string& id_of(const Value& v, const std::string& what);
uint32_t word_of(const Value& v, std::initializer_list<const char*> names,
                 const std::string& what, const char* tail);

void read_ident(const Value& list, const conversation& c,
                ecuio_operation::plan& out, bool derived_services);
void read_kernel(const Value& v, ecuio_operation::kernel& k, bool format4);
void read_plan_timing(const Value& op, ecuio_operation::plan& out);
void read_maps4(const Value& root,
                std::vector<ecuio_operation::memory_map>& out);

std::vector<conversation_ecu> manifest_ecus(const Value& root);
void read_maps(const Value& root,
               std::vector<ecuio_operation::memory_map>& out);
void bind_map(const Value& op,
              const std::vector<ecuio_operation::memory_map>& maps,
              ecuio_operation::plan& out);
void read_close(const Value& op, ecuio_operation::plan& out);
void read_closing(const Value& list, const std::vector<conversation_ecu>& ecus,
                  ecuio_operation::plan& out);
}

#endif
