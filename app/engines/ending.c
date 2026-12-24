// Connections work in threads of their own, and some are still at it when the app ends. OpenSSL would clean up
// under them then, which crashed about one end in twenty. The system takes everything back anyway.
#include <openssl/crypto.h>

__attribute__((constructor)) static void leave_no_cleaning(void) { OPENSSL_init_crypto(OPENSSL_INIT_NO_ATEXIT, NULL); }
