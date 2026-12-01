#include "sha256.h"

#include "ecuio/core.h"

extern "C" {

ecuio_status_t ecuio_sha256_digest(const uint8_t* bytes, size_t length,
                                   uint8_t* out)
{
    if (out == nullptr || (bytes == nullptr && length != 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_sha256::hasher h;
    h.add(bytes, length);
    h.finish(out);
    return ECUIO_OK;
}

} // extern "C"
