ScriptName OFurniture
; Compile-only stub: the signatures OStimVN.psc calls, copied from OStim NG's own source (GPL-3). Not shipped.
ObjectReference Function FindFurnitureOfType(string Type, ObjectReference CenterRef, float Radius, float SameFloor = 0.0) Global Native
string Function GetFurnitureType(ObjectReference FurnitureRef) Global Native

bool Function IsChildOf(string SuperType, string SubType) Global Native
int Function GetSceneID(ObjectReference FurnitureRef) Global Native
