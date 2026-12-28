// The rules ask for something that only a script can do. They cast this like a power at a
// place: the first number says what, the second how much, and the third for how many seconds.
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
    if (nWhat == 6) AdjustAlignment(OBJECT_SELF, ALIGNMENT_DARK_SIDE, nMuch);
}
