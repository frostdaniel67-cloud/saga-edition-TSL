// Whether a line about starting over is offered. ScriptParam1 is its place (see sge_new).
#include "sge_new"
int StartingConditional() { return CanDo(GetScriptParameter(1)); }
