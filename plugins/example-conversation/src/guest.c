#include <stdint.h>

#define EXPORT(name) __attribute__((export_name(name)))

enum { REPLY = 1, TIMEOUT = 2, SEED = 3, UNLOCK = 4 };
enum { UNLOCKED = 0 };
enum { ENGINE = 0x7E8, EXTENDED_SESSION = 3, DECLINE = -1 };
enum { SEED_MAX = 16 };

static uint8_t buffer[4096];
static int32_t unlocked;
static int32_t read_due;

EXPORT("ecuio_abi") int32_t ecuio_abi(void)
{
    return 1;
}

EXPORT("ecuio_buffer") int32_t ecuio_buffer(void)
{
    return (int32_t)(uintptr_t)buffer;
}

EXPORT("begin") int32_t begin(int32_t rx, int32_t tx)
{
    (void)tx;
    unlocked = 0;
    read_due = 0;
    return rx == ENGINE ? EXTENDED_SESSION : DECLINE;
}

EXPORT("next_request") int32_t next_request(void)
{
    if (!read_due) {
        return 0;
    }
    read_due = 0;
    buffer[0] = 0x22;
    buffer[1] = 0xD2;
    buffer[2] = 0x10;
    return 3;
}

static int32_t key_of(int32_t len)
{
    static const uint8_t word[5] = {'H', 'A', 'V', 'N', 'E'};
    uint8_t seed[SEED_MAX];
    const int32_t n = len - 1;
    if (n < 1 || n > SEED_MAX) {
        return -1;
    }
    for (int32_t i = 0; i < n; ++i) {
        seed[i] = buffer[1 + i];
    }
    for (int32_t i = 0; i < n; ++i) {
        buffer[i] = (uint8_t)(seed[n - 1 - i] ^ word[i % 5]);
    }
    return n;
}

EXPORT("accept") int32_t accept(int32_t kind, int32_t len)
{
    if (kind == SEED) {
        return key_of(len);
    }
    if (kind == UNLOCK && len == 3 && buffer[1] == UNLOCKED) {
        unlocked = 1;
        read_due = 1;
    }
    if (kind == TIMEOUT && unlocked) {
        read_due = 1;
    }
    return 0;
}

EXPORT("end") void end(void)
{
    unlocked = 0;
    read_due = 0;
}
