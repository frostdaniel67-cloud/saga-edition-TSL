// The parts of the interface between kjk and a mod that this mod uses. The layouts
// are those of the crate mod_abi in kjk's source code (`kjk mod guide hooks`).
#pragma once
typedef unsigned char u8; typedef signed char i8; typedef unsigned short u16; typedef short i16;
typedef unsigned int u32; typedef int i32; typedef unsigned long long u64;
#define EXPORT(name) __attribute__((export_name(#name), used))
#define SIM(name) __attribute__((import_module("kjk_sim"), import_name(#name)))
#define VIEW(name) __attribute__((import_module("kjk_view"), import_name(#name)))
#define NO_ID 0xFFFFFFFFu

// What the mod remembers about each character. 32 bytes, the most that kjk sends.
typedef struct {
    u8 step;        // the place on the condition track: 0 is normal, 5 is helpless
    u8 flags;       // SG_*
    u16 threshold;  // the damage threshold, in points
    i8 ac, attack, save, damage;  // the changes that run now
    u32 until;      // when those changes end
    u32 recover;    // when the character gets one step better
    u32 wind_at;    // when the second wind is ready again
    u16 heal;       // vitality that still has to come back, in tenths
    i16 fp;         // Force points that still have to come back, in tenths
    u32 hold;       // until when it stands still, because it does a move
    u16 sum;        // the damage of the attack that lands now, in tenths of a point
    u16 sum_at;     // when that attack began (ms, the low 16 bits)
} Saga;
_Static_assert(sizeof(Saga) == 32, "Saga");
enum { SG_PARTY = 1, SG_KNOWN = 2, SG_FLOORED = 4, SG_HIT = 8, SG_SURGE = 16, SG_TALENT = 32, SG_FEAT = 64, SG_POWER = 128 };

// What the talents need to remember. Only the host has it.
#include "feats.h"
enum { BUFFS = 10, FLARES = 4, WAITS = 16, QUEUE = 16 };
typedef struct { u32 until; i8 ac, attack, save, damage; } Buff;
// An ability that a character is about to do, or a blow of it that is about to land.
typedef struct { u32 at, target; u8 act, stage, left, pad; } Move;
typedef struct {
    u32 has[HAS32];       // a bit for each thing of this mod in feats.h
    u16 learns[QUEUE];    // what the player chose while the game was paused: its number plus 1
    Buff buff[BUFFS];     // changes that end after some time
    u8 buff_of[BUFFS];    // the ability of each of them plus 1
    u8 level, read_at;    // the level at which `has` was read, and how often it was not read since
    u32 wait[WAITS];      // abilities that are not ready: the ability plus 1 (high byte) and the second
    u32 still;       // since when the character has not moved
    u32 ran;         // when the character last moved
    u32 open_until;  // the character cannot defend itself well
    u32 hold_until;  // Lingering Debilitation
    u32 asked;       // when the question of the start of the game comes next
    u32 aimed_at;    // when Debilitating Shot last moved the character
    u32 fight_at;    // when the fight of the character began
    u32 stun_until;  // Demand Surrender
    u32 soak_until;  // Damage Reduction 10
    u32 mark_until;  // everybody in the party deals more damage to the character
    u32 block_at, deflect_at, fortify_at;  // when these are ready again
    u32 speed_at;    // when the change of speed has to be made again
    u32 extra_until; // an extra attack in every round
    u32 order_by;    // who used an ability on the character
    u32 owed_to;     // an attacker who gets something back for the last hit
    u8 order;        // that ability plus 1
    u8 owed;         // OW_*
    u8 mark, soaked;
    u8 bits;         // TL_*
    u8 reasons;      // why the attack that lands now has moved the character already
    i8 charisma;
    u8 more;         // TM_*
    u16 flare[FLARES]; // talents that did something to the character: the talent plus 1
    u16 pool;        // small hits that add up to the damage threshold, in tenths of a point
    u32 pool_until;  // when they are forgotten
    u8 window;       // for how many seconds, from the player's setting
    u8 soak;         // how much less damage each attack does until soak_until
    u8 name, asked_name;  // the number of its name in NAMES plus 1
    Move moves[3];
    u32 page_of;     // whom the menus of this player are about
    u32 busy_until;  // a move is running
    u32 moved;       // when it last moved down the condition track
    u32 next_alone;  // when a companion may use the next ability
} Talents;
_Static_assert(sizeof(Talents) == 388, "Talents");
enum { TL_OPEN = 1, TL_DARK = 2, TL_FELL = 4, TL_SPARED = 8, TL_FAITH = 16, TL_ZEAL = 32, TL_DROID = 64, TL_ASKED = 128 };
enum { TM_SABER = 1, TM_SLOW = 2, TM_RUNS = 4, TM_EXTRA = 8, TM_PARTY = 16, TM_MELEE_HIT = 32, TM_FIGHTS = 64, TM_HEARD = 128 };
enum { OW_FAVOR = 1, OW_REDIRECT = 2, OW_WARRIOR = 4 };

// What the rules tell the player's screen. The number is the tag of the notice.
// 1: the talent menu, when a button of it was pressed.
// `slots` are the talent points of each class, and `bonus` the bonus feats. `given` are the feats
// of the game that a class gave by itself, which cost nothing.
typedef struct {
    u32 has[KNOWN32], given[GAME32];
    u8 slots[6], general, classes, level, bab, button, droid;
    u8 bonus[6], feats, powers;  // any feat, and how many Force powers there are to choose in all
    u8 score[6], marks, chosen;  // `marks`: feats of a list of some class that a point for any feat paid for
    u8 party[4];  // who is in the party: 1 the player, 2 somebody without a known name, and from 3 on NAMES; `chosen` is the one of them that the page is about
} Info;
_Static_assert(sizeof(Info) == 116, "Info");
// 2: what became of an ability of the player.
typedef struct { u16 feat, what, seconds, pad; } Said;
enum { SAY_NOT_READY = 1, SAY_FAILED, SAY_WORKED, SAY_NOBODY, SAY_HEALTHY, SAY_NO_SABER };
// 3: what runs on whom, four times a second. A talent, or one of X_*.
typedef struct { u32 who; u16 feat; u8 seconds, bad; } Runs;
enum { MOST_RUNS = 24 };
typedef struct { u32 count; Runs runs[MOST_RUNS]; } Live;
// 4: something just happened to somebody, and it has to be seen.
typedef struct { u32 who, by; u16 feat; u8 what, pad; } Flash;
enum { FLASH_USED = 1, FLASH_ON, FLASH_SAVED, FLASH_PASSIVE };
enum { MOST_FLASHES = 14 };
typedef struct { u32 count; Flash flash[MOST_FLASHES]; } Flashes;
// 5: the page of numbers.
typedef struct { u16 feat; u8 seconds, pad; i8 ac, attack, save, damage; } Effect;
enum { MOST_EFFECTS = 12, ALWAYS = 255 };
typedef struct {
    i16 threshold, defense, saves[3], heal;
    u16 wind;  // seconds until the second wind is ready
    i8 ac, attack, save, damage, words, half;
    u8 step, recover, level, bab, talents, count, feats, powers;
    Effect effect[MOST_EFFECTS];
} Stats;
_Static_assert(sizeof(Stats) == 124, "Stats");

typedef struct { u64 now; u32 attacker, target; i32 damage; u16 spell; u8 source, delivery, type, lasting, comps, r; u32 pad; } DamageCtx;
typedef struct { u32 entity; u16 index, len; } CompHeader;
typedef struct { u32 scale; u32 duration; u16 spell; i16 amount; u8 modifies, of, wanted, pad; } DamageMod;
typedef struct { u16 index, len; u8 op, pad[3]; } CompWrite;
typedef struct { u64 now, inputs; u32 actor, target; u16 tag, len; u32 reserved; } ActionCtx;
typedef struct { u16 kind, flags; u8 seat, r; u16 tag, len, pad; } Notice;
_Static_assert(sizeof(Notice) == 12, "Notice");
typedef struct { u16 mod, tag, len, pad; } NoticeHeader;
typedef struct { u32 who; i32 amount; u32 duration, id; u8 kind, modifies, of, type; } EffectCmd;
typedef struct { u32 len; EffectCmd cmds[8]; } EffectCmds;
typedef struct { u64 now; u32 dt; u16 index, count, stride, r; u32 pad; } ComponentStep;
typedef struct { u64 now; u32 dt, count; } StatusStep;
typedef struct { u64 until; u32 by, id, third; u16 spell; i16 amount; u8 modifies, of, pad[6]; u32 bearer, reserved; } StatusEntry;
_Static_assert(sizeof(StatusEntry) == 40, "StatusEntry");
typedef struct { u32 entity; u16 len, flags; } RowHeader;
typedef struct { i32 vitality, force; } StatDelta;
typedef struct { u32 id; u16 side; u8 faction, pad; } Combatant;
typedef struct { float pos[3], vel[3], yaw, space; u64 combat_until, aware; u32 id, target; i32 hp, max_hp, fp, max_fp;
    u32 flags, cc; float r0, r1; i32 style; u8 b[6]; u16 queue; i32 wait; u64 r; } Actor;
_Static_assert(sizeof(Actor) == 112, "Actor");
typedef struct { u16 item, types; float range; u8 a[14], delivery, wield, enhancement, flags, b[36]; } Weapon;
_Static_assert(sizeof(Weapon) == 64, "Weapon");
typedef struct { u16 kind, flags; u32 caster, target; float at[3]; u16 spell, pad; } CastPower;
_Static_assert(sizeof(CastPower) == 28, "CastPower");
typedef struct { u64 immunity; Weapon weapons[2]; u8 abilities[6]; i8 mods[6]; i16 saves[3], defense; u16 bab, shield, shield_types, form;
    i16 attack_effects, damage_effects; u16 force_resistance; u8 classes[3], levels[3], resist[13]; i8 immune[13];
    u8 level, size, race, good_evil, extra, dex_cap, sneak, dual, close, twf, sup, duel; u16 sheet_flags; u8 flank, threat, wm, mastery;
    i16 defense_base, defense_dex, defense_effects; u16 s1, s2, s3; u64 s4; u32 r[2]; } Sheet;
_Static_assert(sizeof(Sheet) == 248, "Sheet");
typedef struct { u16 kind, flags; u32 actor; u64 expires; i16 ac, attack, save, shield, damage, attacks; u32 r; } RoundMod;
_Static_assert(sizeof(RoundMod) == 32, "RoundMod");
typedef struct { u8 kind, pad[3]; i32 value; u32 len, r; } Setting;
typedef struct { u64 view_ms; float dt, alpha; u32 own, target, count, flags; } Frame;
typedef struct { u32 id, flags; float pos[3], yaw; i32 hp, max_hp, fp, max_fp; u16 anim; u8 faction, p0; u32 p1; } Entity;
_Static_assert(sizeof(Entity) == 48, "Entity");

typedef struct { u16 size, comps_at, cc, motion; u64 now, inputs, feats; float pos[3], vel[3], view[3], floor[3], takeoff, gravity, run; u32 dt, entity; i32 fp, max_fp;
    u16 buttons; u8 holds, grounded; i8 forward, right, up; u8 comps; u32 pad; } MoveCtx;
_Static_assert(sizeof(MoveCtx) == 120, "MoveCtx");
typedef struct { u16 size, writes, notices; u8 claim, p0; float accel[3], impulse[3]; i32 gravity; u32 air, speed, flags; u16 legs, torso; u32 pad; } MoveOut;
_Static_assert(sizeof(MoveOut) == 56, "MoveOut");

// The companions of both games, by their tags. override/sge_do.nss has the same list.
static const char *const NAMES[] = {"ATTON", "BAO-DUR", "MANDALORE", "G0-T0", "HANDMAIDEN", "HK-47", "KREIA", "MIRA", "T3-M4", "VISAS", "HANHARR", "DISCIPLE", "NIMA",
    "BASTILA", "CANDEROUS", "CARTH", "JOLEE", "JUHANI", "MISSION", "ZAALBAR"};
enum { MOST_NAMES = sizeof NAMES / sizeof *NAMES };

static u8 io[4096] __attribute__((aligned(16)));
// Whole words where that is possible, because kjk counts every instruction of a call.
typedef u32 __attribute__((may_alias, aligned(1))) Word;
void *memset(void *d, int c, __SIZE_TYPE__ n)
{
    u8 *p = d;
    u32 four = (u32)(u8)c * 0x01010101u;
    for (; n >= 4; n -= 4, p += 4) *(Word *)p = four;
    while (n--) *p++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n)
{
    u8 *p = d;
    const u8 *q = s;
    for (; n >= 4; n -= 4, p += 4, q += 4) *(Word *)p = *(const Word *)q;
    while (n--) *p++ = *q++;
    return d;
}
__attribute__((unused)) static int max(int a, int b) { return a > b ? a : b; }
__attribute__((unused)) static int min(int a, int b) { return a < b ? a : b; }
