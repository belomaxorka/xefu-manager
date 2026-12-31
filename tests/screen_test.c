/* Host-only test. Link with src/screen.c, without the GPU, SDK or game data. */
#include "screen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const int modes[][2] = {
    {640,480}, {720,480}, {720,576}, {768,576}, {800,600},
    {848,480}, {852,480}, {854,480}, {960,540}, {1024,768},
    {1152,864}, {1280,720}, {1280,768}, {1280,800}, {1280,960},
    {1280,1024}, {1360,768}, {1366,768}, {1440,900}, {1680,1050},
    {1920,540}, {1920,1080}
};

static const char *const names[] = {
    "Auto + Config Loader", "Auto from ZIP", "XeFu7 + Config Loader",
    "XeFu 2021c", "XeFu 2021b", "XeFu 2021a", "XeFu 2019", "XeFu 7b",
    "XeFu 7", "XeFu 6", "XeFu 5", "XeFu 3", "XeFu 2", "XeFu 1.1", "XeFu 1"
};
static const char *const hints[] = {
    "Selects a core for each game. XeFu7 uses external game profiles.",
    "Uses the original ConsoleMods cores. Profiles stay on disk.",
    "Loads external profiles for all original Xbox games.",
    "Uses one core for all games. External profiles are off."
};

enum { READY, CONFIRM, BUSY, CHECKING, ERROR, INVALID };
static const struct { int state; const char *status, *detail; } cases[] = {
    {READY, "Ready", ""},
    {READY, "Ready", "All core checksums match."},
    {READY, "Ready", "Updated 1024   Custom profiles kept 1024   Git abcdef12"},
    {CONFIRM, "Apply this mode?", "This change affects all original Xbox games."},
    {CHECKING, "Checking XeFu files", "Verifying checksums"},
    {BUSY, "Switching cores", "Verifying checksums"},
    {BUSY, "Checking profiles on GitHub", "Goatman13 / xefu / Configs"},
    {BUSY, "Reading the file list", "1 / 1024"},
    {BUSY, "Checking local files", "123 / 1024"},
    {BUSY, "Verifying downloads", "567 / 1024"},
    {BUSY, "Backing up existing profiles", "987 / 1024"},
    {BUSY, "Installing verified profiles", "1024 / 1024"},
    {ERROR, "Action failed", "Check managed.txt and pending.txt in the app folder."},
    {ERROR, "Action failed", "Compatibility/Configs is missing or inaccessible."},
    {ERROR, "Action failed", "Could not switch cores. Check the Cores folder and HddX."},
    {INVALID, "Action failed", "Check HddX and the XeFu files. Writing is disabled."}
};

typedef struct { int x, y, right, bottom; char text[512]; } Field;
static Field fields[24];
static size_t used, next;
static Screen view;

static void fail(const char *reason, const char *s, const char *other)
{
    fprintf(stderr, "%dx%d [%s, %s, auto=%d] %s: \"%s\" / \"%s\"\n",
            view.width, view.height, view.choice, view.status, view.automatic,
            reason, s, other);
    exit(EXIT_FAILURE);
}

/* Reject partial characters even at wrapping boundaries. Each Unicode scalar
 * in this font occupies one cell, regardless of its UTF-8 byte length. */
static int glyphs(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;
    while (*p) {
        unsigned lead = *p++;
        if (lead < 0x20 || lead == 0x7f || (lead >= 0x80 && lead < 0xc2) ||
            lead > 0xf4 || (lead == 0xe0 && *p < 0xa0) ||
            (lead == 0xed && *p >= 0xa0) || (lead == 0xf0 && *p < 0x90) ||
            (lead == 0xf4 && *p >= 0x90))
            fail("invalid UTF-8 or control character", s, "");
        int extra = (lead >= 0xc2) + (lead >= 0xe0) + (lead >= 0xf0);
        for (int i = 0; i < extra; ++i)
            if ((*p++ & 0xc0) != 0x80)
                fail("missing UTF-8 continuation", s, "");
        ++n;
    }
    return n;
}

static void capture(int x, int y, int scale, uint32_t color, const char *s)
{
    (void)color;
    if (used == COUNT(fields) || !*s || strlen(s) >= sizeof fields[0].text ||
        scale < 1 || scale > view.height / 20)
        fail("invalid draw", s, "");
    Field *f = &fields[used];
    f->x = x;
    f->y = y;
    f->right = x + 10 * scale * glyphs(s);
    f->bottom = y + 20 * scale;
    strcpy(f->text, s);
    int mx = view.width / 10, my = view.height / 10;
    if (x < mx || y < my || f->right > view.width - mx || f->bottom > view.height - my)
        fail("outside title-safe area", s, "");
    for (size_t i = 0; i < used; ++i) {
        const Field *p = &fields[i];
        if (x < p->right && p->x < f->right && y < p->bottom && p->y < f->bottom)
            fail("overlap", s, p->text);
    }
    ++used;
}

/* Safe rectangles alone would miss a dropped label or a clipped last line.
 * Check every emitted string in paint order, allowing only word wrapping. */
static void expect(const char *want)
{
    if (next == used || strcmp(fields[next].text, want))
        fail("missing or changed field", want, next == used ? "" : fields[next].text);
    ++next;
}

static void paragraph(const char *s)
{
    for (int line = 0; *s && line < 2; ++line) {
        if (next == used)
            fail("missing paragraph", s, "");
        const char *part = fields[next++].text;
        size_t n = strlen(part);
        if (strncmp(s, part, n) || (s[n] && s[n] != ' '))
            fail("changed or broken word", s, part);
        s += n;
        while (*s == ' ') ++s;
    }
    if (*s) fail("truncated paragraph", s, "");
}

static void check_frame(void)
{
    used = next = 0;
    draw_screen(&view, capture);
    char tmp[128];
    expect("XeFu Manager");
    snprintf(tmp, sizeof tmp, "%dx%d", view.width, view.height);
    expect(tmp);
    snprintf(tmp, sizeof tmp, "Active   %s", view.active);
    expect(tmp);
    expect("GitHub   /   Configs");
    expect(view.automatic ? "On startup" : "Manual");
    expect("SELECT CORE   <  >");
    snprintf(tmp, sizeof tmp, "%02d / %02d", view.index + 1, view.count);
    expect(tmp);
    expect(view.choice);
    paragraph(view.hint);
    expect("Some saves may not work with a different core.");
    expect(view.status);
    paragraph(view.detail);
    if (view.busy) {
        expect("Keep the console on until this finishes.");
    } else if (view.confirm) {
        expect("[A] Confirm");
        expect("[B] Cancel");
    } else if (!view.valid) {
        expect("[X] Check again");
        expect("[B] Exit");
    } else {
        expect("[A] Apply");
        expect("[X] Update profiles");
        expect("[Y] Toggle auto-check");
        expect("[B] Exit");
    }
    if (next != used) fail("unexpected field", fields[next].text, "");
}

int main(void)
{
    size_t frames = 0;
    for (size_t m = 0; m < COUNT(modes); ++m)
    for (size_t i = 0; i < COUNT(names); ++i)
    for (size_t j = 0; j < COUNT(cases); ++j)
    for (int automatic = 0; automatic <= 1; ++automatic) {
        int state = cases[j].state;
        view = (Screen){
            .width = modes[m][0], .height = modes[m][1],
            .active = state == CHECKING ? "Checking..." :
                      state == INVALID ? "Unknown" : names[(i + 2) % COUNT(names)],
            .choice = names[i], .hint = hints[i < 3 ? i : 3],
            .index = (int)i, .count = COUNT(names),
            .status = cases[j].status, .detail = cases[j].detail,
            .busy = state == BUSY || state == CHECKING,
            .failed = state == ERROR || state == INVALID,
            .confirm = state == CONFIRM, .automatic = automatic != 0,
            .valid = state != CHECKING && state != INVALID
        };
        check_frame();
        ++frames;
    }
    printf("PASS: %zu screen modes, %zu frames\n", COUNT(modes), frames);
    return 0;
}
