// The character takes a class. ScriptParam1 is its place in the menu, and ScriptParam2 is
// its row in classes.2da. ScriptParam3 is the feat that says that the character has the class.
#include "sge_inc"

void main()
{
    object oWho = Who();
    int nXP = GetXP(GetFirstPC());
    AddMultiClass(GetScriptParameter(2), oWho);
    Note(oWho, GetScriptParameter(1));
    if (GetScriptParameter(3) > 0) GrantFeat(GetScriptParameter(3), oWho);

    // At the start of a new game the free level stays: one as a Jedi and one in the new class.
    if (GetGlobalNumber("SGE_START")) { SetGlobalNumber("SGE_START", 0); return; }
    // The original game gives the party a free level with a new class. Here it has to wait.
    DelayCommand(0.1, SetXP(GetFirstPC(), nXP));
}
