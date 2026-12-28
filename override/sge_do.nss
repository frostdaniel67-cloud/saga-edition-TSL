// The rules ask for something that only a script can do. They cast this like a power at a
// place: the first number says what, the second how much, and the third for how many seconds.
// The number of a companion in the list NAMES of src/kjk.h, or 0.
int Known(string sTag)
{
    if (sTag == "Atton") return 1;
    if (sTag == "BaoDur") return 2;
    if (sTag == "Mand") return 3;
    if (sTag == "G0T0") return 4;
    if (sTag == "Handmaiden") return 5;
    if (sTag == "HK47") return 6;
    if (sTag == "Kreia") return 7;
    if (sTag == "Mira") return 8;
    if (sTag == "T3M4") return 9;
    if (sTag == "VisasMarr") return 10;
    if (sTag == "Hanharr") return 11;
    if (sTag == "Disciple") return 12;
    if (sTag == "hn_p_nima") return 13;
    if (sTag == "Bastila") return 14;
    if (sTag == "Cand") return 15;
    if (sTag == "Carth") return 16;
    if (sTag == "Jolee") return 17;
    if (sTag == "Juhani") return 18;
    if (sTag == "Mission") return 19;
    if (sTag == "Zaalbar") return 20;
    return 0;
}

void main()
{
    vector vAt = GetPositionFromLocation(GetSpellTargetLocation());
    int nWhat = FloatToInt(vAt.x + 0.5);
    int nMuch = FloatToInt(vAt.y + 0.5);
    float fTime = vAt.z;
    object oTarget = GetSpellTargetObject();
    if (nWhat == 1) ApplyEffectToObject(DURATION_TYPE_TEMPORARY, EffectMovementSpeedIncrease(nMuch), OBJECT_SELF, fTime);
    if (nWhat == 2) ApplyEffectToObject(DURATION_TYPE_TEMPORARY, EffectConcealment(nMuch), OBJECT_SELF, fTime);
    if (nWhat == 3)
    {
        effect eSkill = EffectSkillIncrease(SKILL_PERSUADE, nMuch);
        eSkill = EffectLinkEffects(eSkill, EffectSkillIncrease(SKILL_SECURITY, nMuch));
        eSkill = EffectLinkEffects(eSkill, EffectSkillIncrease(SKILL_COMPUTER_USE, nMuch));
        eSkill = EffectLinkEffects(eSkill, EffectSkillIncrease(SKILL_REPAIR, nMuch));
        ApplyEffectToObject(DURATION_TYPE_TEMPORARY, eSkill, OBJECT_SELF, fTime);
    }
    if (nWhat == 4) ApplyEffectToObject(DURATION_TYPE_TEMPORARY, EffectMovementSpeedDecrease(nMuch), OBJECT_SELF, fTime);
    if (nWhat == 5 && GetIsObjectValid(oTarget) && oTarget != OBJECT_SELF)
        ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectDamage(nMuch, DAMAGE_TYPE_UNIVERSAL), oTarget);
    if (nWhat == 7)
    {
        // The bits of a number, as powers that nobody sees: the second number is the first of their rows.
        int nBits = FloatToInt(vAt.z + 0.5);
        int nRow = nMuch;
        while (nBits > 0)
        {
            if (nBits % 2 == 1) GrantSpell(nRow, OBJECT_SELF);
            nBits = nBits / 2;
            nRow++;
        }
    }
    if (nWhat == 8)
    {
        // Every enemy around, as far as the third number says.
        object oEnemy = GetFirstObjectInShape(SHAPE_SPHERE, fTime, GetLocation(OBJECT_SELF), FALSE, OBJECT_TYPE_CREATURE);
        while (GetIsObjectValid(oEnemy))
        {
            if (GetIsEnemy(oEnemy, OBJECT_SELF) && !GetIsDead(oEnemy)) ApplyEffectToObject(DURATION_TYPE_INSTANT, EffectDamage(nMuch, DAMAGE_TYPE_UNIVERSAL), oEnemy);
            oEnemy = GetNextObjectInShape(SHAPE_SPHERE, fTime, GetLocation(OBJECT_SELF), FALSE, OBJECT_TYPE_CREATURE);
        }
    }
    if (nWhat == 9)
    {
        // A move: the character turns to the enemy.
        if (GetIsObjectValid(oTarget) && oTarget != OBJECT_SELF) SetFacingPoint(GetPosition(oTarget));
    }
    if (nWhat == 10)
    {
        // Who is this? The answer goes the way of an ability (sge_act), as a number that no ability has.
        int nRow = 1 + Known(GetTag(OBJECT_SELF));
        int nBit;
        ApplyEffectToObject(DURATION_TYPE_TEMPORARY, EffectImmunity(45), OBJECT_SELF, 0.5);
        for (nBit = 0; nBit < 9; nBit++)
        {
            if (nRow % 2 == 1) ApplyEffectToObject(DURATION_TYPE_TEMPORARY, EffectImmunity(36 + nBit), OBJECT_SELF, 0.5);
            nRow = nRow / 2;
        }
    }
    if (nWhat == 6) AdjustAlignment(OBJECT_SELF, ALIGNMENT_DARK_SIDE, nMuch);
}
