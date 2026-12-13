Scriptname OStimVN_Destination extends ObjectReference
{Optional persistent arrival controller. Override in the story mod.}

; The quest has already accepted the source location. Return the actual thread id
; from OStimVN.StartAtDestination with the same arguments, or -1 on failure.
int Function TravelAndStart(string scriptId, Actor[] actors, string questRun)
	return -1
EndFunction
