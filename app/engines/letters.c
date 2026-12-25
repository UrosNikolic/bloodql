// Finds the fonts of this computer, and writes a copy of one that fits the window.
//
// Every width and height in the window was made for IBM Plex. A copy says that its square is a little larger or
// smaller, so its letters are as wide as those of Plex, and it has the same lines above and below. Then any font
// stands where Plex stood and nothing has to move.
#include "engine.h"
#include "letters.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MOST_FONT = 96 << 20, WEIGHTS = 3 };

typedef struct {
    char *family;
    bool even;
    // The upright letters closest to regular, medium and semibold, and how far they are from it.
    char *path[WEIGHTS], *name[WEIGHTS];
    int index[WEIGHTS], off[WEIGHTS];
} Family;

typedef struct {
    Family *all;
    size_t n, cap;
} Families;

static const int WANTED[WEIGHTS] = { 400, 500, 600 };

static void add_font(Families *f, const char *family, const char *path, int index, const char *name, int weight, bool even) {
    if (!family[0] || family[0] == '.' || strpbrk(family, "\t\n") || strpbrk(path, "\t\n")) return;
    Family *one = NULL;
    for (size_t i = f->n; i-- > 0;) if (strcmp(f->all[i].family, family) == 0) { one = &f->all[i]; break; }
    if (!one) {
        if (f->n == f->cap) {
            f->cap = f->cap ? f->cap * 2 : 64;
            f->all = realloc(f->all, f->cap * sizeof *f->all);
            if (!f->all) abort();
        }
        one = &f->all[f->n++];
        *one = (Family){ .family = strdup(family), .off = { 9999, 9999, 9999 } };
    }
    one->even |= even;
    for (int w = 0; w < WEIGHTS; w++) {
        int off = abs(weight - WANTED[w]);
        // Between two that are as far, the stronger one is easier to tell from regular.
        if (off > one->off[w] || (off == one->off[w] && !(w > 0 && weight > WANTED[w]))) continue;
        free(one->path[w]);
        free(one->name[w]);
        one->path[w] = strdup(path);
        one->name[w] = strdup(name ? name : "");
        one->index[w] = index;
        one->off[w] = off;
    }
}

static int by_name(const void *a, const void *b) { return strcasecmp(((const Family *)a)->family, ((const Family *)b)->family); }

#ifdef __APPLE__
#include <CoreText/CoreText.h>

static bool words_of(CFStringRef s, char *out, size_t cap) {
    return s && CFGetTypeID(s) == CFStringGetTypeID() && CFStringGetCString(s, out, (CFIndex)cap, kCFStringEncodingUTF8);
}

static bool find_fonts(Families *f) {
    CTFontCollectionRef all = CTFontCollectionCreateFromAvailableFonts(NULL);
    if (!all) return false;
    CFArrayRef list = CTFontCollectionCreateMatchingFontDescriptors(all);
    CFRelease(all);
    if (!list) return false;
    for (CFIndex i = 0; i < CFArrayGetCount(list); i++) {
        CTFontDescriptorRef d = CFArrayGetValueAtIndex(list, i);
        CFStringRef family = CTFontDescriptorCopyAttribute(d, kCTFontFamilyNameAttribute);
        CFStringRef name = CTFontDescriptorCopyAttribute(d, kCTFontNameAttribute);
        CFURLRef at = CTFontDescriptorCopyAttribute(d, kCTFontURLAttribute);
        CFDictionaryRef traits = CTFontDescriptorCopyAttribute(d, kCTFontTraitsAttribute);
        char fam[256], ps[256], path[1024];
        double weight = 0, slant = 0, width = 0;
        int32_t bits = 0;
        if (traits) {
            CFNumberRef n = CFDictionaryGetValue(traits, kCTFontWeightTrait);
            if (n) CFNumberGetValue(n, kCFNumberDoubleType, &weight);
            if ((n = CFDictionaryGetValue(traits, kCTFontSlantTrait))) CFNumberGetValue(n, kCFNumberDoubleType, &slant);
            if ((n = CFDictionaryGetValue(traits, kCTFontWidthTrait))) CFNumberGetValue(n, kCFNumberDoubleType, &width);
            if ((n = CFDictionaryGetValue(traits, kCTFontSymbolicTrait))) CFNumberGetValue(n, kCFNumberSInt32Type, &bits);
        }
        if (words_of(family, fam, sizeof fam) && words_of(name, ps, sizeof ps) && at && CFURLGetFileSystemRepresentation(at, true, (UInt8 *)path, sizeof path)
            && fabs(slant) < 0.01 && fabs(width) < 0.05) {
            // CoreText counts from -1 to 1, with 0 for regular, 0.23 for medium, 0.3 for semibold and 0.4 for bold.
            int w = weight < -0.1 ? 300 : weight < 0.1 ? 400 : weight < 0.27 ? 500 : weight < 0.35 ? 600 : weight < 0.5 ? 700 : 900;
            add_font(f, fam, path, -1, ps, w, (bits & kCTFontTraitMonoSpace) != 0);
        }
        if (family) CFRelease(family);
        if (name) CFRelease(name);
        if (at) CFRelease(at);
        if (traits) CFRelease(traits);
    }
    CFRelease(list);
    return true;
}
#else
#include <dlfcn.h>

// Only what is needed of fontconfig, which the window has loaded already.
typedef struct { int n, cap; void **fonts; } FontSet;

static bool find_fonts(Families *f) {
    void *lib = dlopen("libfontconfig.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) return false;
    void *(*make)(void) = (void *(*)(void))dlsym(lib, "FcPatternCreate");
    void (*drop)(void *) = (void (*)(void *))dlsym(lib, "FcPatternDestroy");
    void *(*parts)(const char *, ...) = (void *(*)(const char *, ...))dlsym(lib, "FcObjectSetBuild");
    void (*drop_parts)(void *) = (void (*)(void *))dlsym(lib, "FcObjectSetDestroy");
    FontSet *(*list)(void *, void *, void *) = (FontSet *(*)(void *, void *, void *))dlsym(lib, "FcFontList");
    void (*drop_list)(FontSet *) = (void (*)(FontSet *))dlsym(lib, "FcFontSetDestroy");
    int (*words)(const void *, const char *, int, unsigned char **) = (int (*)(const void *, const char *, int, unsigned char **))dlsym(lib, "FcPatternGetString");
    int (*number)(const void *, const char *, int, int *) = (int (*)(const void *, const char *, int, int *))dlsym(lib, "FcPatternGetInteger");
    if (!make || !drop || !parts || !drop_parts || !list || !drop_list || !words || !number) return false;
    void *any = make();
    void *what = parts("family", "file", "index", "spacing", "weight", "slant", "width", "fontformat", (char *)0);
    FontSet *all = any && what ? list(NULL, any, what) : NULL;
    if (what) drop_parts(what);
    if (any) drop(any);
    if (!all) return false;
    for (int i = 0; i < all->n; i++) {
        void *p = all->fonts[i];
        unsigned char *family = NULL, *file = NULL, *format = NULL;
        int index = 0, spacing = 0, weight = 80, slant = 0, width = 100;
        if (words(p, "family", 0, &family) != 0 || words(p, "file", 0, &file) != 0) continue;
        if (words(p, "fontformat", 0, &format) != 0 || (strcmp((char *)format, "TrueType") != 0 && strcmp((char *)format, "CFF") != 0)) continue;
        number(p, "index", 0, &index);
        number(p, "spacing", 0, &spacing);
        number(p, "weight", 0, &weight);
        number(p, "slant", 0, &slant);
        number(p, "width", 0, &width);
        // A named kind of a font that can change its weight is no file of its own.
        if (slant != 0 || width != 100 || index >> 16) continue;
        int w = weight < 75 ? 300 : weight < 90 ? 400 : weight < 140 ? 500 : weight < 190 ? 600 : weight < 203 ? 700 : 900;
        // Some fonts for code do not say that their letters are equally wide. The copy finds out.
        bool named = strcasestr((char *)family, "mono") || strcasestr((char *)family, "code") || strcasestr((char *)family, "term");
        add_font(f, (char *)family, (char *)file, index, "", w, spacing >= 90 || (named && font_is_even((char *)file, index, "")));
    }
    drop_list(all);
    return true;
}
#endif

static void drop_fonts(Families *f) {
    for (size_t i = 0; i < f->n; i++) {
        free(f->all[i].family);
        for (int w = 0; w < WEIGHTS; w++) { free(f->all[i].path[w]); free(f->all[i].name[w]); }
    }
    free(f->all);
}

int fonts_write(const char *out) {
    Families f = { 0 };
    if (!find_fonts(&f)) return -1;
    qsort(f.all, f.n, sizeof *f.all, by_name);
    FILE *file = fopen(out, "w");
    int wrote = file ? 0 : -1;
    for (size_t i = 0; file && i < f.n; i++) {
        const Family *one = &f.all[i];
        // Symbols, emoji and scripts without our letters cannot be the font of a window.
        if (!one->path[0] || !font_has_letters(one->path[0], one->index[0], one->name[0])) continue;
        fprintf(file, "%d\t%s\n", one->even, one->family);
        wrote++;
    }
    drop_fonts(&f);
    if (file && fclose(file) != 0) wrote = -1;
    return wrote;
}

const char *fonts_make(const char *text, const char *code, const char *like, const char *out) {
    static const char *const faces[] = { "text", "text-medium", "text-semibold", "code" };
    static const char *const plex[] = { "IBMPlexSans-Regular", "IBMPlexSans-Medium", "IBMPlexSans-SemiBold", "IBMPlexMono-Regular" };
    Families f = { 0 };
    if (!find_fonts(&f)) return "The fonts of this computer could not be read.";
    const char *wrong = NULL;
    for (int k = 0; k < 4 && !wrong; k++) {
        const char *name = k < 3 ? text : code;
        if (!name[0]) continue;
        const Family *one = NULL;
        for (size_t i = 0; i < f.n && !one; i++) if (strcmp(f.all[i].family, name) == 0) one = &f.all[i];
        int w = k < 3 ? k : 0;
        if (!one || !one->path[w]) { wrong = "This computer does not have this font."; break; }
        char from[1200], to[1200];
        snprintf(from, sizeof from, "%s/%s.ttf", like, plex[k]);
        snprintf(to, sizeof to, "%s/%s.ttf", out, faces[k]);
        wrong = font_fit(one->path[w], one->index[w], one->name[w], from, to);
    }
    drop_fonts(&f);
    return wrong;
}

// A font file is a list of named tables. Everything in it is written with the largest byte first.
typedef struct {
    uint8_t *data;
    size_t len;
    // Where the list of tables of this face begins, and how many it has.
    size_t head;
    uint32_t tables;
} Font;

static uint32_t two(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t four(const uint8_t *p) { return two(p) << 16 | two(p + 2); }
static void put_two(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put_four(uint8_t *p, uint32_t v) { put_two(p, v >> 16); put_two(p + 2, v & 0xffff); }

static uint8_t *table_of(const Font *f, const char *name, uint32_t *len) {
    for (uint32_t i = 0; i < f->tables; i++) {
        const uint8_t *row = f->data + f->head + 12 + 16u * i;
        if (memcmp(row, name, 4) != 0) continue;
        uint32_t at = four(row + 8), n = four(row + 12);
        if (at > f->len || n > f->len - at) return NULL;
        *len = n;
        return f->data + at;
    }
    return NULL;
}

// Whether the face calls itself by this PostScript name.
static bool is_called(const Font *f, const char *name) {
    uint32_t len;
    const uint8_t *t = table_of(f, "name", &len);
    if (!t || len < 6) return false;
    uint32_t n = two(t + 2), words = two(t + 4);
    size_t want = strlen(name);
    for (uint32_t i = 0; i < n && 6 + 12 * (i + 1) <= len; i++) {
        const uint8_t *r = t + 6 + 12 * i;
        uint32_t l = two(r + 8), at = words + two(r + 10);
        if (two(r + 6) != 6 || at > len || l > len - at) continue;
        // One byte a letter on old Macs, two everywhere else.
        uint32_t step = two(r) == 1 ? 1 : 2;
        if (l != want * step) continue;
        size_t k = 0;
        while (k < want && t[at + k * step + step - 1] == (uint8_t)name[k]) k++;
        if (k == want) return true;
    }
    return false;
}

static bool open_face(Font *f, size_t at) {
    if (at > f->len || f->len - at < 12) return false;
    f->head = at;
    f->tables = two(f->data + at + 4);
    return f->tables > 0 && f->tables < 256 && 12 + 16u * (size_t)f->tables <= f->len - at;
}

static bool open_font(Font *f, const char *path, int index, const char *name) {
    *f = (Font){ 0 };
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 12 || st.st_size > MOST_FONT) { if (fd >= 0) close(fd); return false; }
    f->len = (size_t)st.st_size;
    f->data = malloc(f->len);
    size_t got = 0;
    while (f->data && got < f->len) {
        ssize_t n = read(fd, f->data + got, f->len - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        got += (size_t)n;
    }
    close(fd);
    bool good = f->data && got == f->len;
    if (good && memcmp(f->data, "ttcf", 4) == 0) {
        uint32_t n = four(f->data + 8);
        good = false;
        for (uint32_t i = 0; i < n && 16 + 4u * (size_t)i <= f->len; i++) {
            if (index >= 0 && (uint32_t)index != i) continue;
            if (!open_face(f, four(f->data + 12 + 4u * i))) continue;
            if (index >= 0 || !name[0] || is_called(f, name)) { good = true; break; }
        }
    } else if (good) good = open_face(f, 0);
    if (!good) { free(f->data); f->data = NULL; }
    return good;
}

static uint32_t glyph_of(const uint8_t *t, uint32_t len, uint32_t letter) {
    if (len < 4) return 0;
    uint32_t n = two(t + 2);
    for (uint32_t i = 0; i < n && 4 + 8 * (i + 1) <= len; i++) {
        uint32_t kind = two(t + 4 + 8 * i), part = two(t + 6 + 8 * i), at = four(t + 8 + 8 * i);
        if (!(kind == 0 || (kind == 3 && (part == 1 || part == 10))) || at > len || len - at < 16) continue;
        const uint8_t *c = t + at;
        uint32_t room = len - at;
        if (two(c) == 4) {
            uint32_t segs = two(c + 6) / 2;
            if (16 + 8 * segs > room) continue;
            const uint8_t *ends = c + 14, *starts = ends + 2 * segs + 2, *deltas = starts + 2 * segs, *ranges = deltas + 2 * segs;
            for (uint32_t k = 0; k < segs; k++) {
                if (two(ends + 2 * k) < letter) continue;
                uint32_t from = two(starts + 2 * k), range = two(ranges + 2 * k);
                if (from > letter) break;
                if (range == 0) return (letter + two(deltas + 2 * k)) & 0xffff;
                size_t place = (size_t)(ranges - c) + 2 * k + range + 2 * (letter - from);
                if (place + 2 > room) break;
                uint32_t g = two(c + place);
                return g ? (g + two(deltas + 2 * k)) & 0xffff : 0;
            }
        } else if (two(c) == 12) {
            uint32_t groups = four(c + 12);
            for (uint32_t k = 0; k < groups && 16 + 12 * ((size_t)k + 1) <= room; k++) {
                const uint8_t *g = c + 16 + 12 * k;
                if (letter >= four(g) && letter <= four(g + 4)) return four(g + 8) + letter - four(g);
            }
        }
    }
    return 0;
}

// How often a letter comes in a hundred, in the names and sentences that stand in a window.
static const char *const COMMON = "eeeeeeeeeeeettttttttaaaaaaaoooooooiiiiiiinnnnnnnssssssrrrrrrhhhhddddlllluuucccmmmppggyybbwwffvk0012 ";

static double wide_of(const Font *f, const uint8_t *cmap, uint32_t cmap_len, uint32_t letter) {
    uint32_t hhea_len, hmtx_len;
    const uint8_t *hhea = table_of(f, "hhea", &hhea_len), *hmtx = table_of(f, "hmtx", &hmtx_len);
    if (!hhea || hhea_len < 36 || !hmtx) return 0;
    uint32_t g = glyph_of(cmap, cmap_len, letter), n = two(hhea + 34);
    if (!g || !n) return 0;
    if (g >= n) g = n - 1;
    return 4 * ((size_t)g + 1) <= hmtx_len ? two(hmtx + 4 * g) : 0;
}

// The middle width of our letters, in the units of the font. Zero when one is missing.
static double middle_of(const Font *f) {
    uint32_t len;
    const uint8_t *cmap = table_of(f, "cmap", &len);
    if (!cmap) return 0;
    double sum = 0;
    for (const char *p = COMMON; *p; p++) {
        double w = wide_of(f, cmap, len, (uint8_t)*p);
        if (w <= 0) return 0;
        sum += w;
    }
    return sum / (double)strlen(COMMON);
}

bool font_has_letters(const char *path, int index, const char *name) {
    Font f;
    if (!open_font(&f, path, index, name)) return false;
    bool good = middle_of(&f) > 0;
    free(f.data);
    return good;
}

bool font_is_even(const char *path, int index, const char *name) {
    Font f;
    if (!open_font(&f, path, index, name)) return false;
    uint32_t len;
    const uint8_t *cmap = table_of(&f, "cmap", &len);
    double i = cmap ? wide_of(&f, cmap, len, 'i') : 0;
    bool even = i > 0 && i == wide_of(&f, cmap, len, 'W') && i == wide_of(&f, cmap, len, '.');
    free(f.data);
    return even;
}

static uint32_t sum_of(const uint8_t *p, uint32_t len) {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < len; i += 4) {
        uint8_t last[4] = { 0 };
        memcpy(last, p + i, len - i < 4 ? len - i : 4);
        sum += four(last);
    }
    return sum;
}

const char *font_fit(const char *path, int index, const char *name, const char *like, const char *out) {
    Font f, model;
    if (!open_font(&f, path, index, name)) return "This font could not be read.";
    if (!open_font(&model, like, 0, "")) { free(f.data); return "The font of BloodQL could not be read."; }
    uint32_t n, m, c;
    uint8_t *head = table_of(&f, "head", &n), *hhea = table_of(&f, "hhea", &m);
    const uint8_t *their_head = table_of(&model, "head", &c), *their_hhea = table_of(&model, "hhea", &c);
    double mine = middle_of(&f), wanted = middle_of(&model);
    const char *wrong = NULL;
    if (!head || n < 54 || !hhea || m < 36 || !their_head || !their_hhea || mine <= 0 || wanted <= 0) wrong = "This font has no letters that BloodQL can use.";
    double em = 0;
    if (!wrong) {
        double their_em = two(their_head + 18);
        em = mine / (wanted / their_em);
        if (em < 16 || em > 16384) wrong = "The letters of this font are too wide or too narrow.";
#ifdef __APPLE__
        uint32_t outlines;
        // Outlines of this kind carry a size of their own, which a Mac follows.
        if (!wrong && table_of(&f, "CFF ", &outlines) && fabs(em / two(head + 18) - 1) > 0.02) wrong = "The letters of this font are too wide or too narrow.";
        if (!wrong && table_of(&f, "CFF ", &outlines)) em = two(head + 18);
#endif
        if (!wrong) {
            put_two(head + 18, (uint32_t)(em + 0.5));
            for (int at = 4; at <= 8; at += 2) put_two(hhea + at, (uint32_t)(int32_t)lround((int16_t)two(their_hhea + at) / their_em * em) & 0xffff);
            uint32_t os_len;
            uint8_t *os = table_of(&f, "OS/2", &os_len);
            // The lines above and below stand here a second time, and some systems read these.
            if (os && os_len >= 78) {
                int up = (int16_t)two(hhea + 4), down = (int16_t)two(hhea + 6);
                put_two(os + 68, (uint32_t)up & 0xffff);
                put_two(os + 70, (uint32_t)down & 0xffff);
                put_two(os + 72, two(hhea + 8));
                put_two(os + 74, (uint32_t)up & 0xffff);
                put_two(os + 76, (uint32_t)(-down) & 0xffff);
            }
        }
    }
    if (!wrong) {
        // One face in a file of its own, also when it came out of a collection.
        size_t len = 12 + 16u * (size_t)f.tables;
        for (uint32_t i = 0; i < f.tables; i++) len += (four(f.data + f.head + 12 + 16u * i + 12) + 3u) & ~(size_t)3;
        uint8_t *all = len <= MOST_FONT + 4096u ? calloc(1, len) : NULL;
        size_t at = 12 + 16u * (size_t)f.tables;
        uint8_t *own_head = NULL;
        if (all) memcpy(all, f.data + f.head, 12);
        for (uint32_t i = 0; all && i < f.tables; i++) {
            const uint8_t *row = f.data + f.head + 12 + 16u * i;
            uint32_t from = four(row + 8), size = four(row + 12);
            if (from > f.len || size > f.len - from) { wrong = "This font could not be read."; break; }
            memcpy(all + at, f.data + from, size);
            if (memcmp(row, "head", 4) == 0) { own_head = all + at; put_four(own_head + 8, 0); }
            uint8_t *to = all + 12 + 16u * i;
            memcpy(to, row, 4);
            put_four(to + 4, sum_of(all + at, size));
            put_four(to + 8, (uint32_t)at);
            put_four(to + 12, size);
            at += (size + 3u) & ~(size_t)3;
        }
        if (!all || !own_head) wrong = wrong ? wrong : "This font could not be read.";
        if (!wrong) {
            put_four(own_head + 8, 0xB1B0AFBAu - sum_of(all, (uint32_t)len));
            char half[1100];
            snprintf(half, sizeof half, "%s.new", out);
            FILE *file = fopen(half, "wb");
            bool good = file && fwrite(all, 1, len, file) == len;
            if (file && fclose(file) != 0) good = false;
            if (!good || rename(half, out) != 0) { unlink(half); wrong = "The font could not be saved. The disk may be full."; }
        }
        free(all);
    }
    free(f.data);
    free(model.data);
    return wrong;
}
