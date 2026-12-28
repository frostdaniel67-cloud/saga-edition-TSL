// What the player sees: the condition track, and when the second wind is ready. This part also
// asks the rules four times a second to bring everybody up to date. The talent menu is here, too.
#include "kjk.h"
#include "feats.h"
#include "points.h"
#include "words.h"
#include "talents.h"
#include "looks.h"

typedef struct { float x, y, nx, ny, depth; u32 flags; } ScreenPoint;
VIEW(read_frame_info) i32 read_frame_info(Frame *out);
VIEW(read_component_batch) i32 read_component_batch(i32 index, i32 start, void *out, i32 most);
VIEW(read_entity_by_id) i32 read_entity_by_id(u32 id, Entity *out);
VIEW(bus_set_bool) i32 bus_set_bool(const char *key, i32 len, i32 on);
VIEW(bus_set_str) i32 bus_set_str(const char *key, i32 len, const char *text, i32 n);
VIEW(bus_set_ratio) i32 bus_set_ratio(const char *key, i32 len, float now, float most);
VIEW(send_mod_input) i32 send_mod_input(i32 target, const char *id, i32 len, const void *bytes, i32 n);
VIEW(read_notices_batch) i32 read_notices_batch(i32 start, void *out, i32 most);
VIEW(bus_set_icon) i32 bus_set_icon(const char *key, i32 len, const char *icon, i32 n);
VIEW(bus_set_color) i32 bus_set_color(const char *key, i32 len, float r, float g, float b);
VIEW(bus_set_pos) i32 bus_set_pos(const char *key, i32 len, float x, float y, i32 on);
VIEW(project_world_to_screen) i32 project_world_to_screen(float x, float y, float z, ScreenPoint *out);
VIEW(read_reticle_point) i32 read_reticle_point(u32 id, float *out);
VIEW(has_los) i32 has_los(float ax, float ay, float az, float bx, float by, float bz);
typedef struct { u32 size, id, who, style, flags; float pos[3], color[4], pixels; u32 r[3]; } WorldMarker;
_Static_assert(sizeof(WorldMarker) == 64, "WorldMarker");
VIEW(set_world_marker) i32 set_world_marker(const WorldMarker *);
VIEW(emit_visual) i32 emit_visual(i32 row, i32 id, float x, float y, float z);
VIEW(emit_light_pulse) i32 emit_light_pulse(float x, float y, float z, float r, float g, float b, float strength, float radius, i32 ms);
VIEW(emit_entity_glow) i32 emit_entity_glow(u32 id, float r, float g, float b, float strength, i32 ms);
#define KEY(k) k, sizeof(k) - 1

enum { PAUSED = 1, TALKING = 2, UI_OPEN = 8, MINIGAME = 64, IN_COMBAT = 512 };
static u64 pulsed;
static u8 rows[8192] __attribute__((aligned(8)));
static const char *const STATE[6] = {"", "CONDITION -1", "CONDITION -2", "CONDITION -5", "CONDITION -10", "HELPLESS"};
static int length(const char *s) { int n = 0; while (s[n]) n++; return n; }

// ---------------------------------------------------------------- The talent menu
enum { SLOTS = 12 };
enum { B_LEARNED = 5, B_OPEN = 10, B_CLOSE, B_LEARN, B_STATS, B_TAB = 20, B_SLOT = 30, B_TREE = 50 };
static int open, stats_open, tab, tree, chosen;
static u64 said_at;
static Info info;

// "s7_on": the name of a value of one of the places in the list.
static char key_text[16];
static int key_of(char what, int n, const char *end)
{
    int k = 0;
    key_text[k++] = what;
    if (n >= 10) key_text[k++] = (char)('0' + n / 10);
    key_text[k++] = (char)('0' + n % 10);
    while (*end) key_text[k++] = *end++;
    return k;
}
static void say(const char *key, int len, const char *text) { bus_set_str(key, len, text, length(text)); }

// Puts words together, one after the other.
static char line[160];
static int line_end;
static void add(const char *s) { while (*s && line_end < 158) line[line_end++] = *s++; }
static void add_number(int n)
{
    if (n < 0) line[line_end++] = '-', n = -n;
    if (n >= 1000) line[line_end++] = (char)('0' + n / 1000 % 10);
    if (n >= 100) line[line_end++] = (char)('0' + n / 100 % 10);
    if (n >= 10) line[line_end++] = (char)('0' + n / 10 % 10);
    line[line_end++] = (char)('0' + n % 10);
}

static void add_signed(int n) { if (n >= 0) add("+"); add_number(n); }

static int knows(int f) { return f < 0 || (info.has[f >> 5] >> (f & 31) & 1); }

// The points, counted again when the rules tell something new.
static const char *const KIND_NAMES[KINDS] = {"JEDI", "SOLDIER", "SCOUT", "SCOUNDREL", "NOBLE", "TECH"};
static u8 left[KINDS], general, payable[TREES];
static void count_points(void)
{
    Points p = points_of(&info);
    Owned o;
    owned_by(&o, info.has);
    general = (u8)general_left(&p, &o);
    for (int k = 0; k < KINDS; k++) left[k] = p.slots[k] ? (u8)class_left(&p, &o, k) : 0;
    for (int i = 0; i < TREES; i++) payable[i] = (u8)can_pay(&p, &o, TREE_CLASSES[i]);
}
static void add_points(const char *name, int n) { if (line_end) add("   "); add(name); add(" "); add_number(n); }
static int tree_open(int t) { return t != 255 && TREE_CLASSES[t] & info.classes; }
static int open_to(int f) { return may_learn(&info, f) && payable[NEEDS[f].tree]; }
static int tree_now(void) { return TAB_TREES[tab][tree]; }

// The talent in a place of the list, or -1.
static int talent_at(int slot)
{
    for (int f = 0; f < FEATS; f++) if (NEEDS[f].tree == tree_now() && !slot--) return f;
    return -1;
}

enum { GOLD, GREEN, WHITE, GRAY, DIM };
static void paint(int n, int color)
{
    static const float RGB[5][3] = {{1.0f, 0.82f, 0.29f}, {0.2f, 0.85f, 0.7f}, {1.0f, 1.0f, 1.0f}, {0.35f, 0.4f, 0.4f}, {0.45f, 0.3f, 0.3f}};
    bus_set_color(key_text, n, RGB[color][0], RGB[color][1], RGB[color][2]);
}

static void draw_menu(void)
{
    line_end = 0;
    for (int k = 0; k < KINDS; k++) if (TAB_CLASS[tab] >> k & 1) add_points(KIND_NAMES[k], left[k]);
    if (general) add_points("OTHER", general);
    bus_set_str(KEY("points"), line, line_end);
    for (int i = 0; i < TABS; i++) paint(key_of('c', i, ""), i == tab ? GOLD : TAB_CLASS[i] & info.classes ? GREEN : GRAY);
    for (int i = 0; i < MOST_TREES; i++) {
        int t = TAB_TREES[tab][i], n = key_of('t', i, "_on");
        bus_set_bool(key_text, n, t != 255);
        if (t == 255) continue;
        n = key_of('t', i, ""), say(key_text, n, TREE_NAMES[t]);
        paint(key_of('t', i, "_c"), i == tree ? GOLD : tree_open(t) ? GREEN : GRAY);
    }
    for (int i = 0; i < SLOTS; i++) {
        int f = talent_at(i), n = key_of('s', i, "_on");
        bus_set_bool(key_text, n, f >= 0);
        if (f < 0) continue;
        n = key_of('s', i, ""), say(key_text, n, WORDS[f].name);
        n = key_of('s', i, "_i"), bus_set_icon(key_text, n, WORDS[f].icon, length(WORDS[f].icon));
        paint(key_of('s', i, "_c"), f == chosen ? GOLD : knows(f) ? WHITE : open_to(f) ? GREEN : DIM);
    }
    line_end = 0;
    const Words *w = chosen >= 0 ? &WORDS[chosen] : 0;
    if (w) {
        add(w->name);
        if (NEEDS[chosen].act != 255) add(" - ABILITY");
        if (knows(chosen)) add(" - LEARNED");
    }
    bus_set_str(KEY("name"), line, line_end);
    for (int i = 0; i < 5; i++) {
        int m = key_of('d', i, "");
        say(key_text, m, w ? w->line[i] : i ? "" : TAB_CLASS[tab] & info.classes ? "Choose a talent to read about it. A point of a class only buys talents of that class." : "You have no levels in this class, so you cannot learn its talents.");
    }
    // Why not: the points come last, because everything else has its own line already.
    if (chosen >= 0 && !knows(chosen) && (no_force(&info, chosen) || (may_learn(&info, chosen) && !open_to(chosen)))) {
        line_end = 0;
        if (no_force(&info, chosen)) add("A droid has no part in the Force.");
        else {
            int more = 0;
            add("Needs a talent point: ");
            for (int k = 0; k < KINDS; k++) if (TREE_CLASSES[NEEDS[chosen].tree] >> k & 1) { if (more++) add(" or "); add(KIND_NAMES[k]); }
        }
        int m = key_of('d', 4, "");
        bus_set_str(key_text, m, line, min(line_end, 126));
    }
    bus_set_bool(KEY("can"), chosen >= 0 && open_to(chosen));
}

// ---------------------------------------------------------------- The page of numbers
enum { LINES = 13, LISTED = MOST_EFFECTS };
static Stats stats;
static void put_line(int n) { int m = key_of('v', n, ""); bus_set_str(key_text, m, line, min(line_end, 126)); line_end = 0; }
static void add_time(int seconds)
{
    if (seconds >= 60) add_number(seconds / 60), add(seconds % 60 < 10 ? ":0" : ":"), add_number(seconds % 60);
    else add_number(seconds), add(" s");
}
static const char *const DOES[] = {"", "open", "stunned", "healing", "", "faster", "hard to hit", "better skills", "less damage", "extra attack", "draws fire", "", "", "marked", "", "", ""};
static void draw_stats(void)
{
    static const char *const STEP[6] = {"Normal", "-1", "-2", "-5", "-10", "Helpless"};
    const Stats *x = &stats;
    line_end = 0;
    add(STEP[min(x->step, 5)]);
    if (x->step) add("   (better in "), add_time(x->recover), add(")");
    put_line(0);
    add_number(x->threshold), put_line(1);
    add_number(x->defense), add("   (talents and level "), add_signed(x->ac), add(")"), put_line(2);
    for (int i = 0; i < 3; i++) {
        if (i == 1) add_signed(x->saves[i]);
        else add_number(10 + x->saves[i]), add("   (save "), add_signed(x->saves[i]), add(")");
        put_line(3 + i);
    }
    add_signed(x->bab), put_line(6);
    add_signed(x->attack), put_line(7);
    add_signed(x->damage), add("   (half your level "), add_signed(x->half), add(")"), put_line(8);
    add_signed(x->words), add("   (on a d20, against Will)"), put_line(9);
    if (x->wind) add("Ready in "), add_time(x->wind); else add("Ready");
    add("   (heals "), add_number(x->heal), add(")"), put_line(10);
    add_number(x->talents), put_line(11);
    for (int k = 0; k < KINDS; k++) if (info.slots[k]) add_points(KIND_NAMES[k], left[k]);
    if (general || !line_end) add_points("OTHER", general);
    put_line(12);
    for (int i = 0; i < LISTED; i++) {
        int n = key_of('x', i, "_on");
        bus_set_bool(key_text, n, i < x->count);
        if (i >= x->count) continue;
        const Effect *e = &x->effect[i];
        n = key_of('x', i, "_i"), bus_set_icon(key_text, n, WORDS[e->feat].icon, length(WORDS[e->feat].icon));
        add(WORDS[e->feat].name);
        add(": ");
        int start = line_end, act = e->feat < FEATS ? NEEDS[e->feat].act : 255;
        const struct { int n; const char *what; } PART[4] = {{e->ac, " Defense"}, {e->attack, " attack"}, {e->save, " saves"}, {e->damage, " damage"}};
        for (int k = 0; k < 4; k++) if (PART[k].n) { if (line_end > start) add(", "); add_signed(PART[k].n), add(PART[k].what); }
        if (act != 255 && DOES[ACT[act].special][0]) { if (line_end > start) add(", "); add(DOES[ACT[act].special]); }
        if (e->feat == F_CRIPPLING_STRIKE) add("half speed");
        if (e->feat == F_LINGERING_DEBILITATION) add("no recovery");
        if (e->feat == F_INSPIRE_ZEAL) add("hits push harder");
        if (e->seconds != ALWAYS) add("   "), add_time(e->seconds);
        n = key_of('x', i, ""), bus_set_str(key_text, n, line, min(line_end, 126)), line_end = 0;
    }
    bus_set_color(KEY("white"), 1, 1, 1);
    bus_set_bool(KEY("quiet"), !x->count);
}
static void show_stats(int on)
{
    stats_open = on;
    bus_set_bool(KEY("stats"), on);
    bus_set_bool(KEY("any"), on || open);
    if (on) return;
    bus_set_bool(KEY("quiet"), 0);
    for (int i = 0; i < LISTED; i++) { int n = key_of('x', i, "_on"); bus_set_bool(key_text, n, 0); }
}

// ---------------------------------------------------------------- What runs, and what just happened
static Live live;
static u64 live_at, glowed;
static Flash marks[4];  // talents that just worked on somebody, over the head for a moment
static u64 mark_at[4];
static int mark_next;
enum { OWN = 8, HEADS = 8, MARK_MS = 1600 };
#define PART(c) ((float)(c) / 255.0f)
static float pulse_of(u64 ms) { int at = (int)(ms % 800); return at < 400 ? (float)at / 400.0f : (float)(800 - at) / 400.0f; }

static void tint(int n, const Look *k) { bus_set_color(key_text, n, 0.35f + 0.65f * PART(k->red), 0.35f + 0.65f * PART(k->green), 0.35f + 0.65f * PART(k->blue)); }

// A flash of light and the game's own effect, on the one who did it and on the ones it reached.
static void burn(const Flash *x, u64 now)
{
    if (x->feat >= FEATS + X_ENDS) return;
    const Look *k = &LOOKS[x->feat];
    float r = PART(k->red), g = PART(k->green), b = PART(k->blue);
    Entity who;
    if (read_entity_by_id(x->who, &who) < 0) return;
    float px = who.pos[0], py = who.pos[1], pz = who.pos[2];
    int row = x->what == FLASH_USED ? k->user : x->what == FLASH_SAVED ? 4037 : k->target;
    if (row) emit_visual(row, (i32)x->who, px, py, pz);
    if (x->what == FLASH_USED) {
        emit_light_pulse(px, py, pz + 1.2f, r, g, b, 2.5f, 7.0f, 1000);
    } else {
        emit_light_pulse(px, py, pz + 1.3f, r, g, b, 2.0f, 5.0f, 800);
    }
    if (x->what == FLASH_PASSIVE || x->what == FLASH_SAVED) marks[mark_next] = *x, mark_at[mark_next] = now, mark_next = (mark_next + 1) % 4;
}

// The place on the screen above somebody's head, if the player's character can see him.
static int over_head(const Frame *f, u32 who, float up, ScreenPoint *p)
{
    float head[3];
    Entity me;
    if (read_reticle_point(who, head) < 0 || read_entity_by_id(f->own, &me) < 0) return 0;
    if (project_world_to_screen(head[0], head[1], head[2] + up, p) < 0 || !(p->flags & 1) || p->depth > 40 || p->nx < 0 || p->nx > 1) return 0;
    // A head above or below the screen: the icon stays at the edge.
    if (p->ny < 0.27f || p->ny > 0.85f) {
        float tall = p->ny != 0 ? p->y / p->ny : 0;
        if (tall < 100) return 0;
        p->y = tall * (p->ny < 0.27f ? 0.27f : 0.85f);
    }
    return who == f->own || has_los(me.pos[0], me.pos[1], me.pos[2] + 1.7f, head[0], head[1], head[2]) != 0;
}

// Icons at the bottom of the screen for what runs on the player, and over the heads of the others.
static void draw_live(const Frame *f)
{
    u64 now = f->view_ms;
    int age = now > live_at ? (int)((now - live_at) / 1000) : 0, own = 0, heads = 0, hide = f->flags & (TALKING | MINIGAME | UI_OPEN);
    float beat = pulse_of(now);
    struct { u32 who; int n, bad; } over[HEADS];
    int others = 0;
    for (u32 i = 0; i < live.count && !hide; i++) {
        const Runs *x = &live.runs[i];
        int seconds = x->seconds - age;
        if (x->feat >= FEATS + X_ENDS || seconds <= 0) continue;
        const Look *k = &LOOKS[x->feat];
        if (x->who == f->own) {
            if (own >= OWN) continue;
            int n = key_of('h', own, "_i");
            bus_set_icon(key_text, n, WORDS[x->feat].icon, length(WORDS[x->feat].icon));
            line_end = 0;
            if (x->feat != X_WIND) add_number(seconds);
            n = key_of('h', own, ""), bus_set_str(key_text, n, line, line_end);
            n = key_of('h', own, "_c");
            if (x->bad) bus_set_color(key_text, n, 1.0f, 0.35f, 0.25f); else tint(n, k);
            n = key_of('h', own++, "_on"), bus_set_bool(key_text, n, 1);
            continue;
        }
        // The first thing on somebody lights him up. Up to three icons stand over his head.
        int at = 0;
        while (at < others && over[at].who != x->who) at++;
        if (at == others) {
            if (others == HEADS) continue;
            over[others].who = x->who, over[others].bad = 0, over[others++].n = 0;
            if (now < glowed || now - glowed >= 400) emit_entity_glow(x->who, PART(k->red), PART(k->green), PART(k->blue), x->bad ? 1.6f : 0.8f, 600);
        }
        if (heads >= HEADS || over[at].n >= 3) continue;
        ScreenPoint p;
        if (!over_head(f, x->who, 0.45f, &p)) continue;
        // Red brackets around an enemy who is marked or weakened.
        Entity e;
        if (x->bad && !over[at].bad && read_entity_by_id(x->who, &e) >= 0) {
            WorldMarker m = {sizeof m, x->who, x->who, 2, 0, {e.pos[0], e.pos[1], e.pos[2] + 0.95f}, {1.0f, 0.2f + 0.4f * beat, 0.1f, 0.95f}, 0, {0, 0, 0}};
            m.pixels = 900.0f / (p.depth > 5 ? p.depth : 5);
            set_world_marker(&m);
            over[at].bad = 1;
        }
        float shift = (float)over[at].n * 40;
        int n = key_of('m', heads, "_i");
        bus_set_icon(key_text, n, WORDS[x->feat].icon, length(WORDS[x->feat].icon));
        n = key_of('m', heads, "_c");
        if (x->bad) bus_set_color(key_text, n, 1.0f, 0.25f + 0.45f * beat, 0.15f + 0.3f * beat); else tint(n, k);
        line_end = 0;
        n = key_of('m', heads, ""), bus_set_str(key_text, n, line, 0);
        n = key_of('m', heads, "_q"), bus_set_pos(key_text, n, 0, 0, 0);
        n = key_of('m', heads++, "_p"), bus_set_pos(key_text, n, p.x + shift, p.y - 6, 1);
        over[at].n++;
    }
    if (others && (now < glowed || now - glowed >= 400)) glowed = now;
    // The name of a talent that just worked, over the one it worked on.
    for (int i = 0; i < 4 && !hide; i++) {
        if (!mark_at[i] || now < mark_at[i] || now - mark_at[i] > MARK_MS || heads >= HEADS) { if (now < mark_at[i] || now - mark_at[i] > MARK_MS) mark_at[i] = 0; continue; }
        ScreenPoint p;
        if (!over_head(f, marks[i].who, 0.7f + 0.5f * (float)(now - mark_at[i]) / (float)MARK_MS, &p)) continue;
        const Words *w = &WORDS[marks[i].feat];
        int n = key_of('m', heads, "_i");
        bus_set_icon(key_text, n, w->icon, length(w->icon));
        n = key_of('m', heads, "_c"), tint(n, &LOOKS[marks[i].feat]);
        line_end = 0;
        add(w->name);
        if (marks[i].what == FLASH_SAVED) add(": resisted");
        n = key_of('m', heads, ""), bus_set_str(key_text, n, line, line_end);
        n = key_of('m', heads, "_q"), bus_set_pos(key_text, n, p.x, p.y + 4, 1);
        n = key_of('m', heads++, "_p"), bus_set_pos(key_text, n, p.x, p.y - 22, 1);
    }
    static int own_was, heads_was;
    for (int i = own; i < own_was; i++) { int n = key_of('h', i, "_on"); bus_set_bool(key_text, n, 0); }
    for (int i = heads; i < heads_was; i++) {
        int n = key_of('m', i, "_p");
        bus_set_pos(key_text, n, 0, 0, 0);
        n = key_of('m', i, "_q"), bus_set_pos(key_text, n, 0, 0, 0);
    }
    own_was = own, heads_was = heads;
}

// What happened with an ability, for a few seconds in the middle of the screen.
static void tell(const Said *s, u64 now)
{
    line_end = 0;
    if (s->feat >= FEATS + X_ENDS || !WORDS[s->feat].name) return;
    add(WORDS[s->feat].name);
    bus_set_icon(KEY("said_i"), WORDS[s->feat].icon, length(WORDS[s->feat].icon));
    if (s->what == SAY_NOT_READY) add(": ready in "), add_time(s->seconds);
    if (s->what == SAY_HEALTHY) add(s->seconds ? ": you are not hurt" : ": not hurt enough");
    if (s->what == SAY_FAILED) add(": no effect");
    if (s->what == SAY_NOBODY) add(": nobody to use it on");
    bus_set_str(KEY("said"), line, line_end);
    bus_set_bool(KEY("said_on"), 1);
    said_at = now;
}

static void show_menu(int on)
{
    open = on;
    bus_set_bool(KEY("open"), on);
    bus_set_bool(KEY("any"), on || stats_open);
    if (on) return;
    bus_set_bool(KEY("can"), 0);
    for (int i = 0; i < SLOTS; i++) { int n = key_of('s', i, "_on"); bus_set_bool(key_text, n, 0); }
    for (int i = 0; i < MOST_TREES; i++) { int n = key_of('t', i, "_on"); bus_set_bool(key_text, n, 0); }
}

static void run_menu(const Frame *f)
{
    static u8 told[2048] __attribute__((aligned(8)));
    int count = read_notices_batch(0, told, sizeof told);
    const u8 *at = told;
    for (int i = 0; i < count && at + sizeof(NoticeHeader) <= told + sizeof told; i++) {
        const NoticeHeader *h = (const NoticeHeader *)at;
        if (h->tag == 1 && h->len == sizeof info) {
            memcpy(&info, at + sizeof *h, sizeof info);
            count_points();
            int b = info.button;
            if (b == B_OPEN) {
                chosen = -1;
                if (!(TAB_CLASS[tab] & info.classes)) for (tab = 0, tree = 0; tab < TABS - 1 && !(TAB_CLASS[tab] & info.classes); tab++) {}
                show_menu(1);
            }
            if (b == B_STATS) show_stats(1), draw_stats();
            if (b == B_CLOSE) show_menu(0), show_stats(0);
            if (b >= B_TAB && b < B_TAB + TABS) tab = b - B_TAB, tree = 0, chosen = -1;
            if (b >= B_TREE && b < B_TREE + MOST_TREES && TAB_TREES[tab][b - B_TREE] != 255) tree = b - B_TREE, chosen = -1;
            if (b >= B_SLOT && b < B_SLOT + SLOTS) chosen = talent_at(b - B_SLOT);
            if (b == B_LEARN && chosen >= 0 && open_to(chosen)) {
                u8 which = (u8)chosen;
                send_mod_input(0, KEY("learn"), &which, 1);
            }
        }
        if (h->tag == 2 && h->len == sizeof(Said)) tell((const Said *)(at + sizeof *h), f->view_ms);
        if (h->tag == 3 && h->len <= sizeof live) memset(&live, 0, sizeof live), memcpy(&live, at + sizeof *h, h->len), live_at = f->view_ms;
        if (h->tag == 4 && h->len <= sizeof(Flashes)) {
            Flashes x;
            memset(&x, 0, sizeof x);
            memcpy(&x, at + sizeof *h, h->len);
            for (u32 k = 0; k < x.count && k < MOST_FLASHES; k++) burn(&x.flash[k], f->view_ms);
        }
        if (h->tag == 5 && h->len == sizeof stats) memcpy(&stats, at + sizeof *h, sizeof stats);
        at += sizeof *h + ((h->len + 3) & ~3);
    }
    if (said_at && (f->view_ms < said_at || f->view_ms - said_at > 2500)) said_at = 0, bus_set_bool(KEY("said_on"), 0);
    if (open && !(f->flags & UI_OPEN)) show_menu(0);
    if (stats_open && !(f->flags & UI_OPEN)) show_stats(0);
    draw_live(f);
    if (open) draw_menu();
}

EXPORT(kjk_view_init) void kjk_view_init(void) { pulsed = 0, open = 0, stats_open = 0, live.count = 0, live_at = 0, glowed = 0, tab = 0, tree = 0, said_at = 0, chosen = -1; }

EXPORT(kjk_view_frame) void kjk_view_frame(void)
{
    Frame f;
    if (read_frame_info(&f) < 0) return;
    if (!(f.flags & (PAUSED | TALKING | MINIGAME)) && (f.view_ms < pulsed || f.view_ms - pulsed >= 250)) {
        send_mod_input(0, KEY("saga_pulse"), "", 0);
        pulsed = f.view_ms;
    }
    int own = 0, target = 0, ready = 0, surge = 0, talent = 0;
    for (int start = 0, count; (count = read_component_batch(0, start, rows, sizeof rows)) > 0; start += count) {
        const u8 *at = rows;
        for (int i = 0; i < count && at + 8 + sizeof(Saga) <= rows + sizeof rows; i++) {
            u32 id = *(const u32 *)at;
            u16 len = *(const u16 *)(at + 4);
            const Saga *s = (const Saga *)(at + 8);
            if (len == sizeof(Saga)) {
                if (id == f.own) own = min(s->step, 5), ready = (i32)((u32)f.view_ms - s->wind_at) >= 0, surge = s->flags & SG_SURGE, talent = s->flags & SG_TALENT;
                else if (id == f.target) target = min(s->step, 5);
            }
            at += 8 + ((len + 3) & ~3);
        }
    }
    bus_set_bool(KEY("own_on"), own > 0);
    bus_set_str(KEY("own"), STATE[own], length(STATE[own]));
    bus_set_ratio(KEY("own_bar"), (float)(5 - own), 5.0f);
    bus_set_bool(KEY("target_on"), target > 0);
    bus_set_str(KEY("target"), STATE[target], length(STATE[target]));
    // The second wind only helps at half of the vitality or less, unless the player has Vitality Surge.
    Entity e;
    int low = read_entity_by_id(f.own, &e) >= 0 && e.hp > 0 && (surge ? e.hp < e.max_hp : e.hp * 2 <= e.max_hp);
    bus_set_bool(KEY("wind_on"), ready && low);
    run_menu(&f);
    say(KEY("button"), talent ? "TALENTS +" : "TALENTS");
    bus_set_bool(KEY("new"), talent && !open && !(f.flags & IN_COMBAT));
}

EXPORT(kjk_view_abi_version) i32 kjk_view_abi_version(void) { return 4; }
