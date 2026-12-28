#include "convex_id.h"

#include <string.h>

// Takes an id apart. `sure` also adds up its bytes, which are followed by two that say the sum.
static uint32_t number_in(const char *id, size_t n, bool sure) {
    static const char letters[] = "0123456789abcdefghjkmnpqrstvwxyz";
    uint8_t bytes[40];
    size_t count = 0;
    uint32_t bits = 0, have = 0;
    if (n < 31 || n > 37) return 0;
    for (size_t i = 0; i < n; i++) {
        const char *at = id[i] ? strchr(letters, id[i]) : NULL;
        if (!at) return 0;
        bits = bits << 5 | (uint32_t)(at - letters);
        if ((have += 5) >= 8) { bytes[count++] = (uint8_t)(bits >> (have -= 8)); bits &= (1u << have) - 1; }
    }
    // The number comes first, in as many bytes as it needs. Behind it are 16 bytes of its own and 2 to check it by.
    uint64_t number = 0;
    size_t at = 0;
    do number |= (uint64_t)(bytes[at] & 127) << (7 * at); while (at < 4 && bytes[at++] & 128);
    if (bits || count != at + 18 || number > UINT32_MAX) return 0;
    if (sure) {
        uint8_t low = 0, high = 0;
        for (size_t i = 0; i < count - 2; i++) { low = (uint8_t)(low + bytes[i]); high = (uint8_t)(high + low); }
        if (bytes[count - 2] != low || bytes[count - 1] != high) return 0;
    }
    return (uint32_t)number;
}

uint32_t convex_id_number(const char *id, size_t n) { return number_in(id, n, false); }

bool convex_is_id(const char *id, size_t n) { return number_in(id, n, true) != 0; }
