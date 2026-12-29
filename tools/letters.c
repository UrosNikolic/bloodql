// Shapes a line with the letters of the app in every size a person can choose. Drawn wider than its true width, a line
// that was laid out by that width would lose its end. Given the folder of the fonts.
#include "../pkg/ui/linux/text_linux.c"

static const char *LINE = "Double-click a value, or press Enter or F2 on it, and type. Nothing reaches the database yet, 1,234.56 €.";

static float wide(UiText *t, uint32_t face, uint16_t size, float scale) {
    ui_text_set_scale(t, scale);
    float w = 0;
    SizedFont *f = get_font(t, face, size);
    if (f) shape(t, f, get_font(t, FALLBACK_SLOT, size), size, (const uint8_t *)LINE, (uint32_t)strlen(LINE), &w);
    return w / scale;
}

// A sign that looks like an accent has to stand beside the letter in front of it. A real accent still sits on its letter.
static int accents(UiText *t, uint32_t face) {
    static const char *const ALONE[] = {"`path` or `e`", "a^b", "a~b", "e\xc2\xa8 ", "e\xc2\xb4 ", "a\xc2\xaf ", "c\xc2\xb8 "};
    int bad = 0;
    float w = 0;
    ui_text_set_scale(t, 1.0f);
    SizedFont *f = get_font(t, face, 13 * 16), *other = get_font(t, FALLBACK_SLOT, 13 * 16);
    for (size_t i = 0; i < sizeof ALONE / sizeof *ALONE; i++) {
        uint32_t many = shape(t, f, other, 13 * 16, (const uint8_t *)ALONE[i], (uint32_t)strlen(ALONE[i]), &w);
        for (uint32_t k = 0; k < many; k++) if (t->shaped[k].dx != 0 || t->shaped[k].dy != 0) { printf("letter %u of %s is moved by %.1f\n", k, ALONE[i], t->shaped[k].dx); bad++; }
    }
    // Several accents on one letter have no sign of their own, so the font has to place the last one.
    static const char *ON = "x\xcc\x81";
    uint32_t many = shape(t, f, other, 13 * 16, (const uint8_t *)ON, (uint32_t)strlen(ON), &w);
    if (many != 2 || (t->shaped[1].dx == 0 && t->shaped[1].adv != 0)) { printf("a real accent no longer sits on its letter\n"); bad++; }
    return bad;
}

int main(int n, char **v) {
    static const char *FILES[] = {"IBMPlexSans-Regular.ttf", "IBMPlexSans-Medium.ttf", "IBMPlexSans-SemiBold.ttf", "IBMPlexMono-Regular.ttf"};
    UiText *t = n > 1 ? ui_text_create(1.0f) : NULL;
    if (!t) return 2;
    int bad = 0, seen = 0, moved = 0;
    for (uint32_t k = 0; k < 4; k++) {
        char path[PATH_CAP];
        int len = snprintf(path, sizeof path, "%s/%s", v[1], FILES[k]);
        if (!ui_text_register_face(t, UI_FACE_USER + k, (const uint8_t *)path, (uint64_t)len, 0)) { printf("no %s\n", path); return 2; }
        moved += accents(t, UI_FACE_USER + k);
        // Sizes are sixteenths of a point, from 11 to 20.
        for (uint16_t size = 11 * 16; size <= 20 * 16; size += 8) {
            float real = wide(t, UI_FACE_USER + k, size, 64.0f);
            // On a screen of one and of two pixels for a point, from 75 to 160 percent.
            for (int screen = 1; screen <= 2; screen++) for (int all = 75; all <= 160; all += 5) {
                float drawn = wide(t, UI_FACE_USER + k, size, (float)(screen * all) / 100.0f);
                seen++;
                // The app cuts a line that is more than a point too wide.
                if (!(drawn > 0) || drawn > real + 1.0f) { if (bad++ < 5) printf("%s at %g points and %d%% is %.1f wide, not %.1f\n", FILES[k], size / 16.0, screen * all, drawn, real); }
            }
        }
    }
    printf("%d of %d too wide\n%d accents moved\n", bad, seen, moved);
    ui_text_destroy(t);
    return (bad ? 1 : 0) | (moved ? 4 : 0);
}
