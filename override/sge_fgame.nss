// What the original Force powers have of their own in this game (see sge_fpow).
int FP_TOLD = 150;          // the first of the ten bits where the rules leave the bonus (FORCE_BITS in src/force.h)
int FP_DICE = 100;          // one die for each level, and at most so many
int FP_CURE = 5;            // what Heal, Improved Heal and Master Heal add to the level, Wisdom and Charisma
int FP_HEAL = 15;
int FP_INSANITY = 18;       // seconds
int FP_WHIRLWIND = 12;
int FP_BEAM_SHOCK = 2066;
int FP_BEAM_STUN_DROID = 2065;
int FP_BEAM_STORM = 2061;
int FP_BLACKOUT = 21;       // seconds of Affliction, or 0 for as long as nobody cures it
int FP_PLAGUE = 12;

// The Force forms and the lightsaber forms.
int FpFormBonus() { if (IsFormActive(OBJECT_SELF, FORM_FORCE_IV_MASTERY)) return 2; return 0; }
int FpFormNeeds(object oWho)
{
    if (IsFormActive(oWho, FORM_SABER_II_MAKASHI) || IsFormActive(oWho, FORM_FORCE_I_FOCUS)) return 2;
    if (IsFormActive(oWho, FORM_SABER_VI_NIMAN)) return 1;
    if (IsFormActive(oWho, FORM_SABER_VII_JUYO) || IsFormActive(oWho, FORM_FORCE_IV_MASTERY)) return -4;
    return 0;
}
int FpFormDamage(int nDamage)
{
    if (IsFormActive(OBJECT_SELF, FORM_FORCE_I_FOCUS)) return nDamage + 3;
    if (IsFormActive(OBJECT_SELF, FORM_FORCE_II_POTENCY)) return nDamage + nDamage * 30 / 100;
    return nDamage;
}
float FpFormTime(float fTime) { if (IsFormActive(OBJECT_SELF, FORM_FORCE_IV_MASTERY)) return fTime * 1.5; return fTime; }
// Evasion: a power that misses deals no damage at all.
int FpEvades(object oWho) { return GetHasFeat(125, oWho); }
// Somebody whom a whirlwind or a push cannot move.
int FpStands(object oWho)
{
    int n = GetAppearanceType(oWho);
    return n == 182 || n == 183 || n == 640 || n == 657 || GetTag(oWho) == "Calo082";
}

// Droid powers set off mines: Stun Droid the weakest, Disable Droid the next, and Destroy Droid strong ones.
int FpIsMine(object oMine, int nRank)
{
    if (GetObjectType(oMine) != OBJECT_TYPE_TRIGGER || !GetIsTrapped(oMine)) return FALSE;
    int n = GetTrapBaseType(oMine);
    int nHas = 0;
    if (n == 0 || n == 3 || n == 6 || n == 9 || n == 14) nHas = 1;
    if (n == 1 || n == 4 || n == 7 || n == 10 || n == 15) nHas = 2;
    if (n == 17 || n == 19 || n == 21 || n == 23 || n == 25) nHas = 3;
    return nHas > 0 && nHas <= nRank;
}
void FpBlow(object oMine) { AssignCommand(oMine, ExecuteScript("k_trp_generic", oMine)); DetonateMine(oMine); }
int FpShares(object oWho) { return GetHasFeat(FEAT_FORCE_CHAIN, oWho); }  // Force Chain
