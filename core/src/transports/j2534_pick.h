// File/layer: core/src/transports/j2534_pick.h | internal, not ABI-exported; which
//             discovered entry a j2534:// selector names, pure and
//             header-only: no registry, no I/O
// Testing: J2534DiscoveryTest (test_j2534_discovery)

#ifndef ECUIO_J2534_PICK_H
#define ECUIO_J2534_PICK_H

#include <stdint.h>
#include <string.h>

#include "ecuio/j2534.h"

#ifdef _WIN32
#define ECUIO_J2534_STRICMP _stricmp
#else
#include <strings.h>
#define ECUIO_J2534_STRICMP strcasecmp
#endif

/* reserved[0] of a device built for this process's architecture */
constexpr uint32_t ecuio_j2534_native_arch()
{
    return sizeof(void*) == 8 ? 2u : 1u;
}

/* The entry a selector names: an empty selector takes the first entry's
 * vendor, a name the vendor that matches it (case-insensitive); among
 * entries of that name an entry of the native architecture beats an
 * earlier one of another, so a vendor registered in both views opens its
 * native library. -1 for none. */
inline int ecuio_j2534_pick(const ecuio_j2534_device_t* devices,
                            uint32_t count, const char* selector,
                            uint32_t native_arch)
{
    int first = -1;
    if (selector[0] == '\0') {
        if (count == 0) {
            return -1;
        }
        selector = devices[0].vendor_name;
    }
    for (uint32_t i = 0; i < count; ++i) {
        if (ECUIO_J2534_STRICMP(devices[i].vendor_name, selector) != 0) {
            continue;
        }
        if (devices[i].reserved[0] == native_arch) {
            return static_cast<int>(i);
        }
        if (first < 0) {
            first = static_cast<int>(i);
        }
    }
    return first;
}

#ifdef _WIN32
#include "absolute_path.h"
#define ECUIO_J2534_PATH_EXAMPLE "C:\\path\\to\\vendor.dll"
inline bool ecuio_j2534_path_is_absolute(const char* p)
{
    return ecuio_is_absolute_path(p);
}
#else
#define ECUIO_J2534_PATH_EXAMPLE "/path/to/libj2534.so"
inline bool ecuio_j2534_path_is_absolute(const char* p)
{
    return p[0] == '/';
}
#endif

#endif
