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
typedef struct { u8 mask[16], count[16]; int kinds; } Owned;
static void own(Owned *o, int mask)
{
    int i = 0;
    while (i < o->kinds && o->mask[i] != mask) i++;
    if (i == o->kinds) { if (i == 16) return; o->mask[i] = (u8)mask, o->count[i] = 0, o->kinds++; }
    o->count[i]++;
}
static void owned_by(Owned *o, const u32 *known)
{
    memset(o, 0, sizeof *o);
    for (int f = 0; f < FEATS; f++) if (NEEDS[f].tree != 255 && known[f >> 5] >> (f & 31) & 1) own(o, TREE_CLASSES[NEEDS[f].tree]);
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
    for (int group = 1; group < 1 << KINDS; group++) most = max(most, short_in(p, o, group));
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
static int can_pay(const Points *p, const Owned *o, int mask)
{
    Owned more = *o;
    int before = general_used(p, o);
    own(&more, mask);
    int after = general_used(p, &more);
    return after == before || (after <= p->general && mask & p->classes);
}

// Whether a character can learn a talent now. A droid has no part in the Force.
static int no_force(const Info *who, int f) { return who->droid && !(who->classes & 1) && NEEDS[f].tree != 255 && TREE_CLASSES[NEEDS[f].tree] == 1; }
static int may_learn(const Info *who, int f)
{
    const Need *n = &NEEDS[f];
#define KNOWS(x) ((x) < 0 || (who->has[(x) >> 5] >> ((x) & 31) & 1))
    return n->tree != 255 && !KNOWS(f) && who->level >= n->level && who->bab >= n->bab && KNOWS(n->first) && KNOWS(n->second) && !no_force(who, f);
#undef KNOWS
}
static Points points_of(const Info *who)
{
    Points p;
    memcpy(p.slots, who->slots, KINDS);
    p.general = who->general, p.classes = who->classes;
    return p;
}
