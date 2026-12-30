// Connections work in threads of their own, and some are still at it when the app ends. OpenSSL would clean up
// under them then, which crashed about one end in twenty. The system takes everything back anyway.
//
// The settings of the system's own OpenSSL are left alone too. They are written for that library, and name modules and
// rules which the one built into the app does not have. On openSUSE it was left without any cipher and could not start.
#include <openssl/crypto.h>

__attribute__((constructor)) static void begin_alone(void) { OPENSSL_init_crypto(OPENSSL_INIT_NO_ATEXIT | OPENSSL_INIT_NO_LOAD_CONFIG, NULL); }
