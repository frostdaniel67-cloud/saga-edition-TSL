// The original Force powers as Use the Force checks. The setting "Original Force powers" brings back
// what the game itself has: its own script does the work then, and it also does every power that is not here.
#include "k_inc_force"
#include "sge_fgame"
#include "sge_fpow"

// ---------------------------------------------------------------- The powers that only this game has
// Better or worse attack, damage and Will.
effect FpMorale(int n, int bWorse)
{
    if (bWorse) return EffectLinkEffects(EffectLinkEffects(EffectDamageDecrease(n), EffectAttackDecrease(n)), EffectSavingThrowDecrease(SAVING_THROW_WILL, n));
    return EffectLinkEffects(EffectLinkEffects(EffectDamageIncrease(n), EffectAttackIncrease(n)), EffectSavingThrowIncrease(SAVING_THROW_WILL, n));
}
void FpCheer(int nPower, effect e, int nSeconds, int nVisual)
{
    float fTime = FpTime(nSeconds, FpSelf());
    int n;
    for (n = 0; n < 3; n++)
    {
        object oWho = FpFriend(n);
        if (GetIsObjectValid(oWho) && GetRacialType(oWho) != RACIAL_TYPE_DROID && FpReplaces(oWho, nPower))
        {
            SignalEvent(oWho, EventSpellCastAt(OBJECT_SELF, nPower, FALSE));
            if (nVisual > 0) FpShow(oWho, nVisual);
            FpFor(oWho, e, fTime);
        }
    }
}
// Every enemy around that is no droid: 1 lowers its morale, 2 its attack and Will, 3 takes Force points, 4 screams.
void FpEveryone(int nPower, int nWhat, object oAt, int nShape, float fSize, int bSees, int nMuch, int nIcon, int nVisual, int nSeconds)
{
    location lAt = GetLocation(oAt);
    object oWho = GetFirstObjectInShape(nShape, fSize, lAt, bSees, OBJECT_TYPE_CREATURE);
    while (GetIsObjectValid(oWho))
    {
        if (GetIsEnemy(oWho) && !GetIsDead(oWho) && GetRacialType(oWho) != RACIAL_TYPE_DROID)
        {
            effect e;
            int nAgainst = FP_WILL;
            if (nWhat == 1) e = FpMorale(nMuch, TRUE);
            if (nWhat == 2) e = EffectLinkEffects(EffectAttackDecrease(nMuch), EffectSavingThrowDecrease(SAVING_THROW_WILL, nMuch));
            if (nWhat == 3) e = EffectDamageForcePoints(nMuch);
            if (nWhat == 4)
            {
                nAgainst = FP_FORT;
                e = EffectLinkEffects(EffectAbilityDecrease(ABILITY_STRENGTH, nMuch), EffectAbilityDecrease(ABILITY_DEXTERITY, nMuch));
                e = EffectLinkEffects(e, EffectLinkEffects(EffectAbilityDecrease(ABILITY_CONSTITUTION, nMuch), EffectAbilityDecrease(ABILITY_INTELLIGENCE, nMuch)));
                e = EffectLinkEffects(e, EffectLinkEffects(EffectAbilityDecrease(ABILITY_WISDOM, nMuch), EffectAbilityDecrease(ABILITY_CHARISMA, nMuch)));
            }
            int n = FpTry(oWho, nAgainst, e);
            if (n >= 0)
            {
                if (nWhat == 3)
                {
                    int nTakes = nMuch * FpBetter(n, 50) / 100;
                    nTakes = FpLess(nTakes, GetCurrentForcePoints(oWho));
                    if (nTakes > 0) ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectDamageForcePoints(nTakes), oWho);
                    FP_SUM += nTakes;
                }
                else if (n > 0 && FpReplaces(oWho, nPower))
                {
                    if (nWhat == 4) n = 100;  // more damage is enough
                    FpFor(oWho, SetEffectIcon(e, nIcon), FpTime(nSeconds, n));
                    if (nVisual > 0) FpShow(oWho, nVisual);
                }
                if (nWhat == 4) FpHurtNow(oWho, FpDamage(oWho, FpPercent(FP_D20 + FP_BONUS - FP_NEEDS)), DAMAGE_TYPE_SONIC);
                else FpTell(oWho);
            }
        }
        oWho = GetNextObjectInShape(nShape, fSize, lAt, bSees, OBJECT_TYPE_CREATURE);
    }
}
// Mind Trick and Confusion, for people (1) and for beasts (2). The report of the last fight does not have
// them, because the target must not notice anything.
void FpTrick(object oWho, int nKind, int bConfuses, string sBusy)
{
    if (GetPlotFlag(oWho) || GetRacialType(oWho) == RACIAL_TYPE_DROID || (GetSubRace(oWho) == 2) != (nKind == 2)) return;
    if (bConfuses && (GetTag(oWho) == "vaklu" || GetTag(oWho) == "npc_bralor")) { DisplayFeedBackText(oWho, 1); return; }
    if (bConfuses && GetGlobalNumber(sBusy) != 0) bConfuses = FALSE;  // only one at a time
    effect e;
    if (bConfuses) e = EffectFactionModifier(STANDARD_FACTION_FRIENDLY_1); else e = EffectMindTrick();
    if (GetIsLinkImmune(oWho, e)) { FpResisted(oWho, 1); return; }
    FP_NEEDS = FpDefense(oWho, FP_WILL);
    int n = FpCompare(oWho, FP_WILL, FP_D20);
    if (n == 0 || !FpReplaces(oWho, FP_POWER)) return;
    if (bConfuses) SetGlobalNumber(sBusy, 1);
    else { FaceObjectAwayFromObject(oWho, OBJECT_SELF); FpShow(oWho, 9009); }
    FpFor(oWho, e, FpTime(30, n));
}
void FpRaise(object oWho, int nPoints)
{
    SignalEvent(oWho, EventSpellCastAt(OBJECT_SELF, FP_POWER, FALSE));
    ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectResurrection(), oWho);
    ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectHeal(nPoints), oWho);
    FpShow(oWho, 9008);
}
// The fallen of the party: the nearest one, or all of them.
void FpRevive(int nPoints, int bAll)
{
    if (!IsObjectPartyMember(OBJECT_SELF)) return;
    object oNearest = OBJECT_INVALID;
    int n;
    nPoints = nPoints * FpSelf() / 100;
    for (n = 0; n < 3; n++)
    {
        object oWho = GetPartyMemberByIndex(n);
        if (GetIsObjectValid(oWho) && oWho != OBJECT_SELF && GetRacialType(oWho) != RACIAL_TYPE_DROID && GetCurrentHitPoints(oWho) < 1)
        {
            if (bAll) FpRaise(oWho, nPoints);
            else if (!GetIsObjectValid(oNearest) || GetDistanceBetween(OBJECT_SELF, oWho) < GetDistanceBetween(OBJECT_SELF, oNearest)) oNearest = oWho;
        }
    }
    if (GetIsObjectValid(oNearest)) FpRaise(oNearest, nPoints);
}
// Fury: vitality for each level, saving throws, Strength, attacks, and less Defense.
void FpRage(int nPower, int nRank, int nSeconds)
{
    if (!FpReplaces(OBJECT_SELF, nPower)) return;
    effect e = EffectLinkEffects(EffectFury(), EffectLinkEffects(EffectSavingThrowIncrease(SAVING_THROW_FORT, nRank), EffectSavingThrowIncrease(SAVING_THROW_WILL, nRank)));
    e = EffectLinkEffects(e, EffectLinkEffects(EffectAbilityIncrease(ABILITY_STRENGTH, 2 * nRank), EffectACDecrease(2 * nRank)));
    if (nRank > 1) e = EffectLinkEffects(e, EffectModifyAttacks(nRank - 1));
    e = EffectLinkEffects(e, EffectLinkEffects(EffectImmunity(IMMUNITY_TYPE_PARALYSIS), EffectImmunity(IMMUNITY_TYPE_MOVEMENT_SPEED_DECREASE)));
    float fTime = IntToFloat(nSeconds * FpSelf()) / 100.0;
    FpFor(OBJECT_SELF, SetEffectIcon(e, 81 + nRank), fTime);
    FpFor(OBJECT_SELF, EffectTemporaryHitpoints(nRank * GetHitDice(OBJECT_SELF)), fTime);
}

int FpMore(int nPower, object oWho)
{
    int nLevel = GetHitDice(OBJECT_SELF);
    effect e;
    FpStart(nPower);
    if (nPower == 42) { FpShields(42, SetEffectIcon(FpAgainstEnergy(6, TRUE), 26), 120, FALSE, 1025, 0, 1.0); return TRUE; }
    if (nPower == 40) { FpShields(40, SetEffectIcon(FpAgainstEnergy(12, TRUE), 24), 120, TRUE, 1025, 0, 1.0); return TRUE; }
    if (nPower == 133) { FpShields(133, SetEffectIcon(FpAgainstEnergy(20, TRUE), 104), 120, TRUE, 1025, 0, 1.0); return TRUE; }
    if (nPower >= 135 && nPower <= 137)
    {
        int nMuch = 4;
        if (nPower == 136) nMuch = 8;
        if (nPower == 137) nMuch = 15;
        e = EffectLinkEffects(EffectDamageResistance(DAMAGE_TYPE_BLUDGEONING, nMuch), EffectDamageResistance(DAMAGE_TYPE_PIERCING, nMuch));
        e = EffectLinkEffects(e, EffectDamageResistance(DAMAGE_TYPE_SLASHING, nMuch));
        FpShields(nPower, SetEffectIcon(e, nPower - 71), 30 + 15 * (nPower - 135), FALSE, 1010, 1015, 3.0);
        return TRUE;
    }
    if (nPower == 134) { FpSoothe(15 + 2 * nLevel + GetAbilityModifier(ABILITY_WISDOM) + GetAbilityModifier(ABILITY_CHARISMA), 1019, 2); return TRUE; }
    if (nPower >= 138 && nPower <= 143)
    {
        // Battle Meditation, and 141 to 143 are those of enemies.
        int nRank = nPower - 138;
        int bFoe = nRank > 2;
        int nIcon = nPower - 71;
        int nMuch = 2;
        if (bFoe) { nRank -= 3; nIcon = nPower - 34; }
        if (nRank == 2) nMuch = 4;
        e = FpMorale(nMuch, FALSE);
        if (!bFoe) e = EffectLinkEffects(e, EffectVPRegenModifier(50));
        FpCheer(nPower, SetEffectIcon(e, nIcon), 20, 9000 + nRank);
        if (nRank > 0) FpEveryone(nPower, 1, OBJECT_SELF, SHAPE_SPHERE, 5.0 + 5.0 * IntToFloat(nRank), FALSE, nMuch, nIcon, 9002 + nRank, 20);
        return TRUE;
    }
    if (nPower >= 144 && nPower <= 149) { FpEveryone(nPower, 2, OBJECT_SELF, SHAPE_SPHERE, 15.0, FALSE, nPower - 143, nPower - 74, 0, 45); return TRUE; }
    if (nPower >= 150 && nPower <= 152)
    {
        if (FpReplaces(OBJECT_SELF, nPower)) FpFor(OBJECT_SELF, SetEffectIcon(EffectForceBody(nPower - 150), nPower - 74), FpTime(30, FpSelf()));
        FpShow(OBJECT_SELF, nPower + 8861);
        return TRUE;
    }
    if (nPower == 153)
    {
        if (!GetIsObjectValid(oWho)) return FALSE;
        if (GetRacialType(oWho) == RACIAL_TYPE_DROID) { FpResisted(oWho, 1); return TRUE; }
        int nCost = GetSpellForcePointCost();
        int nTakes = 20;
        if (GetMaxForcePoints(oWho) < 1) nTakes = nCost;
        int n = FpTry(oWho, FP_WILL, EffectDamageForcePoints(nTakes));
        if (n < 0) return TRUE;
        nTakes = FpBetter(nTakes * FpBetter(n, 50) / 100, nCost);
        ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectDamageForcePoints(nTakes), oWho);
        ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectHealForcePoints(nTakes), OBJECT_SELF);
        FpTell(oWho);
        return TRUE;
    }
    if (nPower == 154 || nPower == 155)
    {
        FpEveryone(nPower, 3, OBJECT_SELF, SHAPE_SPHERE, 10.0, FALSE, 20 + 10 * (nPower - 154), 0, 0, 0);
        ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectHealForcePoints(GetSpellForcePointCost() + FP_SUM), OBJECT_SELF);
        return TRUE;
    }
    if (nPower >= 159 && nPower <= 161)
    {
        int nRank = nPower - 158;
        object oAt = OBJECT_SELF;
        int nShape = SHAPE_SPHERE;
        float fSize = 12.0;
        if (nRank < 3) { nShape = SHAPE_SPELLCONE; fSize = 20.0; if (GetIsObjectValid(oWho)) oAt = oWho; }
        FP_AMOUNT = FpFormDamage(d6(1 + 2 * nRank));
        FpShow(OBJECT_SELF, 9004 + nRank);
        FpEveryone(nPower, 4, oAt, nShape, fSize, TRUE, 2 * nRank, 78 + nRank, 0, 30);
        return TRUE;
    }
    if (nPower >= 164 && nPower <= 166) { FpRage(nPower, nPower - 163, 30 + 15 * (nPower - 164)); return TRUE; }
    if (nPower >= 167 && nPower <= 172) { FpCheer(nPower, SetEffectIcon(FpMorale(nPower - 166, FALSE), nPower - 82), 45, 0); return TRUE; }
    if (nPower == 173) { FpRevive(10, FALSE); return TRUE; }
    if (nPower == 174) { FpRevive(25, TRUE); return TRUE; }
    if (nPower == 175) { FpRevive(50, TRUE); return TRUE; }
    if (nPower == 176)
    {
        if (FpReplaces(OBJECT_SELF, 176)) FpFor(OBJECT_SELF, EffectForceSight(), FpTime(20, FpSelf()));
        return TRUE;
    }
    if (nPower == 177)
    {
        if (!GetIsObjectValid(oWho)) return FALSE;
        FP_AMOUNT = FpFormDamage(d10(nLevel));
        int n = FpTry(oWho, FP_FORT, EffectCrush());
        if (n < 0) return TRUE;
        FpFor(oWho, EffectCrush(), 2.0);
        FpHurtIn(1.64, oWho, FP_AMOUNT * FpBetter(n, 50) / 100, DAMAGE_TYPE_ACID);
        DelayCommand(2.0, FpFor(oWho, EffectForcePushed(), 0.1));
        return TRUE;
    }
    if (nPower == 181) { FpTrick(oWho, 1, FALSE, ""); return TRUE; }
    if (nPower == 182) { FpTrick(oWho, 2, FALSE, ""); return TRUE; }
    if (nPower == 200) { FpTrick(oWho, 1, TRUE, "000_Human_Conf_Active"); return TRUE; }
    if (nPower == 184) { FpTrick(oWho, 2, TRUE, "000_Beast_Conf_Active"); return TRUE; }
    if (nPower == 270)
    {
        if (!FpReplaces(OBJECT_SELF, 270)) return TRUE;
        float fTime = FpTime(240, FpSelf());
        FpFor(OBJECT_SELF, SetEffectIcon(EffectImmunity(IMMUNITY_TYPE_POISON), 111), fTime);
        FpFor(OBJECT_SELF, EffectVisualEffect(1015), 3.0);
        FpFor(OBJECT_SELF, EffectVisualEffect(2064), fTime);
        return TRUE;
    }
    return FpCast(nPower, oWho);
}

void main()
{
    if (FpAsBefore() || !FpMore(GetSpellId(), GetSpellTargetObject())) Sp_RunForcePowers();
}
