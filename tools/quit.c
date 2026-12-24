// Ends the program while threads that used OpenSSL are ending too.
#include <openssl/evp.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
static void *work(void *a) {
    usleep((unsigned)(size_t)a);
    for (int i = 0; i < 3; i++) { SSL_CTX *c = SSL_CTX_new(TLS_client_method()); ERR_clear_error(); SSL_CTX_free(c); }
    return NULL;
}
int main(int n, char **v) {
    ERR_clear_error(); SSL_CTX *c = SSL_CTX_new(TLS_client_method()); SSL_CTX_free(c);
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    for (size_t i = 0; i < 24; i++) { pthread_t t; pthread_create(&t, &at, work, (void *)(i * 90)); }
    usleep(n > 1 ? atoi(v[1]) : 1000);
    exit(0);
}
