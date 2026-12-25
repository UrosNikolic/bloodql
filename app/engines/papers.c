#include "papers.h"
#include "wire.h"

#include <errno.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct { const char *password; bool asked; } Pass;

static int give(char *out, int room, int writing, void *arg) {
    (void)writing;
    Pass *p = arg;
    p->asked = true;
    size_t n = p->password ? strlen(p->password) : 0;
    if (!n || n > (size_t)room) return 0;
    memcpy(out, p->password, n);
    return (int)n;
}

bool key_opens(const char *path, const char *password, char *why, size_t room) {
    FILE *f = fopen(path, "r");
    if (!f) { snprintf(why, room, "The client key %s could not be read.", path); return false; }
    Pass p = { password, false };
    EVP_PKEY *key = PEM_read_PrivateKey(f, NULL, give, &p);
    fclose(f);
    ERR_clear_error();
    if (key) { EVP_PKEY_free(key); return true; }
    if (p.asked && (!password || !*password)) snprintf(why, room, "The client key is locked with a passphrase. Type it on the Encryption page of this connection.");
    else if (p.asked) snprintf(why, room, "This is not the passphrase of the client key.");
    // It may be a form that only the library reads, which says for itself what is wrong with it.
    else return true;
    return false;
}

static bool there(const char *what, const char *path, Result *r) {
    FILE *f = fopen(path, "r");
    if (f) { fclose(f); return true; }
    char why[1200];
    snprintf(why, sizeof why, errno == ENOENT ? "The %s %s is not on this computer." : "The %s %s could not be read.", what, path);
    result_fail(r, BQL_LOST, why);
    free(r->code);
    r->code = copy_text("certificate");
    return false;
}

bool papers_there(Session *s, Result *r) {
    char *mode = wire_setting(s->target, "sslmode", "require"), *ca = wire_setting(s->target, "sslrootcert", ""), *own = wire_setting(s->target, "sslcert", "");
    bool check = strncmp(mode, "verify-", 7) == 0, ok = true;
    if (check && *ca && strcmp(ca, "system")) ok = there("CA certificate", ca, r);
    // Without this the library of PostgreSQL goes on as if no certificate had been chosen.
    if (ok && *own && strcmp(mode, "disable")) ok = there("client certificate", own, r);
    free(mode); free(ca); free(own);
    return ok;
}

static time_t ends(const X509 *cert) {
    struct tm t = { 0 };
    return cert && ASN1_TIME_to_tm(X509_get0_notAfter(cert), &t) == 1 ? timegm(&t) : 0;
}

static void name_of(X509_NAME *from, char *out, int room) {
    out[0] = 0;
    // A few issuers only have a name for the organisation.
    if (X509_NAME_get_text_by_NID(from, NID_commonName, out, room) <= 0 && X509_NAME_get_text_by_NID(from, NID_organizationName, out, room) <= 0) out[0] = 0;
    for (char *p = out; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
}

void papers_say(long check, const char *host, char *text, size_t room) {
    switch (check) {
    case X509_V_ERR_CERT_HAS_EXPIRED: snprintf(text, room, "The certificate of this server has expired."); break;
    case X509_V_ERR_CERT_NOT_YET_VALID: snprintf(text, room, "The certificate of this server is not valid yet, or a clock is wrong."); break;
    case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT: snprintf(text, room, "The certificate of this server is self-signed, so nobody else vouches for it."); break;
    case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
    case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT:
    case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
    case X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE:
    case X509_V_ERR_CERT_UNTRUSTED: snprintf(text, room, "The certificate of this server is from an issuer this connection does not trust."); break;
    case X509_V_ERR_HOSTNAME_MISMATCH:
    case X509_V_ERR_IP_ADDRESS_MISMATCH: snprintf(text, room, "The certificate of this server is for another name than %s.", host && *host ? host : "this host"); break;
    default: snprintf(text, room, "The certificate of this server was refused. %s.", X509_verify_cert_error_string(check));
    }
}

void papers_keep(Session *s, SSL *ssl) {
    if (!ssl) return;
    char text[900], who[300] = "", by[300] = "";
    X509 *cert = SSL_get1_peer_certificate(ssl);
    if (cert) {
        name_of(X509_get_subject_name(cert), who, sizeof who);
        name_of(X509_get_issuer_name(cert), by, sizeof by);
    }
    snprintf(text, sizeof text, "%s\n%s\n%s\n%lld", SSL_get_version(ssl), who, by, (long long)ends(cert));
    X509_free(cert);
    pthread_mutex_lock(&s->lock);
    free(s->papers);
    s->papers = copy_text(text);
    pthread_mutex_unlock(&s->lock);
}

// When the certificate in this file ends, in seconds since 1970, or 0 when it cannot be read.
int64_t bql_certificate_ends(const uint8_t *path, size_t len) {
    char *name = copy_bytes(path, len);
    FILE *f = fopen(name, "r");
    free(name);
    if (!f) return 0;
    X509 *cert = PEM_read_X509(f, NULL, NULL, NULL);
    fclose(f);
    ERR_clear_error();
    int64_t at = ends(cert);
    X509_free(cert);
    return at;
}
