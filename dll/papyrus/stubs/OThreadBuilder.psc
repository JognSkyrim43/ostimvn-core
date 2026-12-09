ScriptName OThreadBuilder
; Compile-only stub: the signatures OStimVN.psc calls, copied from OStim NG's own source (GPL-3). Not shipped.
int Function Create(Actor[] Actors) Global Native
Function SetDominantActors(int BuilderID, Actor[] Actors) Global Native
Function SetFurniture(int BuilderID, ObjectReference FurnitureRef) Global Native
Function SetStartingAnimation(int BuilderID, string Animation) Global Native
Function UndressActors(int BuilderID) Global Native
Function NoAutoMode(int BuilderID) Global Native
Function SetDuration(int BuilderID, float Duration) Global Native
Function NoPostDialogue(int BuilderID) Global Native
Function NoUndressing(int BuilderID) Global Native
Function NoFurniture(int BuilderID) Global Native
Function SetMetadataCSV(int BuilderID, string Metadata) Global Native
int Function Start(int BuilderID) Global Native
Function Cancel(int BuilderID) Global Native
