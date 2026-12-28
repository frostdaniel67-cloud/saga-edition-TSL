// The talent points. Rules and menu share this, so that they always agree.
//
// A class gives points of its own, and they only buy talents of that class. The game shows a mod
// the levels of three classes. The levels of all the others give points without a name (`general`
// here), and those buy talents of the classes that the character has. Some trees belong to several classes, so a talent does not remember which point
// paid for it: what counts is whether the points can pay for all of the talents together.
#pragma once
#include "feats.h"
enum { KINDS = 6 };  // Jedi, soldier, scout, scoundrel, noble, technician
typedef struct { u8 slots[KINDS], general, classes; } Points;

// How many talents the class points cannot pay for. By the theorem of Hall that is the worst
// group of classes: the talents that only this group can pay for, less the points of the group.
typedef struct { u8 mask[40], count[40]; int kinds; } Owned;
static void own(Owned *o, int mask)
{
    int i = 0;
    while (i < o->kinds && o->mask[i] != mask) i++;
    if (i == o->kinds) { if (i == 40) return; o->mask[i] = (u8)mask, o->count[i] = 0, o->kinds++; }
    o->count[i]++;
}
static int is_talent(int f) { return NEEDS[f].tree < FIRST_GROUP; }
static int is_feat(int f) { return NEEDS[f].tree >= FIRST_GROUP && NEEDS[f].tree < FIRST_LINE; }
static int is_power(int f) { return NEEDS[f].tree >= FIRST_LINE; }
static int knows_of(const Info *who, int f) { return f < 0 || (who->has[f >> 5] >> (f & 31) & 1); }
// A feat of the game that came with a class.
static int is_given(const Info *who, int f) { int g = f - FIRST_FEAT; return g >= 0 && f < FIRST_POWER && who->given[g >> 5] >> (g & 31) & 1; }
static int mask_of(int f) { return is_talent(f) ? TREE_CLASSES[NEEDS[f].tree] : NEEDS[f].bonus; }
static void owned_by(Owned *o, const Info *who, int feats)
{
    memset(o, 0, sizeof *o);
    for (int f = 0; f < ENTRIES; f++) if (knows_of(who, f) && (feats ? is_feat(f) && NEEDS[f].level < 200 && !is_given(who, f) : is_talent(f))) own(o, mask_of(f));
}
static int short_in(const Points *p, const Owned *o, int group)
{
    int n = 0;
    for (int i = 0; i < o->kinds; i++) if (!(o->mask[i] & ~group)) n += o->count[i];
    for (int k = 0; k < KINDS; k++) if (group >> k & 1) n -= p->slots[k];
    return n;
}
static int general_used(const Points *p, const Owned *o)
{
    int most = 0;
    for (int group = 0; group < 1 << KINDS; group++) most = max(most, short_in(p, o, group));
    return most;
}
// The points that are left: of a class (0 to 5), and general ones.
static int general_left(const Points *p, const Owned *o) { return max(p->general - general_used(p, o), 0); }
static int class_left(const Points *p, const Owned *o, int kind)
{
    int used = general_used(p, o), left = p->slots[kind];
    for (int group = 1; group < 1 << KINDS; group++) if (group >> kind & 1) left = min(left, used - short_in(p, o, group));
    return max(left, 0);
}
__attribute__((unused)) static int any_left(const Points *p, const Owned *o)
{
    if (general_left(p, o)) return 1;
    for (int k = 0; k < KINDS; k++) if (p->slots[k] && class_left(p, o, k)) return 1;
    return 0;
}
__attribute__((unused)) static int can_pay(const Points *p, const Owned *o, int mask, int any)
{
    Owned more = *o;
    int before = general_used(p, o);
    own(&more, mask);
    int after = general_used(p, &more);
    return after == before || (after <= p->general && (any || mask & p->classes));
}

// Whether a character can learn something now. A droid has no part in the Force.
static int no_force(const Info *who, int f)
{
    if (!who->droid) return 0;
    if (is_talent(f)) return !(who->classes & 1) && TREE_CLASSES[NEEDS[f].tree] == 1;
    return is_power(f) || f == G_FORCE_SENSITIVE;
}
// A Jedi always feels the Force, also before the game gives the feat for it.
static int has_need(const Info *who, int f) { return knows_of(who, f) || (f == G_FORCE_SENSITIVE && who->classes & 1); }
static int may_learn(const Info *who, int f)
{
    const Need *n = &NEEDS[f];
    return !knows_of(who, f) && who->level >= n->level && who->bab >= n->bab && (n->ability > 5 || who->score[n->ability] >= n->score) && has_need(who, n->first) && has_need(who, n->second) && !no_force(who, f);
}
static Points points_of(const Info *who)
{
    Points p;
    memcpy(p.slots, who->slots, KINDS);
    p.general = who->general, p.classes = who->classes;
    return p;
}
static Points feats_of(const Info *who)
{
    Points p;
    memcpy(p.slots, who->bonus, KINDS);
    p.general = who->feats, p.classes = who->classes;
    return p;
}
// Feats are stricter: a character remembers up to 8 feats of a class list that were bought with a
// point for any feat, so that such a feat never uses up a bonus feat of the class later.
typedef struct { u8 any, bonus[KINDS]; } FeatsLeft;
static int listed(const Info *who)
{
    int n = 0;
    for (int f = 0; f < ENTRIES; f++) if (is_feat(f) && NEEDS[f].bonus && NEEDS[f].level < 200 && knows_of(who, f) && !is_given(who, f)) n++;
    return n;
}
static FeatsLeft feats_left(const Info *who)
{
    FeatsLeft out;
    Points p = feats_of(who);
    Owned o;
    owned_by(&o, who, 1);
    int all = 0, best = -1, used = general_used(&p, &o);
    for (int i = 0; i < o.kinds; i++) all += o.count[i];
    int most = all - used, paid = min(max(listed(who) - who->marks, 0), most), extra = most - paid;
    out.any = (u8)max(p.general - (all - paid), 0);
    for (int k = 0; k < KINDS; k++) {
        out.bonus[k] = p.slots[k] ? (u8)class_left(&p, &o, k) : 0;
        int busy = p.slots[k] - out.bonus[k];
        if (busy > 0 && (best < 0 || busy < p.slots[best] - out.bonus[best])) best = k;
    }
    while (extra > 0 && best >= 0) {
        int n = min(extra, p.slots[best] - out.bonus[best]);
        out.bonus[best] = (u8)(out.bonus[best] + n), extra -= n;
        for (best = KINDS - 1; best >= 0 && p.slots[best] == out.bonus[best]; best--) {}
    }
    return out;
}
// A bonus feat of a class pays first.
__attribute__((unused)) static int bonus_pays(const FeatsLeft *l, int f)
{
    for (int k = 0; k < KINDS; k++) if (mask_of(f) >> k & 1 && l->bonus[k]) return 1;
    return 0;
}
static int powers_left(const Info *who)
{
    int n = who->powers;
    for (int f = 0; f < ENTRIES; f++) if (is_power(f) && knows_of(who, f)) n--;
    return max(n, 0);
}
