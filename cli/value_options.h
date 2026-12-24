#ifndef HAVNE_CLI_VALUE_OPTIONS_H
#define HAVNE_CLI_VALUE_OPTIONS_H

#include <cstddef>
#include <cstring>

namespace cli {

template <class Args>
struct ValueOption {
    const char* name;
    const char* words;
    const char* Args::* field;
};

template <class Args, size_t N>
const ValueOption<Args>* find_value_option(const ValueOption<Args> (&table)[N],
                                           const char* word)
{
    for (const ValueOption<Args>& o : table) {
        if (std::strcmp(word, o.name) == 0) {
            return &o;
        }
    }
    return nullptr;
}

template <class Args>
bool value_free(const ValueOption<Args>& o, const Args* args, int argc,
                const char* const* argv, int at)
{
    return args->*(o.field) == nullptr && at + 1 < argc &&
           argv[at + 1][0] != '\0';
}

}

#endif
