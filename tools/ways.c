// Shapes lines that run both ways and says which letters stand where, from left to right. Given the folder of the fonts.
#include "../pkg/ui/linux/text_linux.c"

static int bad = 0, seen = 0;

// The letters as they stand on the screen, one for each group of glyphs.
static void read_off(const UiText *t, uint32_t n, const char *s, char *out) {
    char *to = out;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t at = t->shaped[i].cluster, end = at;
        if (i > 0u && t->shaped[i - 1u].cluster == at) continue;
        (void)ui_way_letter((const uint8_t *)s, (uint32_t)strlen(s), &end);
        memcpy(to, s + at, end - at);
        to += end - at;
    }
    *to = 0;
}

static void same(const char *what, const char *is, const char *want) {
    seen++;
    if (strcmp(is, want) != 0) { bad++; printf("%s\n  is    %s\n  wants %s\n", what, is, want); }
}

int main(int n, char **v) {
    UiText *t = n > 1 ? ui_text_create(1.0f) : NULL;
    if (!t) return 2;
    char path[PATH_CAP], out[4096];
    int len = snprintf(path, sizeof path, "%s/%s", v[1], "IBMPlexMono-Regular.ttf");
    if (!ui_text_register_face(t, UI_FACE_USER, (const uint8_t *)path, (uint64_t)len, 0)) { printf("no %s\n", path); return 2; }
    SizedFont *f = get_font(t, UI_FACE_USER, 13 * 16), *fb = get_font(t, FALLBACK_SLOT, 13 * 16);
    if (!f) return 2;
    // Every line as it is stored, and its letters from left to right.
    static const char *LINES[][2] = {
        {"user8@example.com", "user8@example.com"},
        {"שלום", "םולש"},
        {"שלום John 1204", "John 1204 םולש"},
        {"John שלום 1204", "John 1204 םולש"},
        {"חברה 1,204.50 בע", "עב 1,204.50 הרבח"},
        // Brackets are drawn mirrored there, so each is told by the letter it is stored as.
        {"(8, 'שלום', 'X-12')", ")'X-12' ,'םולש' ,8("},
        {"id 7 = 'אב', 'גד' or 9", "id 7 = 'דג' ,'בא' or 9"},
    };
    for (size_t i = 0; i < sizeof LINES / sizeof *LINES; i++) {
        float w = 0;
        uint32_t got = shape(t, f, fb, 13 * 16, (const uint8_t *)LINES[i][0], (uint32_t)strlen(LINES[i][0]), &w);
        read_off(t, got, LINES[i][0], out);
        same(LINES[i][0], out, LINES[i][1]);
        // No letter has a width when it is not drawn, and none is drawn twice.
        float sum = 0;
        for (uint32_t k = 0; k < got; k++) sum += t->shaped[k].adv;
        seen++;
        if (fabsf(sum - w) > 0.01f) { bad++; printf("%s is %f wide and says %f\n", LINES[i][0], sum, w); }
    }
    // Too long for its place, a line loses what is read last.
    static const char *LONG = "שלום John 1204";
    float w = 0;
    uint32_t space, got = shape(t, f, fb, 13 * 16, (const uint8_t *)LONG, (uint32_t)strlen(LONG), &w), cut = way_fits(t, (const uint8_t *)LONG, (uint32_t)strlen(LONG), w * 0.7f, &space);
    snprintf(out, sizeof out, "%.*s", (int)cut, LONG);
    seen++;
    if (got == 0u || cut == 0u || strncmp(LONG, out, strlen("שלום J")) != 0 || strstr(out, "1204")) { bad++; printf("what fits is %s\n", out); }
    // Many letters in turns never run over the edge of a list.
    char *many = malloc(60001);
    for (int i = 0; i < 20000; i++) memcpy(many + i * 3, i % 2 ? "אa" : "1 .", 3);
    many[60000] = 0;
    uint32_t glyphs = shape(t, f, fb, 13 * 16, (const uint8_t *)many, 60000, &w);
    seen++;
    if (glyphs == 0u || glyphs > SHAPE_CAP || t->way_count > UI_STRETCHES || t->ways[t->way_count - 1u].hi != 60000u) { bad++; printf("a long line gave %u glyphs in %u stretches\n", glyphs, t->way_count); }
    free(many);
    ui_text_destroy(t);
    printf("%d of %d wrong\n", bad, seen);
    return bad != 0;
}
