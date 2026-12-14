Scriptname OStimVN_Destination extends ObjectReference
{Optional persistent arrival controller. Override in the story mod.}

; The quest has already accepted the source location. Return the actual thread id
; from OStimVN.StartAtDestination with the same arguments, or -1 on failure. The thread may not run yet when that
; returns: poll OStimVN.ThreadState(thread) (-1 = over), not OThread.IsRunning, before sending the cast home.
int Function TravelAndStart(string scriptId, Actor[] actors, string questRun)
	return -1
EndFunction
