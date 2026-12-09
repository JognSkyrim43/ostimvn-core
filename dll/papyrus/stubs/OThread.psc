ScriptName OThread
; Compile-only stub: the signatures OStimVN.psc calls, copied from OStim NG's own source (GPL-3). Not shipped.
Function AddMetadata(int ThreadID, string Metadata) Global Native
Function SetMetaString(int ThreadID, string Key, string Value) Global Native

Actor[] Function GetActors(int ThreadID) Global Native
ObjectReference Function GetFurniture(int ThreadID) Global Native
Function ChangeFurniture(int ThreadID, ObjectReference FurnitureRef, string SceneID = "") Global Native
