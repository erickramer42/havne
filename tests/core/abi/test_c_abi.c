#include "test_c_abi_parts.h"

int main(void)
{
    printf("%s %s\n", ecuio_version_string(),
           ecuio_status_string(ECUIO_ERR_SESSION_CLOSED));
    if (c_abi_conditions() != 0) {
        return 1;
    }
    if (c_abi_core() != 0) {
        return 1;
    }
    if (c_abi_signalfile() != 0) {
        return 1;
    }
    if (c_abi_plugin() != 0) {
        return 1;
    }
    if (c_abi_diag() != 0) {
        return 1;
    }
    if (c_abi_recording() != 0) {
        return 1;
    }
    if (c_abi_exchange() != 0) {
        return 1;
    }
    if (c_abi_frames() != 0) {
        return 1;
    }
    if (c_abi_dump() != 0) {
        return 1;
    }
    if (c_abi_operation() != 0) {
        return 1;
    }
    printf("log '%s'\n", INTERNAL(ecuio_j2534_sur_log_path(NULL), ""));
    return 0;
}
