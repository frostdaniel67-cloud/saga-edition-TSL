// The rules of Saga Edition for KOTOR: the damage threshold, the condition track, the
// defenses, half the level as extra damage, the second wind, and the talents and feats.
#include "kjk.h"
#include "talents.h"
#include "points.h"

SIM(list_active_combatants) i32 list_active_combatants(Combatant *out, i32 most);
SIM(read_actor_summary) i32 read_actor_summary(u32 id, Actor *out);
SIM(read_combat_sheet) i32 read_combat_sheet(u32 id, Sheet *out);
SIM(read_component) i32 read_component(u32 id, i32 index, void *out, i32 most);
SIM(write_component) i32 write_component(u32 id, i32 index, const void *bytes, i32 len);
SIM(read_mod_setting) i32 read_mod_setting(const char *key, i32 len, void *out, i32 most);
SIM(has_feat) i32 has_feat(u32 id, i32 row);
SIM(has_power) i32 has_power(u32 id, i32 row);
SIM(rng_next_u32) i32 rng_next_u32(void);
SIM(emit_sim_cmd) i32 emit_sim_cmd(const void *cmd, i32 len);

enum { TAG_PULSE = 1, TAG_BEAT = 2, TAG_CLASS = 3, TAG_LEARN = 5, TAG_BUTTONS = 10, TAG_STATS = 13, TAG_WHO = 66 };
enum { SIDE_PARTY = 1, SIDE_HOSTILE = 2, SIDE_ALIVE = 8, SIDE_DOWNED = 16, SIDE_FIGHTS = 32, SIDE_PLAYER = 64 };
enum { ROUND_SPELL = 65534, ROUND_MOD = 13, MOD_STUN = 2, MOD_KNOCKDOWN = 4, CAST_POWER = 3, CAST_AT = 1, CAST_FREE = 2, NOTICE = 17, SET_TARGET = 10, BLOW = 1, EXCHANGE = 2, LEAP = 7 };

// ---------------------------------------------------------------- The numbers of the rules
// The penalty of each step of the condition track to attacks, defenses and skills.
static const u8 PENALTY[6] = {0, 1, 2, 5, 10, 10};
// The bonus of each class to Reflex Defense and Fortitude Defense, by the rows of classes.2da:
// soldier, scout, scoundrel, guardian, consular, sentinel, combat droid, expert droid, minion,
// technician, bounty hunter, weapon master, Jedi master, watchman, marauder, Sith lord, assassin,
// and the noble.
static const u8 REFLEX[18] = {1, 2, 2, 1, 1, 1, 1, 1, 0, 1, 1, 2, 2, 2, 2, 2, 4, 1};
static const u8 FORTITUDE[18] = {2, 1, 0, 1, 1, 1, 2, 0, 0, 0, 2, 2, 2, 2, 4, 2, 2, 0};
enum { SOLDIER = 0, SCOUT = 1, SCOUNDREL = 2, MINION = 8, TECHNICIAN = 9, WEAPON_MASTER = 11, NOBLE = 17, CLASSES };

// The rows of feat.2da, spells.2da and classes.2da that kjk gave the rows of this mod. They
// follow the names in `rows` of mod.toml.
static u16 row[ROWS];

EXPORT(init_post_load) void init_post_load(void)
{
    u32 count;
    memcpy(&count, io, 4);
    for (u32 i = 0; i < ROWS; i++) {
        double v = -1;
        if (i < count) memcpy(&v, io + 8 + i * 8, 8);
        row[i] = v >= 0 && v < 65535 ? (u16)v : 65535;
    }
}

// The class of a row. Somebody who came back to a class has a row of its own for that. Those
// rows follow the noble in the order of records/classes.rec.toml.
static int class_of(int k)
{
#ifdef K1
    // KOTOR I has nine classes, and the technician is one of the new ones too.
    static const u8 NEW[18] = {NOBLE, TECHNICIAN, SOLDIER, SCOUT, SCOUNDREL, NOBLE, TECHNICIAN, SOLDIER, SCOUT, SCOUNDREL, NOBLE, TECHNICIAN, 3, 4, 5, 3, 4, 5};
    if (k < 9) return k;
    int at = k - row[ROW_NOBLE];
    return at >= 0 && at < 18 ? NEW[at] : CLASSES;
#endif
    static const u8 AGAIN[17] = {NOBLE, SOLDIER, SCOUT, SCOUNDREL, NOBLE, TECHNICIAN, SOLDIER, SCOUT, SCOUNDREL, NOBLE, TECHNICIAN, 3, 4, 5, 3, 4, 5};
    if (k < 17) return k;
    int n = k - row[ROW_NOBLE];
    return n >= 0 && n < 17 ? AGAIN[n] : CLASSES;
}

// Every set of changes ends at a moment with these last three digits (ms).
enum { CHANGES_S = 5, MARK_MS = 777 };
enum { ATTACK_MS = 250, FLOOR_MS = 4000, AIM_MS = 2000, NEXT_AIM_MS = 6000, MOST_STEPS = 3 };
enum { FISTS = 1, SABER = 4, BLASTER = 5 };
enum { MOST_NEAR = 192, MOST_OTHERS = 24 };  // the characters that a call can see, and the enemies that it looks at

static int setting(const char *key, int len, int otherwise)
{
    u8 raw[64];
    Setting s;
    if (read_mod_setting(key, len, raw, sizeof raw) < 8) return otherwise;
    memcpy(&s, raw, sizeof s);
    return s.value;
}
#define SETTING(key, otherwise) setting(key, sizeof(key) - 1, otherwise)

// Whether the moment `at` has passed. The times wrap around after 49 days.
static int passed(u32 now, u32 at) { return (i32)(now - at) >= 0; }

static int differs(const void *a, const void *b, int bytes)
{
    const u32 *x = a, *y = b;
    for (int i = 0; i < bytes / 4; i++) if (x[i] != y[i]) return 1;
    return 0;
}

typedef struct { int track, defenses, half, recover, wind, wind_companions, enemies, companions, window; } Options;

static int bit(const u32 *set, int f) { return f < 0 || (set[f >> 5] >> (f & 31) & 1); }
static int has(const Talents *t, int feat) { return t->has[feat >> 5] >> (feat & 31) & 1; }
static void put(u32 *set, int f) { set[f >> 5] |= 1u << (f & 31); }

// What the party knows about itself: the talents of others that help or that frighten enemies.
typedef struct {
    int damage, zeal, down, attack_of_others, damage_of_others, ac_of_others, cover;
    u32 cover_by, team_by, fame_by;
    int fears;
    struct { float at[3]; int level, much; } fear[4];
} Party;

// ---------------------------------------------------------------- Who can learn what
enum { IS_JEDI = 1, IS_SOLDIER = 2, IS_SCOUT = 4, IS_SCOUNDREL = 8, IS_NOBLE = 16, IS_TECHNICIAN = 32 };
static int kind_of(int class)
{
    static const u8 KIND[CLASSES] = {IS_SOLDIER, IS_SCOUT, IS_SCOUNDREL, 1, 1, 1, IS_SOLDIER, IS_TECHNICIAN, 0, IS_TECHNICIAN, IS_SOLDIER, 1, 1, 1, 1, 1, 1, IS_NOBLE};
    return class < CLASSES ? KIND[class] : 0;
}

// The rows of this mod in feat.2da and spells.2da, counted from the first one. The rules and the
// scripts of kjk use the same numbers in KOTOR II. In KOTOR I they do not: the numbers below `edge`
// are kept for the rows of KOTOR II there, so the rules see such a row after all the others. A
// script sees all of them one after the other, and then the rows that KOTOR II lends.
typedef struct { u16 first, last, rows, edge; } Block;
static Block block(int powers) { return powers ? (Block){row[ROW_MENU], row[ROW_LAST_POWER], MOD_POWERS, 282} : (Block){row[ROW_FEATS], row[ROW_LAST_FEAT], MOD_FEATS, 245}; }
static int moved(Block b) { return b.last - b.first == b.rows - 1 ? 0 : b.edge + b.rows - 1 - b.last; }  // how many of them the rules see at the end
static int rule_row(int powers, int k)
{
    Block b = block(powers);
    int m = moved(b);
    return !m || k < m ? b.first + k : b.edge + k - m;
}
static int script_row(int powers, int k)
{
    Block b = block(powers);
    int m = moved(b);
    return m ? b.edge - m + k : b.first + k;
}
static int place_of(int power)  // the place of a power of this mod, or -1
{
    Block b = block(1);
    int m = moved(b), at = power >= b.first ? power - b.first : m && power >= b.edge ? power - b.edge + m : -1;
    return at < b.rows && (!m || power < b.first || at < m) ? at : -1;
}
enum { ACT_AT = ROW_ACTS - ROW_MENU, WAS_AT = FIRST_NEW, TALENTS_AT = FIRST_NEW + 5 };  // the places of the first ability, class and new talent

// The row of something that a character can know, for the rules and for a script.
static int row_of(int f)
{
    const Need *n = &NEEDS[f];
    if (n->kept == 0) return rule_row(0, n->row < FIRST_NEW ? n->row : TALENTS_AT + n->row - FIRST_NEW);
    return n->kept == 1 ? rule_row(1, ACT_AT + n->row) : n->row;
}
static int script_of(int f)
{
    const Need *n = &NEEDS[f];
    if (n->kept == 0) return script_row(0, n->row < FIRST_NEW ? n->row : TALENTS_AT + n->row - FIRST_NEW);
    if (n->kept == 1) return script_row(1, ACT_AT + n->row);
#ifdef K1
    static const u8 LENT[] = {K1_LENT_FEATS}, LENT2[] = {K1_LENT_POWERS};
    int powers = n->kept == 3;
    const u8 *from = powers ? LENT2 : LENT;
    int count = powers ? sizeof LENT2 : sizeof LENT;
    for (int i = 0; i < count; i++) if (from[i] == n->row) return script_row(powers, powers ? MOD_POWERS : MOD_FEATS) + i;
#endif
    return n->row;
}
static int in_spells(int f) { return NEEDS[f].kept & 1; }

// The classes and the talent points. A class gives a point at its first level and at every second
// level after that, and it only buys talents of that class. The sheet
// only shows the first three classes. The levels in all the others give points for any class of
// the character, and a feat remembers which classes those are.
static void talents_of(u32 id, const Sheet *sheet, const u32 *known, Info *out)
{
    static const u8 WAS[5] = {IS_SOLDIER, IS_SCOUT, IS_SCOUNDREL, IS_NOBLE, IS_TECHNICIAN};
    int rest = sheet->level;
    memset(out, 0, sizeof *out);
    for (int i = 0; i < 3; i++) {
        int levels = sheet->levels[i], kind = levels ? kind_of(class_of(sheet->classes[i])) : 0;
        rest -= levels;
        out->classes |= (u8)kind;
        for (int k = 0; k < KINDS; k++) if (kind >> k & 1) out->slots[k] = (u8)(out->slots[k] + (levels + 1) / 2);
    }
    int general = rest > 0 ? (rest + 1) / 2 : 0;
    if (!out->classes) general = 0;
    if (row[ROW_WAS] != 65535)
        for (int i = 0; i < 5; i++) if (has_feat(id, rule_row(0, WAS_AT + i)) == 1) out->classes |= WAS[i];
    for (int i = 0; i < KNOWN32; i++) out->has[i] = known[i];
    out->general = (u8)min(general, 100), out->level = sheet->level, out->bab = (u8)min(sheet->bab, 255), out->droid = sheet->race == 5;
    memcpy(out->score, sheet->abilities, 6);

    // Feats: any feat at the first level of the character and at every third, and one from the list
    // of the class at every second level of a class.
    int feats = 1 + sheet->level / 3 + (rest > 0 ? rest / 2 : 0);
    for (int i = 0; i < 3; i++) {
        int class = sheet->levels[i] ? class_of(sheet->classes[i]) : CLASSES, kind = kind_of(class);
        for (int k = 0; k < KINDS; k++) if (kind >> k & 1) out->bonus[k] = (u8)(out->bonus[k] + sheet->levels[i] / 2);
        for (u32 g = 0; g < sizeof GIVEN / sizeof *GIVEN; g++)
            if (GIVEN[g].class == class && GIVEN[g].level <= sheet->levels[i]) out->given[(GIVEN[g].feat - FIRST_FEAT) >> 5] |= 1u << ((GIVEN[g].feat - FIRST_FEAT) & 31);
    }
    // Force powers: each Force Training gives one, and one more for each point of the Wisdom modifier.
    int powers = 0;
    for (int f = F_FT1; f <= F_FT6; f++) if (bit(known, f)) powers += 1 + max(sheet->mods[4], 0);
    // What the character had before this mod counted.
    if (row[ROW_ACTS] != 65535)
        for (int i = 0; i < 11; i++)
            if (has_power(id, rule_row(1, ACT_AT + NUMBERS + i)) == 1) { if (i < 5) feats += 1 << i; else powers += 1 << (i - 5); }
    if (row[ROW_ACTS] != 65535) while (out->marks < 8 && has_power(id, rule_row(1, ACT_AT + NUMBERS + 12 + out->marks)) == 1) out->marks++;
    out->feats = (u8)min(feats, 200), out->powers = (u8)min(powers, 200);
}
// The first time: feats and powers that the character already has beyond what its level gives cost
// nothing. They are kept as the bits of two numbers.
static void start_script(u32 who, u32 target, int power, float x, float y, float z);
static int marks_with(const Info *who, int f)
{
    if (!is_feat(f) || !NEEDS[f].bonus || who->marks >= 8) return who->marks;
    FeatsLeft left = feats_left(who);
    return who->marks + !bonus_pays(&left, f);
}
static int count_first(u32 id, const Info *who)
{
    if (row[ROW_ACTS] == 65535 || has_power(id, rule_row(1, ACT_AT + NUMBERS + 11)) != 0) return 0;
    Points p = feats_of(who);
    Owned o;
    owned_by(&o, who, 1);
    int used = general_used(&p, &o), all = 0, feats = min(max(used - p.general, 0), 31), powers = -who->powers;
    for (int i = 0; i < o.kinds; i++) all += o.count[i];
    int marks = min(max(listed(who) - (all - used), 0), 8);
    for (int f = 0; f < ENTRIES; f++) if (is_power(f) && knows_of(who, f)) powers++;
    powers = min(max(powers, 0), 63);
    start_script(id, NO_ID, ROW_DO, 7 /* DO_COUNT */, (float)script_row(1, ACT_AT + NUMBERS), (float)(feats | powers << 5 | 1 << 11 | ((1 << marks) - 1) << 12));
    return 1;
}

static void known_feats(u32 id, u32 *into)
{
    for (int i = 0; i < KNOWN32; i++) into[i] = 0;
    if (row[ROW_FEATS] == 65535 || row[ROW_LAST_FEAT] == 65535 || row[ROW_MENU] == 65535 || row[ROW_LAST_POWER] == 65535) return;
    for (int f = 0; f < ENTRIES; f++) if ((in_spells(f) ? has_power(id, row_of(f)) : has_feat(id, row_of(f))) == 1) put(into, f);
}

// ---------------------------------------------------------------- Scripts
// Starts a script of this mod: a power that costs nothing, at a place that carries numbers.
enum { DO_SPEED = 1, DO_HIDE, DO_SKILLS, DO_SLOW, DO_HURT, DO_DARK, DO_COUNT, DO_HURT_ALL, DO_ROOT, DO_NAME };
static void start_script(u32 who, u32 target, int power, float x, float y, float z)
{
    CastPower p;
    if (row[power] == 65535) return;
    memset(&p, 0, sizeof p);
    p.kind = CAST_POWER, p.flags = CAST_FREE | CAST_AT;
    p.caster = who, p.target = target, p.spell = row[power];
    p.at[0] = x, p.at[1] = y, p.at[2] = z;
    emit_sim_cmd(&p, sizeof p);
}

static float square(float a) { return a * a; }
static float apart(const float *a, const float *b) { return square(a[0] - b[0]) + square(a[1] - b[1]) + square(a[2] - b[2]); }
// The sine, well enough to tell what is in front.
static float sin_of(float x)
{
    while (x > 3.14159265f) x -= 6.2831853f;
    while (x < -3.14159265f) x += 6.2831853f;
    float y = 1.27323954f * x - 0.405284735f * x * (x < 0 ? -x : x);
    return 0.225f * (y * (y < 0 ? -y : y) - y) + y;
}
static float cos_of(float x) { return sin_of(x + 1.5707963f); }
static int near(const float *a, const float *b, float meters) { return apart(a, b) <= square(meters); }

// Every second strong enemy has a talent of its class.
static void enemy_talents(Talents *t, int class, int level)
{
    int f = -1;
    if (class == SOLDIER && level >= 8) f = F_DEVASTATING_ATTACK;
    if (class == SCOUT && level >= 8) f = F_DEBILITATING_SHOT;
    if (class == SCOUNDREL && level >= 6) f = F_DASTARDLY_STRIKE;
    if (((class >= 3 && class <= 5) || (class >= WEAPON_MASTER && class < NOBLE)) && level >= 8) f = F_SEVERING_STRIKE;
    if (f >= 0) put(t->has, f);
    if (class == SOLDIER && level >= 12) put(t->has, F_STUNNING_STRIKE);
}

static int half_max(const Actor *a) { return a->hp * 2 <= a->max_hp; }

static int catch_wind(Saga *s, const Talents *t, const Actor *a, const Sheet *sheet, u32 now, int minutes)
{
    if (!(half_max(a) || (has(t, F_VITALITY_SURGE) && a->hp < a->max_hp)) || a->hp <= 0 || !passed(now, s->wind_at)) return 0;
    int points = max(a->max_hp / 100 / 4, sheet->abilities[2]);
    points += points * (50 * has(t, F_FORCE_RECOVERY) + 25 * has(t, F_FAST_SURGE) + 50 * has(t, F_IMPETUOUS_MOVE)) / 100;
    s->heal = (u16)min(points * 10, 60000);
    s->wind_at = now + (u32)minutes * 60000 / (u32)(1 + has(t, F_EXTRA_SECOND_WIND) + has(t, F_TOUGH_AS_NAILS) + has(t, F_UNSTOPPABLE_COMBATANT));
    if (has(t, F_RECOVERING_SURGE) && s->step) s->step--;
    return 1;
}

// ---------------------------------------------------------------- What the player gets to see
static u32 seat_of;
static struct { Notice n; Flashes f; } flashes;
static struct { Notice n; Live l; } live;
static void send(Notice *n, int tag, int len)
{
    n->kind = NOTICE, n->seat = (u8)seat_of, n->tag = (u16)tag, n->len = (u16)len;
    emit_sim_cmd(n, (int)sizeof *n + len);
}
// Something happened to somebody: a talent did it, or one of X_*.
static void flash(u32 who, u32 by, int feat, int what)
{
    for (u32 i = 0; i < flashes.f.count; i++) if (flashes.f.flash[i].who == who && flashes.f.flash[i].feat == feat) return;
    if (flashes.f.count >= MOST_FLASHES) return;
    Flash x = {who, by, (u16)feat, (u8)what, 0};
    flashes.f.flash[flashes.f.count++] = x;
}
// The same in the middle of a hit, where nobody can be told. The next pulse does it.
static void flare(Talents *t, int feat)
{
    for (int i = 0; i < FLARES; i++) {
        if (t->flare[i] == feat + 1) return;
        if (!t->flare[i]) { t->flare[i] = (u16)(feat + 1); return; }
    }
}

// ---------------------------------------------------------------- Changes that end after some time
static void add_buff(Talents *t, int act, u32 now, int seconds, int ac, int attack, int save, int damage)
{
    int slot = -1;
    for (int i = 0; i < BUFFS; i++) if (t->buff_of[i] == act + 1) slot = i;
    for (int i = 0; i < BUFFS && slot < 0; i++) if (!t->buff_of[i]) slot = i;
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < BUFFS; i++) if (!passed(t->buff[i].until, t->buff[slot].until)) slot = i;
    }
    Buff b = {now + (u32)seconds * 1000, (i8)ac, (i8)attack, (i8)save, (i8)damage};
    t->buff[slot] = b;
    t->buff_of[slot] = (u8)(act + 1);
}
enum { BY_FAVOR = 200, BY_SHIEN, BY_DJEM_SO, BY_WARRIOR, BY_FEAR, BY_SLOW, BY_HOLD, BY_COVER, BY_SURGE };
static int feat_of(int buff_of)
{
    static const u16 OTHERS[9] = {F_FORTUNES_FAVOR, F_SHIEN, F_DJEM_SO, F_STELLAR_WARRIOR, F_WEAKEN_RESOLVE, F_CRIPPLING_STRIKE, F_LINGERING_DEBILITATION, F_FORTIFYING_RECOVERY, F_AGGRESSIVE_SURGE};
    return buff_of > BY_FAVOR ? OTHERS[buff_of - 1 - BY_FAVOR] : ACT[buff_of - 1].feat;
}
static int seconds_to(u32 now, u32 until) { return passed(now, until) ? 0 : min((int)((until - now + 999) / 1000), 254); }

// Whether something that runs hurts the one who has it.
static int is_bad(const Buff *b, int feat, int act)
{
    if (b->ac + b->attack + b->save + b->damage < 0) return 1;
    if (act < ACTS) return ACT[act].kind == K_ENEMY || (ACT[act].kind == K_ENEMIES && ACT[act].special != S_DRAW);
    return feat == F_CRIPPLING_STRIKE || feat == F_LINGERING_DEBILITATION || feat == F_WEAKEN_RESOLVE;
}
static void show(u32 who, int feat, int seconds, int bad)
{
    if (live.l.count >= MOST_RUNS || !seconds) return;
    Runs x = {who, (u16)feat, (u8)seconds, (u8)bad};
    live.l.runs[live.l.count++] = x;
}
static void show_all(u32 who, const Talents *t, const Saga *s, u32 now)
{
    for (int i = 0; i < BUFFS; i++)
        if (t->buff_of[i]) show(who, feat_of(t->buff_of[i]), seconds_to(now, t->buff[i].until), is_bad(&t->buff[i], feat_of(t->buff_of[i]), t->buff_of[i] - 1));
    show(who, X_OPEN, seconds_to(now, t->open_until), 1);
    if (s->heal > 50) show(who, X_WIND, 1, 0);
}

// ---------------------------------------------------------------- Abilities
// How many seconds an ability still needs, 0 when it is ready.
static int waits(const Talents *t, int act, u32 now)
{
    for (int i = 0; i < WAITS; i++)
        if (t->wait[i] >> 24 == (u32)act + 1) return max((int)(t->wait[i] & 0xFFFFFF) - (int)(now / 1000), 0);
    return 0;
}
static void set_wait(Talents *t, int act, u32 now, int seconds)
{
    int slot = 0;
    for (int i = 0; i < WAITS; i++) {
        if (t->wait[i] >> 24 == (u32)act + 1) { slot = i; break; }
        if ((t->wait[i] & 0xFFFFFF) < (t->wait[slot] & 0xFFFFFF)) slot = i;
    }
    t->wait[slot] = (u32)(act + 1) << 24 | ((now / 1000 + (u32)seconds) & 0xFFFFFF);
}

static void say_feat(u32 who, const Combatant *all, int count, int feat, int what, int seconds)
{
    struct { Notice n; Said said; } tell;
    for (int i = 0; i < count; i++) if (all[i].id == who && !(all[i].side & SIDE_PLAYER)) return;
    memset(&tell, 0, sizeof tell);
    tell.n.kind = NOTICE, tell.n.seat = (u8)seat_of, tell.n.tag = 2, tell.n.len = sizeof(Said);
    tell.said.feat = (u16)feat, tell.said.what = (u16)what, tell.said.seconds = (u16)min(seconds, 60000);
    emit_sim_cmd(&tell, sizeof tell);
}
static void say(u32 who, const Combatant *all, int count, int act, int what, int seconds) { say_feat(who, all, count, ACT[act].feat, what, seconds); }

typedef struct { u32 id; const Act *act; int n, level, seconds, more, heals; } Use;

// What an ability does to one character.
static void give(const Use *u, u32 id, u32 now)
{
    Saga s;
    Talents t;
    const Act *k = u->act;
    if (read_component(id, 0, &s, sizeof s) != sizeof s || read_component(id, 1, &t, sizeof t) != sizeof t) return;
    int steps = k->steps;
    if (steps > 0 && s.step) s.step = (u8)max(s.step - steps, 0), s.flags &= ~SG_FLOORED;
    if (steps < 0) {
        if (k->feat == F_ADEPT_NEGOTIATOR) steps -= u->more;
        s.step = (u8)min(s.step - steps, 5), t.moved = now, s.flags |= SG_HIT;
    }
    int ac = k->ac;
    if (k->feat == F_SHIFT_DEFENSE_1) ac += u->more;
    int attack = k->feat == F_HYPERDRIVEN ? min(u->level / 2, 10) : k->attack;
    // Everything that lasts has a place here, so that the player can see it.
    if (u->seconds) add_buff(&t, u->n, now, u->seconds, ac, attack, k->save, k->damage);
    flash(id, u->id, k->feat, FLASH_ON);
    u32 until = now + (u32)u->seconds * 1000;
    switch (k->special) {
    case S_OPEN: if (!has(&t, F_UNCANNY_DODGE_1)) t.open_until = until; break;
    case S_STUN: t.stun_until = until; break;
    case S_HEAL: s.heal = (u16)min(s.heal + (k->value ? k->value + u->level : u->level / 2) * 10 + u->heals * 10, 60000); break;
    case S_FORCE: s.fp = (i16)min(s.fp + k->value * 10, 30000); break;
    case S_SPEED: start_script(id, NO_ID, ROW_DO, DO_SPEED, k->value, (float)u->seconds); break;
    case S_CONCEAL: start_script(id, NO_ID, ROW_DO, DO_HIDE, k->value, (float)u->seconds); break;
    case S_SKILLS: start_script(id, NO_ID, ROW_DO, DO_SKILLS, k->value, (float)u->seconds); break;
    case S_SOAK: t.soak_until = until, t.soak = k->value; break;
    case S_FELL: t.bits |= TL_FELL; break;
    case S_SLOW: start_script(id, NO_ID, ROW_DO, DO_SLOW, k->value, (float)u->seconds); break;
    case S_ATTACKS: t.extra_until = until; break;
    case S_MARK: t.mark = (u8)max(passed(now, t.mark_until) ? 0 : t.mark, k->value), t.mark_until = until; break;
    case S_CALM: for (int i = 0; i < BUFFS; i++) if (t.buff[i].ac + t.buff[i].attack + t.buff[i].save + t.buff[i].damage < 0) t.buff_of[i] = 0; break;
    case S_DRAW: {
        struct { u16 kind, flags; u32 actor, target; } aim = {SET_TARGET, 0, id, u->id};
        emit_sim_cmd(&aim, sizeof aim);
        break;
    }
    }
    if (k->feat == F_POWER_DARK_SIDE) start_script(id, NO_ID, ROW_DO, DO_DARK, 1, 0);
    write_component(id, 0, &s, sizeof s);
    write_component(id, 1, &t, sizeof t);
}

// ---------------------------------------------------------------- Moves
// What the body does with an ability. The clips are rows of animations.2da, which the sim plays
// over whatever the body does. A body that walks breaks them off, so a move holds the character in
// its place for `root` ms. Each move has up to three clips and up to four blows.
typedef struct { u16 root, clip_at[3], blow_at[4]; u8 reach, blows; } Timing;  // `reach` in meters
enum { NEAR = 3, STAY = 0 };
static const Timing TIMING[MOVES] = {
    [MV_CRIT] = {1000, {0}, {650}, NEAR, 1},
    [MV_SPIN] = {1000, {0}, {550}, NEAR, 1},
    [MV_POWER] = {1100, {0}, {700}, NEAR, 1},
    [MV_FLIP] = {1200, {0}, {800}, NEAR, 1},
    [MV_KICK] = {900, {0}, {500}, NEAR, 1},
    [MV_DOUBLE] = {1100, {0}, {400, 850}, NEAR, 2},
    [MV_TRIPLE] = {2000, {0, 1000}, {400, 850, 1650}, NEAR, 3},
    [MV_STORM] = {3000, {0, 1000, 2000}, {400, 850, 1500, 2600}, NEAR, 4},
    [MV_LEAP] = {900, {0}, {550}, NEAR, 1},
    [MV_SHOT] = {700, {0}, {300}, 25, 1},
    [MV_SHOT2] = {800, {0}, {250, 550}, 25, 2},
    [MV_BURST] = {1000, {0}, {400}, 25, 1},
    [MV_THROW] = {700, {0}, {450}, 25, 1},
    [MV_HAND] = {500, {0}, {300}, 30, 1},
    [MV_HAND2] = {700, {0}, {350, 800}, 10, 2},
    [MV_DARK] = {600, {0}, {350}, 30, 1},
    [MV_UP] = {700, {0}, {400}, 30, 1},
};
static int strikes(int move) { return move >= MV_CRIT && move <= MV_LEAP; }

// The clip of a move for a weapon: 2 one blade, 3 a double blade or two hands, 4 two blades, 5 to 9
// guns, 8 and 10 bare hands. The number of the clip counts up in a move with several.
static int clip_of(int move, int wield, int part)
{
#ifdef K1
    enum { MORE = 0 };
#else
    enum { MORE = 1 };  // KOTOR II has three clips for each of the great attacks
#endif
    if (move == MV_THROW) return 69;
    if (move == MV_HAND || move == MV_HAND2) return 62;
    if (move == MV_DARK) return 64;
    if (move == MV_UP) return 66;
    if (wield >= 5 && wield != 8 && wield != 10) {
        int first = wield == 5 ? 217 : wield == 6 ? 231 : wield == 7 ? 239 : 352;
        return first + (move == MV_BURST || move == MV_SHOT2 || move == MV_DOUBLE || move == MV_TRIPLE || move == MV_STORM ? 1 : 2);
    }
    if (wield < 2 || wield > 4) {
        // Bare hands, or a stun baton.
        if (wield == 1) return 87 + (part & 1);
        if (!MORE) return 247 + (part & 1);
        return move == MV_KICK ? 481 : move == MV_CRIT ? 494 : move == MV_POWER || move == MV_FLIP || move == MV_LEAP ? 500 : 497 + part % 3;
    }
    int k = wield - 2, first = 113 + 41 * k, more = 392 + (k ? 21 * k : 0);
    switch (move) {
    case MV_CRIT: return first;
    case MV_SPIN: return first + 1;
    case MV_POWER: return first + 2;
    case MV_FLIP: return MORE ? more + 4 : first + 2;
    case MV_KICK: return 98 + 41 * k;
    case MV_LEAP: return 386 + k;
    case MV_DOUBLE: return MORE ? more + 2 : first + 1;
    case MV_TRIPLE: case MV_STORM: return part == 0 ? first + 1 : part == 1 ? (MORE ? more + 3 : first) : (MORE ? more + 5 : first + 2);
    }
    return first;
}

// The character stands still until then (kjk_move_tick).
static void hold(u32 id, u32 until)
{
    Saga s;
    if (read_component(id, 0, &s, sizeof s) == sizeof s) s.hold = until, write_component(id, 0, &s, sizeof s);
}

static int plan(Talents *t, u32 at, u32 target, int act, int stage, int left)
{
    for (int i = 0; i < 3; i++)
        if (!t->moves[i].at) { Move m = {at ? at : 1, target, (u8)act, (u8)stage, (u8)left, 0}; t->moves[i] = m; return 1; }
    return 0;
}

static u32 random(u32 sides) { return sides ? (u32)rng_next_u32() % sides : 0; }

// One blow with the weapon in hand, by the rules of the game: a roll against the Defense, then the
// dice of the weapon. kjk takes off what the target resists, and kjk_on_damage does the rest.
static void strike(u32 by, u32 target, int percent, int second)
{
    struct { u16 kind, flags; u32 attacker, target; i32 damage; i16 bonus, dc; u8 type, outcome, delivery, d20; u16 drain, pad; u32 r[3]; } b;
    Sheet me, his;
    if (read_combat_sheet(by, &me) < 0 || read_combat_sheet(target, &his) < 0) return;
    const Weapon *w = &me.weapons[second && me.weapons[1].flags & 1 ? 1 : 0];
    int armed = w->flags & 1, ranged = armed && w->delivery == BLASTER, mod = ranged ? me.mods[1] : me.mods[0];
    if (!ranged && me.mods[1] > mod && armed && w->delivery == SABER) mod = me.mods[1];
    memset(&b, 0, sizeof b);
    int roll = (int)random(20) + 1, bonus = me.bab + mod + (armed ? (i8)w->a[10] : 0) + me.attack_effects;
    int lands = roll == 20 || (roll > 1 && roll + bonus >= his.defense), critical = lands && armed && roll > 20 - max(w->a[12], 1) && (int)random(20) + 1 + bonus >= his.defense;
    int damage = (ranged ? 0 : me.mods[0]) + (armed ? (i8)w->a[9] : me.damage_effects);
    int dice = armed ? w->a[5] : 1, die = armed ? w->a[6] : 4 + 2 * (me.level > 6);
    for (int i = 0; i < dice && i < 12; i++) damage += (int)random(die) + 1;
    if (critical) damage *= max(w->a[13], 2);
    b.kind = BLOW, b.flags = 1 | 2 | 4 | 8;  // like a weapon, against shields, a death that shows, and by the difficulty
    b.attacker = by, b.target = target;
    b.damage = max(damage * percent / 100, 1);
    b.bonus = (i16)bonus, b.dc = his.defense, b.d20 = (u8)roll;
    b.outcome = critical ? 2 : lands ? 1 : his.weapons[0].flags & 1 && his.weapons[0].delivery != BLASTER && !ranged ? 4 : 8;
    b.delivery = armed ? w->delivery : FISTS;
    b.type = 255;
    for (int i = 0; i < 16 && armed; i++) if (w->types >> i & 1) { b.type = (u8)i; break; }
    if (critical) b.flags |= 16;
    if (w == &me.weapons[1]) b.flags |= 256;
    emit_sim_cmd(&b, sizeof b);
}

static void play(u32 by, u32 target, int row_, int ms, int hit, int ranged)
{
    struct { u16 kind, flags; u32 attacker, target; u16 swing, answer, hit, ms; u8 style, color; u16 pad; } x = {EXCHANGE, (u16)(ranged ? 1 : 0), by, target, (u16)row_, 65535, (u16)hit, (u16)ms, 0, 0, 0};
    emit_sim_cmd(&x, sizeof x);
}

// The enemy for a move: the one that was aimed at, or the nearest one, and rather one in front.
static u32 pick(const Actor *me, u32 wanted, float reach, const Combatant *all, int count)
{
    Actor a;
    u32 best = NO_ID;
    float least = 1e9f;
    if (wanted != NO_ID && wanted != me->id && read_actor_summary(wanted, &a) >= 0 && a.hp > 0 && near(me->pos, a.pos, reach)) return wanted;
    float turn = me->yaw * 0.01745329f, x = cos_of(turn), y = sin_of(turn);
    int side = 0;
    for (int i = 0; i < count; i++) if (all[i].id == me->id) side = all[i].side & SIDE_PARTY;
    for (int i = 0; i < count; i++) {
        const Combatant *c = &all[i];
        if (!(c->side & SIDE_ALIVE) || c->side & SIDE_DOWNED || (c->side & SIDE_PARTY) == side || !(c->side & (side ? SIDE_HOSTILE : SIDE_PARTY)) || read_actor_summary(c->id, &a) < 0) continue;
        float d = apart(me->pos, a.pos), dx = a.pos[0] - me->pos[0], dy = a.pos[1] - me->pos[1];
        if (d > reach * reach) continue;
        if (dx * x + dy * y < 0) d = d * 4 + 4;
        if (d < least) least = d, best = c->id;
    }
    return best;
}

// Somebody uses an ability. `by_self` is a companion who does it alone and still has to pay. An
// ability with a move starts it here, and `beat` does the rest when its moment comes.
static int land(int n, u32 by, u32 target, u32 now, const Combatant *all, int count);
// kjk took the Force points before this mod knew that it cannot be done.
static int refuse(int n, u32 by, const Combatant *all, int count, int what, int left, int by_self)
{
    Saga s;
    if (!by_self && ACT[n].force && read_component(by, 0, &s, sizeof s) == sizeof s) s.fp = (i16)min(s.fp + ACT[n].force * 10, 30000), write_component(by, 0, &s, sizeof s);
    if (!by_self) say(by, all, count, n, what, left);
    return 0;
}
static int perform(int n, u32 by, u32 target, u32 now, const Combatant *all, int count, int by_self)
{
    const Act *k = &ACT[n];
    const Timing *m = &TIMING[k->move];
    Actor me, foe;
    Sheet sheet;
    Talents t;
    if (read_actor_summary(by, &me) < 0 || read_combat_sheet(by, &sheet) < 0 || read_component(by, 1, &t, sizeof t) != sizeof t || !has(&t, k->feat)) return 0;
    int left = waits(&t, n, now);
    if (left) return refuse(n, by, all, count, SAY_NOT_READY, left, by_self);
    if (k->move && !passed(now, t.busy_until)) return refuse(n, by, all, count, SAY_NOT_READY, 1, by_self);
    if (by_self && k->force * 100 > me.fp) return 0;
    if (k->saber && sheet.weapons[0].delivery != SABER && sheet.weapons[1].delivery != SABER) return refuse(n, by, all, count, SAY_NO_SABER, 0, by_self);
    // Whom it is for. A blow finds the nearest enemy when nobody was aimed at.
    int ranged = sheet.weapons[0].flags & 1 && sheet.weapons[0].delivery == BLASTER, blows = k->blows, aims = k->kind == K_ENEMY || (k->kind == K_SELF && blows), jumps = 0;
    if (aims) {
        int melee = strikes(k->move) && !ranged;
        float reach = melee ? (k->move == MV_LEAP ? 10 : 6) : strikes(k->move) ? 25 : m->reach ? m->reach : 40;
        u32 wanted = target != NO_ID && target != by ? target : me.target;
        target = pick(&me, wanted, reach, all, count);
        if (target == NO_ID || read_actor_summary(target, &foe) < 0) return refuse(n, by, all, count, SAY_NOBODY, 0, by_self);
        if ((k->roll == 2 || k->roll == 4) && !half_max(&foe)) return refuse(n, by, all, count, SAY_HEALTHY, 0, by_self);
        jumps = melee && !near(me.pos, foe.pos, NEAR);
    }

    int wait = k->wait;
    if (has(&t, F_TACTICAL_EDGE) && (k->feat == F_ASSAULT_TACTICS || k->feat == F_DEPLOYMENT_TACTICS || k->feat == F_FIELD_TACTICS)) wait /= 2;
    set_wait(&t, n, now, wait);
    if (by_self && k->force) {
        Saga s;
        if (read_component(by, 0, &s, sizeof s) == sizeof s) s.fp = (i16)(s.fp - k->force * 10), write_component(by, 0, &s, sizeof s);
    }
    flash(by, by, k->feat, FLASH_USED);
    if (!k->move) {
        write_component(by, 1, &t, sizeof t);
        int worked = land(n, by, target, now, all, count);
        if (worked < 2) say(by, all, count, n, worked ? SAY_WORKED : SAY_NOBODY, 0);
        return worked != 0;
    }
    u32 start = now;
    if (jumps) {
        struct { u16 kind, flags; u32 actor, target; float range; } leap = {LEAP, 0, by, target, 12};
        emit_sim_cmd(&leap, sizeof leap);
        float d = apart(me.pos, foe.pos);
        start += d > 64 ? 650 : d > 25 ? 450 : 330;
    }
    // First the body turns to the enemy and stops. A clip that begins while it still moves is not shown.
    else start += square(me.vel[0]) + square(me.vel[1]) > 0.25f ? 120 : 80;
    start_script(by, aims ? target : NO_ID, ROW_DO, DO_ROOT, (float)(start - now + m->root) / 1000.0f, (float)jumps);
    t.busy_until = start + m->root;
    plan(&t, start, target, n, 0, 0);
    write_component(by, 1, &t, sizeof t);
    hold(by, t.busy_until);
    say(by, all, count, n, SAY_WORKED, 0);
    return 1;
}

// The moments of the moves that are due: the next clip (stages 0 to 2), or the next blow (10 to 13).
static void beat(u32 id, u32 now, const Combatant *all, int count)
{
    Talents t;
    Actor me;
    Sheet sheet;
    if (read_component(id, 1, &t, sizeof t) != sizeof t) return;
    for (int i = 0; i < 3; i++) {
        Move v = t.moves[i];
        if (!v.at || !passed(now, v.at) || v.act >= ACTS) continue;
        t.moves[i].at = 0;
        const Act *k = &ACT[v.act];
        const Timing *m = &TIMING[k->move];
        // Somebody who fell, or who cannot move, does not go on.
        if (read_actor_summary(id, &me) < 0 || me.hp <= 0 || me.cc & 1 || read_combat_sheet(id, &sheet) < 0) { memset(t.moves, 0, sizeof t.moves), t.busy_until = now, hold(id, now); break; }
        int ranged = sheet.weapons[0].flags & 1 && sheet.weapons[0].delivery == BLASTER;
        if (v.stage < 10) {
            int part = v.stage, next = part < 2 ? m->clip_at[part + 1] : 0;
            play(id, v.target, clip_of(k->move, sheet.weapons[0].flags & 1 ? sheet.weapons[0].wield : 8, part), next ? next - m->clip_at[part] : max(m->root - m->clip_at[part], 700), 300, ranged && strikes(k->move));
            if (next) plan(&t, v.at + next - m->clip_at[part], v.target, v.act, part + 1, 0);
            if (!part) plan(&t, v.at + m->blow_at[0], v.target, v.act, 10, 0);
        } else if (k->kind == K_ALLY && v.stage > 10) {
            // An ally who strikes because somebody told him to (land).
            int first = v.stage == 11, wield = sheet.weapons[0].flags & 1 ? sheet.weapons[0].wield : 8;
            if (first) play(id, v.target, clip_of(MV_CRIT, wield, 0), 800, 300, ranged), plan(&t, v.at + 400, v.target, v.act, 12, 0);
            strike(id, v.target, 100, !first);
        } else {
            int hit = v.stage - 10, blows = max(k->blows, 1);
            if (hit + 1 < blows && hit < 3) plan(&t, v.at + m->blow_at[hit + 1] - m->blow_at[hit], v.target, v.act, v.stage + 1, 0);
            write_component(id, 1, &t, sizeof t);
            Actor foe;
            int melee = strikes(k->move) && !ranged, there = v.target != NO_ID && v.target != id && read_actor_summary(v.target, &foe) >= 0 && foe.hp > 0 && (!melee || near(me.pos, foe.pos, 4.5f));
            if (k->blows && there) strike(id, v.target, k->percent * 10, hit & 1);
            // What the ability does besides comes with the first blow.
            if (!hit && (there || (k->kind != K_ENEMY && !k->blows))) {
                int worked = k->kind == K_SELF && k->blows ? 1 : land(v.act, id, v.target, now, all, count);
                if (!worked) say(id, all, count, v.act, SAY_NOBODY, 0);
            }
            if (read_component(id, 1, &t, sizeof t) != sizeof t) return;
        }
    }
    write_component(id, 1, &t, sizeof t);
}

// What an ability does, when it lands. 0: there was nobody, 1: it worked, 2: the target was stronger.
static int land(int n, u32 by, u32 target, u32 now, const Combatant *all, int count)
{
    const Act *k = &ACT[n];
    Actor me, foe;
    Sheet sheet;
    Talents t;
    int side = 0, worked = 0;
    if (read_actor_summary(by, &me) < 0 || read_combat_sheet(by, &sheet) < 0 || read_component(by, 1, &t, sizeof t) != sizeof t) return 0;
    for (int i = 0; i < count; i++) if (all[i].id == by) side = all[i].side & SIDE_PARTY;
    Use u = {by, k, n, sheet.level, k->seconds, 0, sheet.level / 2 * has(&t, F_HEALING_BOOST)};
    if (k->feat == F_ADEPT_NEGOTIATOR) u.more = has(&t, F_MASTER_NEGOTIATOR);
    if (k->feat == F_SHIFT_DEFENSE_1) u.more = has(&t, F_SHIFT_DEFENSE_2) + 2 * has(&t, F_SHIFT_DEFENSE_3);
    int leads = NEEDS[k->feat].tree == NEEDS[F_BORN_LEADER].tree || NEEDS[k->feat].tree == NEEDS[F_INSPIRE_CONFIDENCE].tree;
    if (leads && has(&t, F_DISTANT_COMMAND)) u.seconds = min(u.seconds * 2, 240);
    if (k->kind == K_SELF) give(&u, by, now), worked = 1;
    if (k->kind == K_ENEMY) {
        Sheet his;
        Talents its;
        if (target == by || target == NO_ID || read_actor_summary(target, &foe) < 0 || read_combat_sheet(target, &his) < 0) return 0;
        if (k->roll) {
            int words = 5 + sheet.mods[5] + (has(&t, F_FORCE_PERSUASION) ? max(sheet.mods[4], 0) : 0) + 2 * has(&t, F_NOTORIOUS) + 2 * has(&t, F_FORCE_OF_PERSONALITY);
            if (k->roll > 2) words = 5 + max(sheet.mods[4], sheet.mods[5]) + 2 * has(&t, F_STRONG_IN_THE_FORCE);
            int roll = (int)random(20) + 1, will = 10 + his.saves[2] - his.level;
            int deaf = k->roll < 3 && read_component(target, 1, &its, sizeof its) == sizeof its && its.bits & TL_DROID;
            if (deaf || roll + words < will) { say(by, all, count, n, SAY_FAILED, 0); flash(target, by, k->feat, FLASH_SAVED); return 2; }
        }
        if (k->special == S_DRAIN || k->special == S_THROW) {
            int hurt = k->value + sheet.level;
            if (k->special == S_DRAIN && has(&t, F_IMPROVED_DARK_HEALING)) hurt += hurt / 2;
            start_script(by, target, ROW_DO, DO_HURT, (float)hurt, 0);
            flash(target, by, k->feat, FLASH_ON);
            if (k->special == S_DRAIN) {
                Saga s;
                if (read_component(by, 0, &s, sizeof s) == sizeof s) s.heal = (u16)min(s.heal + hurt * 10, 60000), write_component(by, 0, &s, sizeof s);
            }
        } else {
            if (k->special == S_HURT || k->special == S_FELL || k->special == S_DROIDHURT) {
                int hurt = k->value + sheet.level;
                if (k->special == S_DROIDHURT && his.race != 5) hurt /= 2;
                if (k->value) start_script(by, target, ROW_DO, DO_HURT, (float)hurt, 0);
            }
            give(&u, target, now);
        }
        worked = 1;
    }
    // The member of the party who needs help most: down the condition track, or hurt.
    u32 best = NO_ID;
    int need = -1;
    float around = strikes(k->move) ? 5 : 10;  // a sweep reaches less far than a shout
    for (int i = 0; i < count; i++) {
        const Combatant *c = &all[i];
        Actor a;
        Saga s;
        if (!(c->side & SIDE_ALIVE) || c->side & SIDE_DOWNED || read_actor_summary(c->id, &a) < 0) continue;
        int friend = (c->side & SIDE_PARTY) == side;
        if (k->kind == K_PARTY && friend && (side || c->id == by) && (k->feat != F_RALLY || half_max(&a))) give(&u, c->id, now), worked = 1;
        if (k->kind == K_ENEMIES && !friend && c->side & SIDE_FIGHTS && near(me.pos, a.pos, around)) give(&u, c->id, now), worked = 1;
        if (k->kind == K_ALLY && friend && side && c->id != by) {
            int step = read_component(c->id, 0, &s, sizeof s) == sizeof s ? s.step : 0;
            int needs = k->steps || k->ac ? step * 100 + 100 - a.hp / max(a.max_hp / 100, 1) : 1000 - (int)min((int)apart(me.pos, a.pos), 900);
            if (needs > need) need = needs, best = c->id;
        }
    }
    if (best != NO_ID) give(&u, best, now), worked = 1;
    // The ally strikes twice at once.
    if (best != NO_ID && k->special == S_ATTACKS) {
        Actor a;
        Talents its;
        u32 foe_ = read_actor_summary(best, &a) >= 0 ? pick(&a, a.target, 25, all, count) : NO_ID;
        if (foe_ != NO_ID && read_component(best, 1, &its, sizeof its) == sizeof its && passed(now, its.busy_until)) {
            its.busy_until = now + 800;
            plan(&its, now, foe_, n, 11, 0);
            write_component(best, 1, &its, sizeof its);
        }
    }
    if (k->kind == K_ENEMIES && worked && k->value && (k->special == S_HURT || k->special == S_FELL)) start_script(by, NO_ID, ROW_DO, DO_HURT_ALL, (float)(k->value + sheet.level), around);
    if (k->special == S_DRAW && read_component(by, 1, &t, sizeof t) == sizeof t) add_buff(&t, n, now, k->seconds, 1, 0, 0, 0), write_component(by, 1, &t, sizeof t);
    return worked;
}

// What feats add to a second wind.
static void wind_extras(u32 id, Saga *s, Talents *t, u32 now)
{
    if (has(t, F_RESURGENCE)) start_script(id, NO_ID, ROW_DO, DO_SPEED, 40, 8);
    if (has(t, F_FORTIFYING_RECOVERY)) add_buff(t, BY_COVER, now, 10, 3, 0, 0, 0);
    if (has(t, F_AGGRESSIVE_SURGE)) add_buff(t, BY_SURGE, now, 8, 0, 3, 0, 3);
    if (has(t, F_FORCEFUL_RECOVERY)) s->fp = (i16)min(s->fp + 300, 30000);
}

// The second wind. Everybody in the party has it, and its power is the one after the abilities.
enum { WIND = 56 };
static void use_wind(u32 id, u32 now, int minutes, const Combatant *all, int count)
{
    Actor a;
    Sheet sheet;
    Saga s;
    Talents t;
    if (read_component(id, 0, &s, sizeof s) != sizeof s || read_component(id, 1, &t, sizeof t) != sizeof t) return;
    if (read_actor_summary(id, &a) < 0 || read_combat_sheet(id, &sheet) < 0) return;
    if (catch_wind(&s, &t, &a, &sheet, now, minutes)) {
        wind_extras(id, &s, &t, now);
        write_component(id, 0, &s, sizeof s);
        write_component(id, 1, &t, sizeof t);
        flash(id, id, X_WIND, FLASH_USED);
        say_feat(id, all, count, X_WIND, SAY_WORKED, 0);
    } else if (!passed(now, s.wind_at)) say_feat(id, all, count, X_WIND, SAY_NOT_READY, (int)((s.wind_at - now + 999) / 1000));
    else say_feat(id, all, count, X_WIND, SAY_HEALTHY, has(&t, F_VITALITY_SURGE));
}

// Companions use their abilities on their own in a fight, one at a time: first what helps the
// party, and then what hurts the enemy they fight. They keep a third of their Force points.
static void act_alone(const Combatant *c, u32 now, const Combatant *all, int count)
{
    Talents t;
    Actor a, foe;
    if (read_component(c->id, 1, &t, sizeof t) != sizeof t || !passed(now, t.busy_until) || read_actor_summary(c->id, &a) < 0) return;
    for (int n = 0; n < ACTS; n++) {
        if (n == WIND || !ACT[n].alone || !has(&t, ACT[n].feat) || waits(&t, n, now)) continue;
        if (ACT[n].kind == K_ALLY) {
            int hurt = 0;
            Saga s;
            for (int i = 0; i < count; i++) if (all[i].side & SIDE_PARTY && all[i].id != c->id && read_component(all[i].id, 0, &s, sizeof s) == sizeof s && s.step) hurt = 1;
            if (!hurt) continue;
        }
        if (perform(n, c->id, NO_ID, now, all, count, 1)) return;
    }
    if (t.next_alone && !passed(now, t.next_alone)) return;
    u32 enemy = pick(&a, a.target, 12, all, count);
    if (enemy == NO_ID || read_actor_summary(enemy, &foe) < 0) return;
    // Which one comes first changes every time, so that they do not always do the same.
    int from = (int)random(ACTS), around = 0;
    for (int i = 0; i < count; i++) {
        Actor him;
        if (!(all[i].side & SIDE_PARTY) && all[i].side & SIDE_FIGHTS && all[i].side & SIDE_ALIVE && read_actor_summary(all[i].id, &him) >= 0 && near(a.pos, him.pos, 5)) around++;
    }
    for (int i = 0; i < ACTS; i++) {
        int n = (from + i) % ACTS;
        const Act *k = &ACT[n];
        if (n == WIND || !has(&t, k->feat) || waits(&t, n, now)) continue;
        int blows = k->kind == K_SELF && k->blows, group = k->kind == K_ENEMIES && k->special != S_DRAW;
        if (!(k->kind == K_ENEMY || blows || group) || (group && around < 2)) continue;
        if (k->force && a.fp - k->force * 100 < a.max_fp / 3) continue;
        if ((k->roll == 2 || k->roll == 4) && !half_max(&foe)) continue;
        Sheet sheet;
        if (strikes(k->move) && read_combat_sheet(c->id, &sheet) >= 0) {
            int ranged = sheet.weapons[0].flags & 1 && sheet.weapons[0].delivery == BLASTER;
            if (!ranged && !near(a.pos, foe.pos, k->move == MV_LEAP ? 9 : 4)) continue;
            if (ranged && !blows) continue;
        }
        if (perform(n, c->id, enemy, now, all, count, 1)) {
            if (read_component(c->id, 1, &t, sizeof t) == sizeof t) t.next_alone = now + 4000 + random(3000), write_component(c->id, 1, &t, sizeof t);
            return;
        }
    }
}

// ---------------------------------------------------------------- One character
// Brings one character up to date: the threshold, the defenses, the track and the wind.
static void update(const Combatant *c, u32 now, u64 now64, const Options *o, const Party *party)
{
    Talents t, t_old;
    Actor a;
    Sheet sheet;
    Saga s, old;
    if (read_actor_summary(c->id, &a) < 0 || read_combat_sheet(c->id, &sheet) < 0) return;
    memset(&s, 0, sizeof s);
    int jedi_only = 0;
    int had = read_component(c->id, 0, &s, sizeof s) == sizeof s, ours = c->side & SIDE_PARTY, fights = c->side & SIDE_FIGHTS;
    old = s;
    if (!had) s.wind_at = now, s.until = now;
    memset(&t, 0, sizeof t);
    int knew = read_component(c->id, 1, &t, sizeof t) == sizeof t;
    t_old = t;
    if (!knew) t.still = t.ran = t.open_until = t.hold_until = t.speed_at = t.fight_at = t.stun_until = t.soak_until = t.mark_until = t.extra_until = t.busy_until = now;

    // Reading all the feats takes long, so it happens every two seconds.
    if (!knew || t.learns[0] || t.level != sheet.level || t.read_at >= 8) {
        u32 known[KNOWN32];
        for (int i = 0; i < KNOWN32; i++) known[i] = 0;
        // Only the party can have them. The enemies get theirs below.
        if (ours) known_feats(c->id, known);
        for (int i = 0; i < HAS32; i++) t.has[i] = known[i];
        if (HAS32 * 32 > FEATS) t.has[HAS32 - 1] &= (1u << (FEATS & 31)) - 1;
        t.read_at = knew ? 0 : (u8)(c->id & 7);
        if (ours) {
            // What the player chose comes one after the other. So does an ability that is not there
            // yet, and the second wind, which everybody has.
            while (t.learns[0] && bit(known, t.learns[0] - 1)) {
                for (int i = 0; i + 1 < QUEUE; i++) t.learns[i] = t.learns[i + 1];
                t.learns[QUEUE - 1] = 0;
            }
            Info info;
            talents_of(c->id, &sheet, known, &info);
            int learn = t.learns[0] ? t.learns[0] - 1 : -1;
            for (int f = 0; f < OLD_ALL && learn < 0; f++) if (bit(known, f) && NEEDS[f].act != 255 && has_power(c->id, rule_row(1, ACT_AT + NEEDS[f].act)) == 0) learn = f;
            if (!fights) {
                if (count_first(c->id, &info)) t.read_at = 8;
                else if (!t.name && t.asked_name < 5 && !(c->side & SIDE_PLAYER)) start_script(c->id, NO_ID, ROW_DO, DO_NAME, 0, 0), t.asked_name++;
                else if (learn >= 0) {
                    float once = 0, power = in_spells(learn) ? (float)script_of(learn) : NEEDS[learn].act != 255 ? (float)script_row(1, ACT_AT + NEEDS[learn].act) : 0;
                    for (u32 i = 0; i < sizeof ONCES / sizeof *ONCES; i++) if (ONCES[i].feat == learn) once = ONCES[i].skill * 1000.0f + ONCES[i].amount;
                    // A point for any feat pays for a feat that is on the list of some class.
                    if (marks_with(&info, learn) > info.marks) power += 4096.0f * (float)script_row(1, ACT_AT + NUMBERS + 12 + info.marks);
                    start_script(c->id, NO_ID, ROW_LEARN, in_spells(learn) ? 0 : (float)script_of(learn), power, once);
                    t.read_at = 8;
                } else if (row[ROW_ACTS] != 65535 && has_power(c->id, rule_row(1, ACT_AT + WIND)) == 0) start_script(c->id, NO_ID, ROW_LEARN, 0, (float)script_row(1, ACT_AT + WIND), 0), t.read_at = 8;
            }
            // What there is to choose.
            Points points = points_of(&info);
            FeatsLeft feats = feats_left(&info);
            Owned owned;
            owned_by(&owned, &info, 0);
            int flags = any_left(&points, &owned) ? SG_TALENT : 0;
            int more = feats.any;
            for (int k = 0; k < KINDS; k++) more |= feats.bonus[k];
            flags |= (more ? SG_FEAT : 0) | (powers_left(&info) ? SG_POWER : 0);
            s.flags = (u8)((s.flags & ~(SG_TALENT | SG_FEAT | SG_POWER)) | (t.learns[0] ? 0 : flags));
            jedi_only = info.classes == IS_JEDI;
        }
    } else t.read_at++;

    int reflex = 0, fortitude = 0, nonheroic = 0;
    for (int i = 0; i < 3; i++) {
        int k = sheet.levels[i] ? class_of(sheet.classes[i]) : CLASSES;
        if (k >= CLASSES) continue;
        if (o->enemies && !ours && (c->id * 2654435761u >> 20) & 1) enemy_talents(&t, k, sheet.level);
        reflex = max(reflex, REFLEX[k]);
        fortitude = max(fortitude, FORTITUDE[k]);
        if (k == MINION) nonheroic += sheet.levels[i];
    }
    int level = max(sheet.level - nonheroic, 0);
    int size = sheet.size == 4 ? 5 : sheet.size >= 5 ? 10 : 0;
    s.threshold = (u16)max(10 + level + fortitude + sheet.mods[2] + size + 5 * has(&t, F_IMPROVED_THRESHOLD), 1);
    int tougher = 0;
    s.flags = (u8)((s.flags & ~(SG_PARTY | SG_SURGE)) | SG_KNOWN | (ours ? SG_PARTY : 0) | (has(&t, F_VITALITY_SURGE) ? SG_SURGE : 0));

    // A new game: the player is a Jedi of the first level, and says what he became after that.
    // The script asks only once. Another try follows in case a scene was in the way.
    if (c->side & SIDE_PLAYER && sheet.level == 1 && jedi_only && !fights && !(t.bits & TL_ASKED)) {
        if (!t.asked) t.asked = now + 3000;
        else if (passed(now, t.asked)) start_script(c->id, NO_ID, ROW_MENU, 1, 0, 0), t.asked = now + 20000;
    }
    if (sheet.level > 1) t.bits |= TL_ASKED;

    // What the hits of others and of the character itself need to know.
    int weapon = sheet.weapons[0].flags & 1 ? sheet.weapons[0].delivery : FISTS, two = sheet.weapons[1].flags & 1;
    if (square(a.vel[0]) + square(a.vel[1]) > 0.25f) t.still = t.ran = now;
    int runs = !passed(now, t.ran + 2000);
    t.charisma = sheet.mods[5], t.level = sheet.level, t.window = (u8)max(min(o->window, 60), 0);
    t.bits &= (u8)~(TL_OPEN | TL_DARK | TL_FAITH | TL_ZEAL | TL_DROID);
    u32 cc = has(&t, F_ACROBATIC_RECOVERY) ? a.cc & ~64u : a.cc;
    if (cc || s.step >= 5 || !passed(now, t.open_until) || !passed(now, t.stun_until)) t.bits |= TL_OPEN;
    if (sheet.good_evil < 40) t.bits |= TL_DARK;
    if (sheet.good_evil > 60) t.bits |= TL_FAITH;
    if (sheet.race == 5) t.bits |= TL_DROID;
    if (party->zeal && ours) t.bits |= TL_ZEAL;
    t.more = (u8)((t.more & ~(TM_SABER | TM_RUNS | TM_PARTY)) | (weapon == SABER ? TM_SABER : 0) | (runs ? TM_RUNS : 0) | (ours ? TM_PARTY : 0));
    if (fights && !(t.more & TM_FIGHTS)) t.fight_at = now, t.more |= TM_FIGHTS;
    if (!fights) {
        t.more &= (u8)~TM_FIGHTS;
        t.bits &= (u8)~TL_SPARED;
        // What works once in every fight is ready again.
        for (int i = 0; i < WAITS; i++) if (t.wait[i] && ACT[(t.wait[i] >> 24) - 1].fight) t.wait[i] = 0;
    }
    for (int i = 0; i < WAITS; i++) if (t.wait[i] && (t.wait[i] & 0xFFFFFF) <= now / 1000) t.wait[i] = 0;
    int first = fights && !passed(now, t.fight_at + 10000);

    // The way back up the track.
    u32 wait = (u32)o->recover * (has(&t, F_SHAKE_IT_OFF) ? 500 : 1000);
    if (!o->track) s.step = 0;
    if (s.flags & SG_HIT) {
        s.recover = t.moved + wait, s.flags &= ~SG_HIT;
        if (!passed(s.recover, t.hold_until)) s.recover = t.hold_until;
    }
    if (s.step && passed(now, s.recover)) {
        s.step--;
        s.recover = now + wait;
        s.flags &= ~SG_FLOORED;
    }

    int penalty = PENALTY[min(s.step, 5)];
    int ac = -penalty, attack = -penalty, save = -penalty;
    // Reflex Defense counts the level or the armor, whichever is higher.
    int armor = max(sheet.defense_base - 10, 0), body = o->defenses ? level + reflex : 0, best = max(armor, body);
    if (has(&t, F_ARMORED_DEFENSE)) best = max(best, armor + level / 2);
    if (has(&t, F_IMPROVED_ARMORED_DEFENSE)) best = max(best, body + armor / 2);
    ac += min(best - armor, 30);
    int damage = o->half ? level / 2 : 0;

    // The talents and feats that only change a number.
    int arts = has(&t, F_MARTIAL_ARTS_1) + has(&t, F_MARTIAL_ARTS_2) + has(&t, F_MARTIAL_ARTS_3);
    int saber = has(&t, F_LIGHTSABER_DEFENSE_1) + has(&t, F_LIGHTSABER_DEFENSE_2) + has(&t, F_LIGHTSABER_DEFENSE_3);
    ac += has(&t, F_IMPROVED_DEFENSES) + has(&t, F_DODGE) + has(&t, F_SECOND_SKIN) + arts;
    save += has(&t, F_IMPROVED_DEFENSES) + 2 * has(&t, F_RESIST_DARK_SIDE);
    if (weapon == SABER) ac += two && has(&t, F_JARKAI) ? 2 * saber : saber;
    else damage += 2 * has(&t, F_WEAPON_SPECIALIZATION);
    if (weapon == FISTS) damage += arts;
    if (weapon != BLASTER) damage += has(&t, F_MELEE_SMASH);
    if (weapon == BLASTER) {
        Actor foe;
        attack += has(&t, F_TRIGGER_WORK);
        if (has(&t, F_POINT_BLANK_SHOT) && a.target != NO_ID && read_actor_summary(a.target, &foe) >= 0 && near(a.pos, foe.pos, 10))
            attack++, damage++;
        if (sheet.threat) damage += 2 * has(&t, F_GUN_CLUB);
    }
    if (has(&t, F_SKIRMISHER) && runs) attack++;
    for (u32 i = 0; i < sizeof PASSIVES / sizeof *PASSIVES; i++) {
        const Passive *p = &PASSIVES[i];
        if (!has(&t, p->feat)) continue;
        int counts = 0;
        switch (p->when) {
        case C_ALWAYS: counts = 1; break;
        case C_SABER: counts = weapon == SABER; break;
        case C_ONE_SABER: counts = weapon == SABER && !two; break;
        case C_TWO_WEAPONS: counts = two; break;
        case C_MELEE: counts = weapon != BLASTER; break;
        case C_FISTS: counts = weapon == FISTS; break;
        case C_RANGED: counts = weapon == BLASTER; break;
        case C_CROWDED: counts = sheet.threat > 0; break;
        case C_MOVING: counts = runs; break;
        case C_FIRST: counts = first; break;
        case C_ALLY_DOWN: counts = ours && party->down; break;
        case C_HURT: counts = half_max(&a); break;
        case C_STILL: counts = passed(now, t.still + AIM_MS); break;
        case C_DARK: counts = (t.bits & TL_DARK) != 0; break;
        case C_LIGHT: counts = (t.bits & TL_FAITH) != 0; break;
        case C_ARMOR: counts = armor > 0; break;
        case C_DOWN: counts = s.step > 0; break;
        case C_DEXTERITY: if (weapon == SABER) damage += max(sheet.mods[1] - sheet.mods[0], 0); break;
        }
        if (counts) ac += p->ac, attack += p->attack, save += p->save, damage += p->damage, tougher += p->threshold;
    }
    s.threshold = (u16)(s.threshold + tougher);
    for (int i = 0; i < BUFFS; i++) {
        if (!t.buff_of[i]) continue;
        if (passed(now, t.buff[i].until)) { t.buff_of[i] = 0; continue; }
        ac += t.buff[i].ac, attack += t.buff[i].attack, save += t.buff[i].save, damage += t.buff[i].damage;
    }
    if (!passed(now, t.open_until)) ac -= 2;
    if (ours) {
        damage += party->damage;
        if (party->cover_by != NO_ID && party->cover_by != c->id) ac++;
        if (party->team_by != NO_ID && party->team_by != c->id) ac++;
        if (party->fame_by != NO_ID && party->fame_by != c->id) damage++;
    } else {
        int fear = 0;
        for (int i = 0; i < party->fears; i++) if (party->fear[i].level >= sheet.level && near(a.pos, party->fear[i].at, 10)) fear = max(fear, party->fear[i].much);
        attack -= fear;
    }
    if (t.more & TM_MELEE_HIT) {
        t.more &= (u8)~TM_MELEE_HIT;
        if (has(&t, F_DJEM_SO)) add_buff(&t, BY_DJEM_SO, now, 4, 0, 2, 0, 2), flash(c->id, c->id, F_DJEM_SO, FLASH_PASSIVE);
    }

    // kjk does not always add up two changes of the same kind. So each set of changes is whole,
    // and kjk_tick ends the set before it, which it knows by its earlier end.
    RoundMod m;
    memset(&m, 0, sizeof m);
    m.kind = ROUND_MOD;
    m.actor = c->id;
    int extra = !passed(now, t.extra_until), was_extra = (t.more & TM_EXTRA) != 0;
    ac = max(min(ac, 60), -60), attack = max(min(attack, 60), -60), save = max(min(save, 60), -60), damage = max(min(damage, 60), -60);
    if (ac != s.ac || attack != s.attack || save != s.save || damage != s.damage || extra != was_extra || passed(now + 1500, s.until)) {
        u64 end = (now64 / 1000 + CHANGES_S) * 1000 + MARK_MS;
        if (!passed((u32)end, s.until + 1000)) end += (s.until + 1000) - (u32)end;
        m.expires = end;
        m.ac = (i16)ac, m.attack = (i16)attack, m.save = (i16)save, m.damage = (i16)damage, m.attacks = (i16)extra;
        if (ac || attack || save || damage || extra) emit_sim_cmd(&m, sizeof m);
        s.until = (u32)end;
        s.ac = (i8)ac, s.attack = (i8)attack, s.save = (i8)save, s.damage = (i8)damage;
        t.more = (u8)((t.more & ~TM_EXTRA) | (extra ? TM_EXTRA : 0));
    }

    // Knocked down, or so frightened that the character does nothing.
    int fell = t.bits & TL_FELL && !has(&t, F_ACROBATIC_RECOVERY);
    t.bits &= (u8)~TL_FELL;
    if (fell || !passed(now, t.stun_until)) {
        memset(&m, 0, sizeof m);
        m.kind = ROUND_MOD;
        m.flags = fell ? MOD_KNOCKDOWN : MOD_STUN;
        m.actor = c->id;
        m.expires = now64 + (fell ? 2000 : 600);
        emit_sim_cmd(&m, sizeof m);
    }

    // Helpless: the character falls. A step above that, it moves at half speed.
    if (s.step >= 5 && !(s.flags & SG_FLOORED)) {
        memset(&m, 0, sizeof m);
        m.kind = ROUND_MOD;
        m.flags = MOD_STUN | MOD_KNOCKDOWN;
        m.actor = c->id;
        m.expires = now64 + FLOOR_MS;
        emit_sim_cmd(&m, sizeof m);
        s.flags |= SG_FLOORED;
        s.recover = now + FLOOR_MS;
    }
    if (s.step == 4 && old.step != 4 && !has(&t, F_SUREFOOTED)) start_script(c->id, NO_ID, ROW_DO, DO_SLOW, 50, (float)max((int)(s.recover - now), 0) / 1000.0f);
    if (t.more & TM_SLOW) t.more &= (u8)~TM_SLOW, start_script(c->id, NO_ID, ROW_DO, DO_SLOW, 50, 6), add_buff(&t, BY_SLOW, now, 6, 0, 0, 0, 0);
    int speed = 15 * has(&t, F_LONG_STRIDE) + 10 * has(&t, F_JUGGERNAUT) + 10 * has(&t, F_SOKAN) + 10 * has(&t, F_FLEET_FOOTED);
    if (speed && passed(now, t.speed_at)) start_script(c->id, NO_ID, ROW_DO, DO_SPEED, (float)speed, 120), t.speed_at = now + 120000;

    // Force points that come back in a fight: a hundredth for each step of time.
    int flow = has(&t, F_TELEKINETIC_POWER) + has(&t, F_FORCE_POWER_ADEPT) + has(&t, F_EMBRACE_DARK_SIDE) + has(&t, F_DARK_SIDE_ADEPT) + has(&t, F_DARK_SIDE_MASTER) + has(&t, F_STRONG_IN_THE_FORCE);
    if (flow && fights && (now / 250) % 12 == 0) s.fp = (i16)min(s.fp + flow * 10, 30000);

    if (o->wind_companions && ours && !(c->side & SIDE_PLAYER) && fights && catch_wind(&s, &t, &a, &sheet, now, o->wind)) wind_extras(c->id, &s, &t, now), flash(c->id, c->id, X_WIND, FLASH_USED);

    if (!had || differs(&s, &old, sizeof s)) write_component(c->id, 0, &s, sizeof s);
    if (!knew || differs(&t, &t_old, sizeof t)) write_component(c->id, 1, &t, sizeof t);
}

// The page of numbers.
static void tell_stats(u32 id, const Actor *a, const Sheet *sheet, const Talents *t, const u32 *known, u32 now, const Options *o)
{
    struct { Notice n; Stats x; } tell;
    Stats *x = &tell.x;
    Saga s;
    if (read_component(id, 0, &s, sizeof s) != sizeof s) return;
    memset(&tell, 0, sizeof tell);
    x->threshold = (i16)s.threshold, x->defense = sheet->defense;
    memcpy(x->saves, sheet->saves, sizeof x->saves);
    int points = max(a->max_hp / 100 / 4, sheet->abilities[2]);
    x->heal = (i16)(points + points * (50 * has(t, F_FORCE_RECOVERY) + 25 * has(t, F_FAST_SURGE) + 50 * has(t, F_IMPETUOUS_MOVE)) / 100);
    x->wind = passed(now, s.wind_at) ? 0 : (u16)min((int)((s.wind_at - now + 999) / 1000), 60000);
    x->ac = s.ac, x->attack = s.attack, x->save = s.save, x->damage = s.damage;
    x->words = (i8)(5 + sheet->mods[5] + (has(t, F_FORCE_PERSUASION) ? max(sheet->mods[4], 0) : 0) + 2 * has(t, F_NOTORIOUS) + 2 * has(t, F_FORCE_OF_PERSONALITY));
    x->half = (i8)(o->half ? s.threshold ? sheet->level / 2 : 0 : 0);
    x->step = s.step, x->recover = (u8)(s.step ? seconds_to(now, s.recover) : 0), x->level = sheet->level, x->bab = (u8)min(sheet->bab, 255);
    for (int f = 0; f < ENTRIES; f++) if (bit(known, f)) { if (is_talent(f)) x->talents++; else if (is_feat(f)) x->feats++; else x->powers++; }
    for (int i = 0; i < BUFFS && x->count < MOST_EFFECTS; i++) {
        if (!t->buff_of[i] || passed(now, t->buff[i].until)) continue;
        Effect e = {(u16)feat_of(t->buff_of[i]), (u8)seconds_to(now, t->buff[i].until), 0, t->buff[i].ac, t->buff[i].attack, t->buff[i].save, t->buff[i].damage};
        x->effect[x->count++] = e;
    }
    if (!passed(now, t->open_until) && x->count < MOST_EFFECTS) { Effect e = {X_OPEN, (u8)seconds_to(now, t->open_until), 0, -2, 0, 0, 0}; x->effect[x->count++] = e; }
    // What the party gives as long as somebody stands.
    static const struct { u16 feat; u8 others; i8 ac, damage; } GIVES[] = {{F_IGNITE_FERVOR, 0, 0, 2}, {F_INSPIRE_ZEAL, 0, 0, 0}, {F_ONE_FOR_THE_TEAM, 1, 1, 0}, {F_SHARED_NOTORIETY, 1, 0, 1}};
    Combatant all[MOST_NEAR];
    int count = min(list_active_combatants(all, MOST_NEAR), MOST_NEAR);
    for (u32 k = 0; k < sizeof GIVES / sizeof *GIVES; k++)
        for (int i = 0; i < count; i++) {
            Talents his;
            if (!(all[i].side & SIDE_PARTY) || !(all[i].side & SIDE_ALIVE) || all[i].side & SIDE_DOWNED || (GIVES[k].others && all[i].id == id)) continue;
            if (read_component(all[i].id, 1, &his, sizeof his) != sizeof his || !has(&his, GIVES[k].feat) || x->count >= MOST_EFFECTS) continue;
            Effect e = {GIVES[k].feat, ALWAYS, 0, GIVES[k].ac, 0, 0, GIVES[k].damage};
            x->effect[x->count++] = e;
            break;
        }
    send(&tell.n, 5, sizeof(Stats));
}

// The abilities that somebody used, the moves that go on, and what an attacker gets back for his
// last hit. This runs about twelve times a second, so that a move follows the button at once.
static void orders(u32 now, const Options *o, const Combatant *all, int count, u32 actor, u32 aim)
{
    for (int i = 0; i < count; i++) {
        Talents t;
        if (!(all[i].side & SIDE_ALIVE) || read_component(all[i].id, 1, &t, sizeof t) != sizeof t) continue;
        // An ability that a member of the party used on itself (override/sge_act.nss).
        Sheet sheet;
        if (all[i].side & SIDE_PARTY && !(all[i].side & SIDE_DOWNED) && read_combat_sheet(all[i].id, &sheet) >= 0) {
            int speaks = (int)(sheet.immunity >> 45) & 1, heard = (t.more & TM_HEARD) != 0;
            if (speaks != heard) {
                t.more ^= TM_HEARD;
                int said = (int)(sheet.immunity >> 36 & 511), act = said - script_row(1, ACT_AT);
                if (speaks && said > 0 && said <= MOST_NAMES + 1) t.name = (u8)said;
                if (speaks && act >= 0 && act < ACTS) t.order = (u8)(act + 1), t.order_by = all[i].id;
                write_component(all[i].id, 1, &t, sizeof t);
            }
        }
        if (t.flare[0]) {
            for (int k = 0; k < FLARES; k++) if (t.flare[k]) flash(all[i].id, all[i].id, t.flare[k] - 1, FLASH_PASSIVE);
            memset(t.flare, 0, sizeof t.flare);
            write_component(all[i].id, 1, &t, sizeof t);
        }
        if (!t.order && !t.owed) continue;
        int n = t.order - 1, owed = t.owed;
        u32 by = t.order_by, to = t.owed_to;
        t.order = 0, t.owed = 0;
        write_component(all[i].id, 1, &t, sizeof t);
        if (n == WIND) use_wind(all[i].id, now, o->wind, all, count);
        else if (n >= 0 && n < ACTS) perform(n, by, by == actor ? aim : NO_ID, now, all, count, 0);
        Talents his;
        if (owed & OW_REDIRECT) start_script(all[i].id, to, ROW_DO, DO_HURT, (float)(8 + t.level / 2), 0), flash(to, all[i].id, F_REDIRECT_SHOT, FLASH_PASSIVE);
        if (owed & (OW_FAVOR | OW_WARRIOR) && read_component(to, 1, &his, sizeof his) == sizeof his) {
            if (owed & OW_FAVOR) add_buff(&his, BY_FAVOR, now, 4, 0, 3, 0, 0), flash(to, to, F_FORTUNES_FAVOR, FLASH_PASSIVE);
            if (owed & OW_WARRIOR) add_buff(&his, BY_WARRIOR, now, 4, 0, 0, 0, 2), flash(to, to, F_STELLAR_WARRIOR, FLASH_PASSIVE);
            write_component(to, 1, &his, sizeof his);
        }
    }
    for (int i = 0; i < count; i++) if (all[i].side & SIDE_PARTY && all[i].side & SIDE_ALIVE) beat(all[i].id, now, all, count);
}

EXPORT(kjk_on_action) i32 kjk_on_action(const ActionCtx *in, u32 in_len, EffectCmds *out, u32 out_len)
{
    u32 now = (u32)in->now, actor = in->actor;
    u64 now64 = in->now;
    Options o;
    seat_of = in->reserved & 255;
    o.track = SETTING("condition_track", 1);
    o.defenses = SETTING("saga_defenses", 1);
    o.half = SETTING("half_level", 1);
    o.recover = max(SETTING("recover_seconds", 6), 1);
    o.wind = max(SETTING("wind_minutes", 10), 1);
    o.wind_companions = SETTING("companions_wind", 1);
    o.enemies = SETTING("enemy_talents", 1);
    o.companions = SETTING("companions_talents", 1);
    o.window = SETTING("add_up_seconds", 10);

    if (in->tag == TAG_CLASS || in->tag >= TAG_LEARN) {
        // The menus. The talent menu works while the game is paused.
        const u8 *said = (const u8 *)in + sizeof *in;
        // The menus can be about anybody in the party. The player's own data remembers whom.
        u32 members[4] = {actor, NO_ID, NO_ID, NO_ID};
        int people = 1, chosen = 0;
        Combatant all[MOST_NEAR];
        int count = in->tag == TAG_CLASS ? 0 : min(list_active_combatants(all, MOST_NEAR), MOST_NEAR);
        for (int i = 0; i < count && people < 3; i++) {
            Talents his;
            if (all[i].side & SIDE_PARTY && all[i].side & SIDE_ALIVE && all[i].id != actor && read_component(all[i].id, 1, &his, sizeof his) == sizeof his) members[people++] = all[i].id;
        }
        if (in->tag != TAG_CLASS) {
            Talents mine;
            if (read_component(actor, 1, &mine, sizeof mine) != sizeof mine) return 0;
            int press = in->tag - TAG_WHO;
            if (press >= 0 && press < people) mine.page_of = members[press], write_component(actor, 1, &mine, sizeof mine);
            for (int i = 1; i < people; i++) if (members[i] == mine.page_of) chosen = i;
            actor = members[chosen];
        }
        int wanted = in->len > 1 ? said[0] | said[1] << 8 : ENTRIES;
        Actor a;
        Sheet sheet;
        if (read_actor_summary(actor, &a) < 0 || a.hp <= 0 || read_combat_sheet(actor, &sheet) < 0) return 0;
        if (in->tag == TAG_CLASS) {
            if (a.combat_until <= now64) start_script(actor, NO_ID, ROW_MENU, 0, 0, 0);
            return 0;
        }
        struct { Notice n; Info info; } tell;
        Talents t;
        u32 known[KNOWN32];
        if (read_component(actor, 1, &t, sizeof t) != sizeof t) return 0;
        known_feats(actor, known);
        int waiting = 0;
        talents_of(actor, &sheet, known, &tell.info);
        int marks = tell.info.marks;
        while (waiting < QUEUE && t.learns[waiting]) {
            int f = t.learns[waiting++] - 1;
            tell.info.marks = (u8)(marks = marks_with(&tell.info, f));
            put(known, f), put(tell.info.has, f);
        }
        if (waiting) talents_of(actor, &sheet, known, &tell.info), tell.info.marks = (u8)marks;
        if (in->tag == TAG_LEARN && wanted < ENTRIES && waiting < QUEUE && may_learn(&tell.info, wanted)) {
            int pays;
            if (is_power(wanted)) pays = powers_left(&tell.info) > 0;
            else if (is_feat(wanted)) {
                FeatsLeft left = feats_left(&tell.info);
                pays = left.any || bonus_pays(&left, wanted);
                marks = marks_with(&tell.info, wanted);
            } else {
                Points points = points_of(&tell.info);
                Owned owned;
                owned_by(&owned, &tell.info, 0);
                pays = can_pay(&points, &owned, mask_of(wanted), 0);
            }
            if (pays) {
                // It comes when the game goes on (update).
                t.learns[waiting] = (u16)(wanted + 1), put(known, wanted);
                write_component(actor, 1, &t, sizeof t);
                talents_of(actor, &sheet, known, &tell.info), tell.info.marks = (u8)marks;
            }
        }
        if (in->tag == TAG_STATS || in->tag >= TAG_WHO) tell_stats(actor, &a, &sheet, &t, known, now, &o);
        for (int i = 0; i < people; i++) {
            Talents his;
            tell.info.party[i] = 1;
            if (i && read_component(members[i], 1, &his, sizeof his) == sizeof his) tell.info.party[i] = (u8)(his.name > 1 ? his.name + 1 : 2);
        }
        tell.info.chosen = (u8)chosen;
        // The menu hears which button it was, and what the character knows now.
        tell.info.button = (u8)in->tag;
        memset(&tell.n, 0, sizeof tell.n);
        tell.n.kind = NOTICE, tell.n.seat = (u8)seat_of, tell.n.tag = 1, tell.n.len = sizeof(Info);
        emit_sim_cmd(&tell, sizeof tell);
        return 0;
    }

    Combatant all[MOST_NEAR];
    int count = min(list_active_combatants(all, MOST_NEAR), MOST_NEAR);
    u32 aim = NO_ID;  // the one under the crosshair of the player
    if (in->len >= 4) memcpy(&aim, (const u8 *)in + sizeof *in, 4);

    if (in->tag == TAG_BEAT) {
        orders(now, &o, all, count, actor, aim);
        if (flashes.f.count) send(&flashes.n, 4, 4 + (int)flashes.f.count * (int)sizeof(Flash));
        return 0;
    }

    // First the party: what each member does for the others.
    Party party;
    memset(&party, 0, sizeof party);
    party.cover_by = party.team_by = party.fame_by = NO_ID;
    for (int i = 0; i < count; i++) {
        u16 side = all[i].side;
        Talents t;
        if (!(side & SIDE_PARTY)) continue;
        if (side & SIDE_DOWNED) party.down = 1;
        if (!(side & SIDE_ALIVE) || side & SIDE_DOWNED || read_component(all[i].id, 1, &t, sizeof t) != sizeof t) continue;
        party.damage = max(party.damage, 2 * has(&t, F_IGNITE_FERVOR));
        party.zeal |= has(&t, F_INSPIRE_ZEAL);
        Actor a;
        Sheet sheet;
        if (has(&t, F_COVER_FIRE) && side & SIDE_FIGHTS && read_combat_sheet(all[i].id, &sheet) >= 0 && sheet.weapons[0].delivery == BLASTER) party.cover_by = all[i].id;
        if (has(&t, F_ONE_FOR_THE_TEAM)) party.team_by = all[i].id;
        if (has(&t, F_SHARED_NOTORIETY)) party.fame_by = all[i].id;
        if (has(&t, F_INSPIRE_FEAR_1) && party.fears < 4 && read_actor_summary(all[i].id, &a) >= 0) {
            memcpy(party.fear[party.fears].at, a.pos, sizeof a.pos);
            party.fear[party.fears].level = t.level;
            party.fear[party.fears++].much = has(&t, F_INSPIRE_FEAR_3) ? 4 : has(&t, F_INSPIRE_FEAR_2) ? 2 : 1;
        }
    }
    orders(now, &o, all, count, actor, aim);
    if (o.companions && (now / 250) % 4 == 0)
        for (int i = 0; i < count; i++)
            if (all[i].side & SIDE_PARTY && all[i].side & SIDE_FIGHTS && all[i].side & SIDE_ALIVE && !(all[i].side & (SIDE_PLAYER | SIDE_DOWNED))) act_alone(&all[i], now, all, count);
    // The party first. kjk throws away everything that a call did when the call takes too long,
    // so in a great battle each call looks at a part of the others, and the next call goes on.
    for (int i = 0; i < count; i++)
        if (all[i].side & SIDE_PARTY && all[i].side & SIDE_ALIVE && !(all[i].side & SIDE_DOWNED)) update(&all[i], now, now64, &o, &party);
    int others = 0, from = (int)((now / 250 * MOST_OTHERS) % (u32)max(count, 1));
    for (int i = 0; i < count && others < MOST_OTHERS; i++) {
        const Combatant *c = &all[count > MOST_OTHERS ? (from + i) % count : i];
        if (c->side & SIDE_PARTY || !(c->side & (SIDE_FIGHTS | SIDE_HOSTILE)) || !(c->side & SIDE_ALIVE) || c->side & SIDE_DOWNED) continue;
        // An enemy who is not in a fight only has to be known before the first hit.
        Saga known;
        if (!(c->side & SIDE_FIGHTS) && read_component(c->id, 0, &known, sizeof known) == sizeof known && !known.step && !known.heal && passed(now, known.until)) continue;
        update(c, now, now64, &o, &party), others++;
    }

    // What runs now, the player's own first, and what just happened.
    for (int own = 1; own >= 0; own--)
        for (int i = 0; i < count; i++) {
            Talents t;
            Saga s;
            if ((all[i].id == actor) != own || !(all[i].side & SIDE_ALIVE) || read_component(all[i].id, 1, &t, sizeof t) != sizeof t || read_component(all[i].id, 0, &s, sizeof s) != sizeof s) continue;
            show_all(all[i].id, &t, &s, now);
        }
    send(&live.n, 3, 4 + (int)live.l.count * (int)sizeof(Runs));
    if (flashes.f.count) send(&flashes.n, 4, 4 + (int)flashes.f.count * (int)sizeof(Flash));
    return 0;
}

// ---------------------------------------------------------------- Hits
// Every hit. Damage that reaches the threshold moves the target one step down the track, and
// the talents of the attacker can move it further.
enum { BY_THRESHOLD = 1, BY_AIM = 2, BY_TRICK = 4, STOPPED = 8 };
EXPORT(kjk_on_damage) i32 kjk_on_damage(const DamageCtx *in, u32 in_len, u8 *out, u32 out_len)
{
    const u8 *at = (const u8 *)in + sizeof *in + in->lasting * 32, *end = (const u8 *)in + in_len;
    Saga s;
    Talents t, by;
    int found = 0;
    memset(&s, 0, sizeof s);
    memset(&t, 0, sizeof t);
    memset(&by, 0, sizeof by);
    for (int i = 0; i < in->comps && at + sizeof(CompHeader) <= end; i++) {
        const CompHeader *h = (const CompHeader *)at;
        const u8 *body = at + sizeof *h;
        if (h->entity == in->target && h->index == 0 && h->len == sizeof s) memcpy(&s, body, sizeof s), found |= 1;
        if (h->entity == in->target && h->index == 1 && h->len == sizeof t) memcpy(&t, body, sizeof t), found |= 2;
        if (h->entity == in->attacker && h->index == 1 && h->len == sizeof by) memcpy(&by, body, sizeof by);
        at += sizeof *h + ((h->len + 3) & ~3);
    }
    if (in->damage <= 0) return 0;
    u32 now = (u32)in->now, scale = 1000;
    int damage = in->damage;

    // An ability (override/sge_act.nss). The next pulse does the rest.
    int used = row[ROW_ACTS] != 65535 ? place_of(in->spell) - ACT_AT : -1;
    if (used >= 0 && used < ACTS) {
        t.order = (u8)(used + 1), t.order_by = in->attacker;
        scale = 0;
        goto done;
    }
    if (found != 3 || !(s.flags & SG_KNOWN)) return 0;
    int weapon = in->source == 0, ranged = in->delivery == BLASTER, saber = in->delivery == SABER, extra = 0;

    // One swing of a lightsaber can touch its target several times. The touches within a
    // quarter of a second count as one attack.
    if ((u16)((u16)now - s.sum_at) > ATTACK_MS) {
        s.sum = 0, s.sum_at = (u16)now, t.reasons = 0, t.soaked = 0;
        if (weapon && !ranged) t.more |= TM_MELEE_HIT;
        // Block and Deflect stop the whole attack.
        u32 *ready = ranged ? &t.deflect_at : &t.block_at;
        if (weapon && t.more & TM_SABER && !(t.bits & TL_OPEN) && has(&t, ranged ? F_DEFLECT : F_BLOCK) && (!*ready || passed(now, *ready))) {
            t.reasons = STOPPED;
            flare(&t, ranged ? F_DEFLECT : F_BLOCK);
            *ready = now + (has(&t, F_SHII_CHO) ? 5000 : 8000) - (has(&t, F_SORESU) ? 2000 : 0);
            if (ranged && has(&t, F_REDIRECT_SHOT)) t.owed |= OW_REDIRECT, t.owed_to = in->attacker;
            if (ranged && has(&t, F_SHIEN)) add_buff(&t, BY_SHIEN, now, 4, 0, 4, 0, 0), flare(&t, F_SHIEN);
        }
        // Extra damage counts once for each attack.
        if (weapon) {
            int open = t.bits & TL_OPEN;
            if (!ranged && has(&by, F_DARK_SIDE_SCOURGE) && t.bits & TL_DARK) extra += max(by.charisma, 1);
            if (has(&by, F_DARK_SCOURGE) && t.bits & TL_FAITH) extra += 2;
            if (open && has(&by, F_SNEAK_ATTACK_1)) flare(&t, F_SNEAK_ATTACK_1);
            if (open) extra += 3 * (has(&by, F_SNEAK_ATTACK_1) + has(&by, F_SNEAK_ATTACK_2) + has(&by, F_SNEAK_ATTACK_3)) + (has(&by, F_CHANNEL_AGGRESSION) ? by.level / 2 : 0);
            if (by.more & TM_PARTY && t.mark && !passed(now, t.mark_until)) extra += t.mark;
            for (u32 i = 0; i < sizeof EXTRAS / sizeof *EXTRAS; i++) {
                const Extra *x = &EXTRAS[i];
                if (has(&by, x->feat) && (x->when == H_OPEN ? open : x->when == H_DOWN ? s.step > 0 : t.bits & (x->when == H_DROID ? TL_DROID : TL_DARK))) extra += x->damage;
            }
            if (has(&by, F_EXPERT_TRACKER) && t.more & TM_RUNS) extra += 2;
        }
    }
    if (t.reasons & STOPPED && weapon) { scale = 0; goto done; }
    if (extra) {
        scale = 1000 + (u32)(extra * 100000 / damage);
        scale = scale > 4000 ? 4000 : scale;
        damage += extra * 100;
    }
    if (in->source == 3 && has(&t, F_EVASION)) scale /= 2, damage /= 2, flare(&t, F_EVASION);
    if (!passed(now, t.soak_until) && t.soaked < t.soak) {
        // Damage Reduction: up to so many points of each attack.
        int less = min(t.soak - t.soaked, damage / 100);
        t.soaked = (u8)(t.soaked + less);
        scale = (u32)((u64)scale * (u32)max(damage - less * 100, 0) / (u32)damage);
        damage -= less * 100;
    }
    int before = s.sum;
    s.sum = (u16)min(before + damage / 10, 60000);
    if (has(&t, F_FORCE_FORTIFICATION) && s.sum >= s.threshold * 20 && (!t.fortify_at || passed(now, t.fortify_at))) scale /= 2, t.fortify_at = now + 60000, flare(&t, F_FORCE_FORTIFICATION);

    // An attack that reaches the threshold moves the target. Many attacks here are much smaller
    // than at a table, so small ones that follow each other add up until they reach it.
    int limit = s.threshold * 10, steps = 0;
    if (weapon && has(&by, F_DEVASTATING_ATTACK)) limit = max(limit - (has(&by, F_GREATER_DEVASTATING) ? 100 : 50), 10);
    if (s.step < 5) {
        int single = before < limit && s.sum >= limit;
        if (!t.window || passed(now, t.pool_until)) t.pool = 0;
        t.pool = (u16)(t.reasons & BY_THRESHOLD ? 0 : min(t.pool + damage / 10, 60000)), t.pool_until = now + t.window * 1000u;
        if (single || (t.window && t.pool >= limit)) {
            t.pool = 0;
            if (has(&t, F_MILITARY_TRAINING) && !(t.bits & TL_SPARED)) t.bits |= TL_SPARED, flare(&t, F_MILITARY_TRAINING);
            else {
                steps = 1, t.reasons |= BY_THRESHOLD;
                if (single && s.sum < s.threshold * 10) flare(&t, F_DEVASTATING_ATTACK);
                if (weapon) {
                    if (!ranged && has(&by, F_STUNNING_STRIKE)) steps++, flare(&t, F_STUNNING_STRIKE);
                    if (saber && has(&by, F_WICKED_STRIKE) && s.sum * 2 >= limit * 3) steps += 2, flare(&t, F_WICKED_STRIKE);
                    if (saber && has(&by, F_SEVERING_STRIKE)) steps++, scale = scale / 2, flare(&t, F_SEVERING_STRIKE);
                    if (ranged && has(&by, F_KNOCKDOWN_SHOT)) t.bits |= TL_FELL, flare(&t, F_KNOCKDOWN_SHOT);
                    if (by.bits & TL_ZEAL) steps++, flare(&t, F_INSPIRE_ZEAL);
                    if (has(&by, F_CRIPPLING_STRIKE)) t.more |= TM_SLOW, flare(&t, F_CRIPPLING_STRIKE);
                    if (has(&by, F_WEAKEN_RESOLVE)) add_buff(&t, BY_FEAR, now, has(&by, F_IMPROVED_WEAKEN_RESOLVE) ? 30 : 10, -2, -2, 0, 0), flare(&t, F_WEAKEN_RESOLVE);
                    if (has(&by, F_FORTUNES_FAVOR)) t.owed |= OW_FAVOR, t.owed_to = in->attacker;
                    if (has(&by, F_STELLAR_WARRIOR)) t.owed |= OW_WARRIOR, t.owed_to = in->attacker;
                }
            }
        }
        int aims = (ranged && has(&by, F_DEBILITATING_SHOT)) || has(&by, F_HUNTERS_MARK);
        if (weapon && aims && passed(now, by.still + AIM_MS) && (!t.aimed_at || passed(now, t.aimed_at + NEXT_AIM_MS))) {
            steps++, t.reasons |= BY_AIM, t.aimed_at = now;
            flare(&t, has(&by, F_HUNTERS_MARK) ? F_HUNTERS_MARK : F_DEBILITATING_SHOT);
            if (has(&by, F_LINGERING_DEBILITATION)) t.hold_until = now + 20000, add_buff(&t, BY_HOLD, now, 20, 0, 0, 0, 0);
        }
        if (weapon && has(&by, F_DASTARDLY_STRIKE) && t.bits & TL_OPEN && !(t.reasons & BY_TRICK)) steps++, t.reasons |= BY_TRICK, flare(&t, F_DASTARDLY_STRIKE);
        if (steps) {
            s.step = (u8)min(s.step + min(steps, has(&t, F_RELENTLESS) ? 1 : MOST_STEPS), 5);
            t.moved = now;
            s.recover = now + 6000;  // until the next pulse, which knows the player's setting
            s.flags |= SG_HIT;
        }
    }
    if (weapon && saber && has(&by, F_EXPOSING_STRIKE) && !has(&t, F_UNCANNY_DODGE_1)) t.open_until = now + 3000, flare(&t, F_EXPOSING_STRIKE);

done:;
    CompWrite w = {0, sizeof s, 1, {0}}, w2 = {1, sizeof t, 1, {0}};
    u32 two = 2;
    memcpy(out, &scale, 4);
    memcpy(out + 16, &two, 4);
    memcpy(out + 20, &w, sizeof w);
    memcpy(out + 28, &s, sizeof s);
    memcpy(out + 28 + sizeof s, &w2, sizeof w2);
    memcpy(out + 36 + sizeof s, &t, sizeof t);
    return 0;
}

// Every step: a new set of changes takes the place of the one before it.
EXPORT(kjk_tick) i32 kjk_tick(const StatusStep *in, u32 in_len, StatusEntry *all, u32 out_len)
{
    // The entries of one character follow each other.
    for (u32 i = 0, first = 0; i < in->count; i++) {
        StatusEntry *a = &all[i];
        if (a->bearer != all[first].bearer) first = i;
        if (a->spell != ROUND_SPELL || a->until % 1000 != MARK_MS) continue;
        for (u32 j = first; j < in->count && all[j].bearer == a->bearer; j++) {
            const StatusEntry *b = &all[j];
            if (b->spell == ROUND_SPELL && b->third == a->third && b->until % 1000 == MARK_MS && b->until > a->until) {
                a->until = in->now;
                break;
            }
        }
    }
    return 0;
}

// Every step: vitality and Force points come back over a short time.
EXPORT(kjk_component_tick) i32 kjk_component_tick(const ComponentStep *in, u32 in_len, u8 *out, u32 out_len)
{
    if (in->index != 0) return 0;
    u32 row = sizeof(RowHeader) + in->stride;
    StatDelta *delta = (StatDelta *)(out + in->count * row);
    for (int i = 0; i < in->count; i++) {
        Saga *s = (Saga *)(out + i * row + sizeof(RowHeader));
        if (!s->heal && !s->fp) continue;
        int now = min((int)s->heal, 50), force = max(min((int)s->fp, 50), -50);
        delta[i].vitality = now * 10, delta[i].force = force * 10;
        s->heal = (u16)(s->heal - now), s->fp = (i16)(s->fp - force);
    }
    return 0;
}

// Every step of a body's movement: one who does a move stands where it is. kjk also asks this on
// the machine of a player who joined, so it only knows what all of them know (component 0).
EXPORT(kjk_move_tick) i32 kjk_move_tick(const MoveCtx *in, u32 in_len, MoveOut *out, u32 out_len)
{
    memset(out, 0, sizeof *out);
    out->size = out->writes = sizeof *out;
    out->gravity = out->air = out->speed = 1000;
    const u8 *at = (const u8 *)in + in->comps_at, *end = (const u8 *)in + in_len;
    for (int i = 0; i < in->comps && at + sizeof(CompHeader) <= end; i++) {
        const CompHeader *h = (const CompHeader *)at;
        if (h->index == 0 && h->len == sizeof(Saga)) {
            i32 left = (i32)(((const Saga *)(at + sizeof *h))->hold - (u32)in->now);
            if (left > 0 && left < 6000 && in->grounded) {
                for (int k = 0; k < 2; k++) out->impulse[k] = -in->vel[k];
                out->speed = 250;
            }
        }
        at += sizeof *h + ((h->len + 3) & ~3);
    }
    return 0;
}

EXPORT(kjk_abi_version) u32 kjk_abi_version(void) { return 7; }
EXPORT(io_buffer) u8 *io_buffer(void) { return io; }
