// Opens what somebody locked with a passphrase, the way browsers do it, with PBKDF2 and AES-GCM.
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <stdint.h>

enum { TAG = 16 };

// Writes what was locked to `out` and returns its length, or -1 when the passphrase is another one.
int64_t bql_unlock(const uint8_t *words, uint64_t words_len, const uint8_t *salt, uint64_t salt_len, uint32_t rounds, const uint8_t *iv, uint64_t iv_len,
                   const uint8_t *locked, uint64_t locked_len, uint8_t *out, uint64_t room) {
    if (words_len > 4096 || salt_len > 1024 || iv_len == 0 || iv_len > 64 || locked_len < TAG || locked_len > INT32_MAX || room < locked_len - TAG) return -1;
    uint8_t key[32], tag[TAG];
    if (PKCS5_PBKDF2_HMAC((const char *)words, (int)words_len, salt, (int)salt_len, (int)rounds, EVP_sha256(), sizeof key, key) != 1) return -1;
    int n = 0, end = 0, size = (int)(locked_len - TAG);
    for (int i = 0; i < TAG; i++) tag[i] = locked[size + i];
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    int ok = c && EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), NULL, NULL, NULL) == 1 && EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN, (int)iv_len, NULL) == 1 &&
             EVP_DecryptInit_ex(c, NULL, NULL, key, iv) == 1 && EVP_DecryptUpdate(c, out, &n, locked, size) == 1 &&
             EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, TAG, tag) == 1 && EVP_DecryptFinal_ex(c, out + n, &end) == 1;
    EVP_CIPHER_CTX_free(c);
    OPENSSL_cleanse(key, sizeof key);
    if (!ok) { OPENSSL_cleanse(out, room); return -1; }
    return n + end;
}
