// What the class menu knows about a character.
//
// The places of the classes in the menu: 0 soldier, 1 scout, 2 scoundrel, 3 noble,
// 4 technician, 5 to 7 the three Jedi, 8 to 10 the light prestige classes and 11 to 13 the
// dark ones. 14 to 18 are soldier to technician for somebody who comes back to that class,
// and 19 to 23 the same for the second time. 24 to 29 are that for the three Jedi.
//
// Scripts only see the first two classes of a character, so the menu writes down the rest:
// SGE_A, SGE_B, SGE_C and SGE_D have a bit for each place, SGE_LAST is the place of the newest
// class plus 1, and SGE_AT is the level at which it was chosen. Each has a number at the
// end that says who it belongs to.

object Who() { return GetPartyMemberByIndex(0); }

string Slot(object oWho)
{
    string sTag = GetStringLowerCase(GetTag(oWho));
    if (sTag == "atton") return "0";
    if (sTag == "baodur") return "1";
    if (sTag == "mand") return "2";
    if (sTag == "g0t0") return "3";
    if (sTag == "handmaiden") return "4";
    if (sTag == "hk47") return "5";
    if (sTag == "kreia") return "6";
    if (sTag == "mira") return "7";
    if (sTag == "t3m4") return "8";
    if (sTag == "visasmarr") return "9";
    if (sTag == "hanharr") return "10";
    if (sTag == "disciple") return "11";
    if (sTag == "hn_p_nima") return "13";
    return "12";
}

// The Exile of KOTOR II is always a Jedi.
int IsExile(object oWho) { return oWho == GetFirstPC(); }

int Bit(int n)
{
    int nBit = 1;
    while (n > 0) { nBit = nBit * 2; n = n - 1; }
    return nBit;
}

string Byte(int nPlace)
{
    if (nPlace < 8) return "SGE_A_";
    if (nPlace < 16) return "SGE_B_";
    if (nPlace < 24) return "SGE_C_";
    return "SGE_D_";
}

// The place of a row of classes.2da from the original game, or -1.
int Place(int nRow)
{
    if (nRow >= 0 && nRow <= 2) return nRow;
    if (nRow == 9) return 4;
    if (nRow >= 3 && nRow <= 5) return nRow + 2;
    if (nRow == 11) return 8;
    if (nRow == 12) return 9;
    if (nRow == 13) return 10;
    if (nRow == 14) return 11;
    if (nRow == 15) return 12;
    if (nRow == 16) return 13;
    return -1;
}

// The place of a class of this mod that somebody can start with, or -1.
int NewPlace(int nRow)
{
    if (nRow == ROW_CLASSES_SGE_NOBLE) return 3;
    return -1;
}

int Held(object oWho, int nPlace)
{
    if (Place(GetClassByPosition(1, oWho)) == nPlace) return TRUE;
    if (Place(GetClassByPosition(2, oWho)) == nPlace) return TRUE;
    return (GetGlobalNumber(Byte(nPlace) + Slot(oWho)) & Bit(nPlace % 8)) != 0;
}

int HeldOf(object oWho, int nFrom, int nTo)
{
    int n;
    for (n = nFrom; n <= nTo; n++) if (Held(oWho, n)) return TRUE;
    return FALSE;
}

// The place of the class that the next level belongs to.
int Newest(object oWho)
{
    int n = GetGlobalNumber("SGE_LAST_" + Slot(oWho));
    if (n > 0) return n - 1;
    n = Place(GetClassByPosition(2, oWho));
    if (n >= 0) return n;
    return Place(GetClassByPosition(1, oWho));
}

// Writes down a class that the character takes now.
void Note(object oWho, int nPlace)
{
    string sWho = Slot(oWho);
    string sByte = Byte(nPlace) + sWho;
    SetGlobalNumber(sByte, GetGlobalNumber(sByte) | Bit(nPlace % 8));
    SetGlobalNumber("SGE_LAST_" + sWho, nPlace + 1);
    SetGlobalNumber("SGE_AT_" + sWho, GetHitDice(oWho));
}

// Whether the next level is already in a class that has no level yet.
int Waiting(object oWho)
{
    if (GetGlobalNumber("SGE_AT_" + Slot(oWho)) == GetHitDice(oWho)) return TRUE;
    int nRow = GetClassByPosition(2, oWho);
    return Place(nRow) >= 0 && GetLevelByClass(nRow, oWho) == 0;
}
