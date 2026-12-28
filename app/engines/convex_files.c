// Files on their way between Convex and this computer. A file is written beside its name first and only gets it once
// all of it is there and is what Convex says it is. Nothing that exists is ever written over.
#include "convex.h"

#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// The kinds of files that people keep in an app, by the end of the name and as the web calls them.
static const struct { const char *end, *type; } kinds[] = {
    { "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" }, { "gif", "image/gif" }, { "webp", "image/webp" }, { "svg", "image/svg+xml" },
    { "avif", "image/avif" }, { "heic", "image/heic" }, { "ico", "image/x-icon" }, { "pdf", "application/pdf" }, { "txt", "text/plain" }, { "md", "text/markdown" },
    { "csv", "text/csv" }, { "json", "application/json" }, { "html", "text/html" }, { "css", "text/css" }, { "js", "text/javascript" }, { "xml", "application/xml" },
    { "zip", "application/zip" }, { "gz", "application/gzip" }, { "mp3", "audio/mpeg" }, { "wav", "audio/wav" }, { "ogg", "audio/ogg" }, { "m4a", "audio/mp4" },
    { "mp4", "video/mp4" }, { "mov", "video/quicktime" }, { "webm", "video/webm" }, { "woff2", "font/woff2" }, { "bin", "application/octet-stream" },
};

static const char *type_by(const char *path) {
    const char *dot = strrchr(path, '.');
    for (size_t i = 0; dot && i < sizeof kinds / sizeof *kinds; i++) if (!strcasecmp(dot + 1, kinds[i].end)) return kinds[i].type;
    return "application/octet-stream";
}

static const char *end_by(const char *type) {
    size_t n = type ? strcspn(type, "; ") : 0;
    for (size_t i = 0; n && i < sizeof kinds / sizeof *kinds; i++) if (strlen(kinds[i].type) == n && !strncasecmp(type, kinds[i].type, n)) return kinds[i].end;
    return "bin";
}

static bool say(Result *r, const char *what, const char *path) {
    Buf b = { 0 };
    convex_say(&b, what, path);
    buf_add(&b, "", 1);
    service_fail(r, BQL_ERROR, "", b.data);
    free(b.data);
    return false;
}

// What is not finished when the program ends is taken away then, since nobody would know what it is.
static char *halves[32];
static pthread_mutex_t halves_lock = PTHREAD_MUTEX_INITIALIZER;

static void sweep(void) {
    if (pthread_mutex_trylock(&halves_lock)) return;
    for (size_t i = 0; i < 32; i++) if (halves[i]) unlink(halves[i]);
    pthread_mutex_unlock(&halves_lock);
}

static void half(const char *path, bool there) {
    static bool asked;
    pthread_mutex_lock(&halves_lock);
    if (!asked) asked = !atexit(sweep);
    for (size_t i = 0; i < 32; i++) {
        if (there ? halves[i] != NULL : !halves[i] || strcmp(halves[i], path)) continue;
        free(halves[i]);
        halves[i] = there ? copy_text(path) : NULL;
        break;
    }
    pthread_mutex_unlock(&halves_lock);
}

// A path from the text of a statement. `~/` is the home of this person.
char *convex_path(Json args, const char *name, Result *r) {
    char *path = json_string(json_get(args, name));
    if (path && !strncmp(path, "~/", 2) && getenv("HOME")) {
        Buf b = { 0 };
        convex_say(&b, "%s%s", getenv("HOME"), path + 1);
        buf_add(&b, "", 1);
        free(path);
        path = b.data;
    }
    if (path && *path == '/') return path;
    say(r, path ? "Write the whole path, from / on. \"%s\" could be anywhere." : "Say which file on this computer, such as { %s: \"~/Downloads/photo.png\" }.", path ? path : name);
    free(path);
    return NULL;
}

// Reads an address of the deployment into a new file. `sum` is what Convex says about it, or null.
static bool save(Convex *c, const char *address, char *to, const char *name, const char *end, const char *sum, Buf *reply, Result *r) {
    struct stat is;
    Buf path = { 0 }, part = { 0 };
    buf_say(&path, to);
    if (!stat(to, &is) && S_ISDIR(is.st_mode)) {
        // In a folder the name is ours, so a second copy gets a number.
        size_t bare = path.len;
        for (unsigned n = 1; n < 1000; n++) {
            path.len = bare;
            convex_say(&path, "%s%s", to[strlen(to) - 1] == '/' ? "" : "/", name);
            if (n > 1) convex_say(&path, " (%u)", n);
            convex_say(&path, ".%s", end);
            buf_add(&path, "", 1);
            if (lstat(path.data, &is)) break;
        }
    } else buf_add(&path, "", 1);
    convex_say(&part, "%s.part", path.data);
    buf_add(&part, "", 1);
    if (!lstat(path.data, &is)) { say(r, "%s is there already, and BloodQL never writes over a file.", path.data); free(path.data); free(part.data); return false; }
    unlink(part.data);
    int fd = open(part.data, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    FILE *into = fd < 0 ? NULL : fdopen(fd, "wb");
    if (!into) {
        Buf why = { 0 };
        convex_say(&why, "%%s cannot be written. %s.", strerror(errno));
        buf_add(&why, "", 1);
        say(r, why.data, path.data);
        free(why.data); free(path.data); free(part.data);
        return false;
    }
    half(part.data, true);
    c->session->seen_rows = c->session->seen_bytes = 0;
    Service *v = &c->service;
    EVP_MD_CTX *md = EVP_MD_CTX_new();
    EVP_DigestInit_ex(md, EVP_sha256(), NULL);
    v->into = into;
    v->sum = md;
    v->poured = 0;
    bool ok = convex_send(c, address, NULL, true, reply, r);
    v->into = NULL;
    v->sum = NULL;
    uint8_t got[EVP_MAX_MD_SIZE];
    unsigned n = 0;
    EVP_DigestFinal_ex(md, got, &n);
    EVP_MD_CTX_free(md);
    if (ok && (fflush(into) || fsync(fd))) ok = say(r, "%s could not be written to the end. Is the disk full?", path.data);
    if (fclose(into) && ok) ok = say(r, "%s could not be written to the end. Is the disk full?", path.data);
    if (ok && sum) {
        char text[2 * EVP_MAX_MD_SIZE];
        EVP_EncodeBlock((unsigned char *)text, got, (int)n);
        if (strcmp(text, sum)) ok = service_fail(r, BQL_LOST, "", "What arrived is not what Convex keeps, so it was thrown away. Try again.");
    }
    // A link never takes the place of a file that somebody made meanwhile.
    if (ok && link(part.data, path.data)) {
        if (errno == EEXIST) ok = say(r, "%s is there already, and BloodQL never writes over a file.", path.data);
        else if (rename(part.data, path.data)) ok = say(r, "%s could not get its name.", path.data);
    }
    unlink(part.data);
    half(part.data, false);
    if (ok) {
        reply->len = 0;
        buf_say(reply, "{\"file\":");
        convex_text(reply, path.data);
        convex_say(reply, ",\"bytes\":%llu.0}", (unsigned long long)v->poured);
    }
    free(path.data);
    free(part.data);
    return ok;
}

// The address without the host, since it is always the deployment itself that is asked.
static const char *inside(const char *url) {
    const char *at = url ? strstr(url, "://") : NULL;
    return at ? strchr(at + 3, '/') : NULL;
}

static bool save_file(Convex *c, Json args, Buf *reply, Result *r) {
    static const char *const names[] = { "url", "sha256", "contentType" };
    char *id = json_string(json_get(args, "id")), *to = id ? convex_path(args, "to", r) : NULL;
    if (!id) return service_fail(r, BQL_ERROR, "", "Say which file, such as { id: \"…\", to: \"~/Downloads\" }. The table _storage has their ids.");
    if (!to) { free(id); return false; }
    Buf ask = { 0 };
    Json value, f[3];
    buf_say(&ask, "{\"componentId\":null,\"storageId\":");
    convex_text(&ask, id);
    buf_say(&ask, "}");
    buf_add(&ask, "", 1);
    bool ok = convex_call(c, "query", "_system/frontend/fileStorageV2:getFile", NULL, ask.data, true, reply, &value, r);
    free(ask.data);
    if (ok && (json_kind(value) != '{' || !json_fields(&value, names, f, 3))) ok = service_fail(r, BQL_ERROR, "", "There is no file with this id.");
    if (ok) {
        char *url = json_string(f[0]), *sum = json_string(f[1]), *type = json_string(f[2]);
        const char *path = inside(url);
        ok = path ? save(c, path, to, id, end_by(type), sum, reply, r) : service_fail(r, BQL_ERROR, "", "Convex gave no address for this file.");
        free(url); free(sum); free(type);
    }
    free(id);
    free(to);
    return ok;
}

static bool add_file(Convex *c, Json args, Buf *reply, Result *r) {
    char *path = convex_path(args, "from", r), *type = json_string(json_get(args, "type"));
    if (!path) { free(type); return false; }
    struct stat is;
    FILE *from = fopen(path, "rbe");
    bool ok = from && !fstat(fileno(from), &is) && S_ISREG(is.st_mode);
    if (!ok) say(r, "%s cannot be read.", path);
    // It becomes a line of the request, so it may only hold what a type does.
    for (const char *p = type; ok && p && *p; p++) if ((unsigned char)*p < ' ' || (unsigned char)*p > '~') ok = service_fail(r, BQL_ERROR, "", "This is no type of a file. Write one such as image/png.");
    Json value;
    char *url = NULL;
    if (ok) ok = convex_call(c, "mutation", "_system/frontend/fileStorageV2:generateUploadUrl", NULL, "{}", false, reply, &value, r);
    if (ok) {
        url = json_string(value);
        const char *address = inside(url);
        Web *web = &c->service.web;
        web->from = from;
        web->size = (uint64_t)is.st_size;
        web->type = type ? type : type_by(path);
        web->sent = &c->session->seen_bytes;
        c->session->seen_bytes = 0;
        ok = address ? convex_send(c, address, "", false, reply, r) : service_fail(r, BQL_ERROR, "", "Convex gave no address for this file.");
        web->from = NULL;
        web->type = NULL;
        web->sent = NULL;
    }
    if (from) fclose(from);
    if (ok) {
        char *id = json_string(json_get((Json){ reply->data, reply->data + reply->len }, "storageId"));
        ok = id || service_fail(r, BQL_LOST, "", "Convex did not say whether it has the file. Look at _storage before you try again.");
        if (ok) {
            reply->len = 0;
            buf_say(reply, "{\"id\":");
            convex_text(reply, id);
            convex_say(reply, ",\"bytes\":%llu.0}", (unsigned long long)is.st_size);
        }
        free(id);
    }
    free(url); free(path); free(type);
    return ok;
}

static bool save_backup(Convex *c, Json args, Buf *reply, Result *r) {
    char *id = json_string(json_get(args, "id")), *to = id ? convex_path(args, "to", r) : NULL, address[200], name[140], *call = json_string(json_get(args, "name"));
    bool ok = id && strlen(id) < 100 && !id[strspn(id, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")];
    if (!ok) service_fail(r, BQL_ERROR, "", "Say which backup, such as { id: \"…\", to: \"~/Downloads\" }. _convex_backups has their ids.");
    if (ok && to) {
        snprintf(address, sizeof address, "/api/v1/backups/%s/download", id);
        // A name may be anything but a way to another folder.
        bool plain = call && *call && *call != '.' && strlen(call) < sizeof name && !strchr(call, '/');
        snprintf(name, sizeof name, "%s%s", plain ? "" : "convex-", plain ? call : id);
        ok = save(c, address, to, name, "zip", NULL, reply, r);
    } else ok = false;
    free(call);
    free(id);
    free(to);
    return ok;
}

bool convex_file_command(Convex *c, const char *name, Json args, Buf *reply, Result *r, bool *ok) {
    bool (*const does)(Convex *, Json, Buf *, Result *) = !strcmp(name, "save_file") ? save_file : !strcmp(name, "add_file") ? add_file : !strcmp(name, "save_backup") ? save_backup : NULL;
    if (!does) return false;
    *ok = c->session->agent ? service_fail(r, BQL_ERROR, "", "Agents cannot reach the files on this computer. The person can do this in BloodQL.") : does(c, args, reply, r);
    return true;
}
