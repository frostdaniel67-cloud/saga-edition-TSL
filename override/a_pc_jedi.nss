// Kreia gives the player a prestige class. This is the script of the original game, and it
// also tells the class menu about it. Nobody gets a second prestige class.
#include "sge_inc"

void main()
{
    object oPC = GetFirstPC();
    int nPlace;
    int nRow;
    switch (GetScriptParameter(1))
    {
        case 0: nRow = 11; nPlace = 8; break;
        case 1: nRow = 13; nPlace = 10; break;
        case 2: nRow = 12; nPlace = 9; break;
        case 3: nRow = 14; nPlace = 11; break;
        case 4: nRow = 16; nPlace = 13; break;
        case 5: nRow = 15; nPlace = 12; break;
        default: return;
    }
    if (HeldOf(oPC, 8, 13)) return;
    AddMultiClass(nRow, oPC);
    Note(oPC, nPlace);
}
