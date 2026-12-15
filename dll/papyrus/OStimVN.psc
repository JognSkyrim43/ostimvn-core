ScriptName OStimVN Hidden
{OStim VN's API for story mods (docs/api.md). Needs OStim Standalone (OThreadBuilder, OThread, OFurniture).
 OStim VN acts only on scenes started through this API (Start, StartScript...); other scenes get no overlay and no
 story unless the player sets Show = all in OStimVN.ini.
 Script ids are the ids in the script packs (Data/OStimVN/scripts/<pack>/*.json). A story id (a main script) stands for
 the story and its pairing versions (`versionOf`); the version that fits the actors plays (docs/versions.md).
 Reason keys from CheckScript: "" (can play), "unknown-script", "invalid" (a broken versionOf or pairing), "cast",
 "actors" (no version takes this many actors; without a pairing, the start scene has another count), "sexes" (the actors don't fit any version: their OStim actor types,
 npc or a creature type, or their sexes), "requirements" (OStim says no order of the actors fulfils the start scene's
 actor requirements, so it would drop that scene), "pending" (the version has a pairing and the load-time scene check hasn't
 run yet), "busy" (an actor is already in an OStim thread), "scenes" (a scene doesn't fit the version's pairing), "quest",
 "global", "not-follower", "rank", "item", "hour", "flags", "nearby", "condition", "no-bed" (or "no-<furniture type>"),
 "test" (a dev test script: only the OSVCall console command starts it). Failures are also logged to OStimVN.log.}

; ---------------------------------------------------------------------------------------------------------------------
; Starting a scene
; ---------------------------------------------------------------------------------------------------------------------

; Start a thread you built with OStim's OThreadBuilder as OStim VN's, playing this script (a version id plays that
; version as is; no version choice here, the actors keep your order). Use it in place of OThreadBuilder.Start.
; scriptId "" starts it with no script: a story with trigger "scene" whose start scene the thread starts in may pick it,
; else the panel offers the stories with trigger "manual" (Play).
; OStim VN sets the builder's thread metadata to "osv:script=<id>" (OStim stores it in lower case), "ostimnet:ignore", plus extraMetadata
; (a comma-separated list) before OThreadBuilder.Start: it replaces metadata you set on the builder, so pass yours here.
; Give the builder a starting animation (SetStartingAnimation): without one OStim may ask its own questions, among them
; "add actors?" (a list of nearby people), and a third actor breaks a two-person story (docs/api.md section 5).
; Returns the thread id, or -1 (OStim refused, or the script is unknown; the builder is then cancelled).
int Function Start(int builderID, string scriptId, string extraMetadata = "") global
	return StartManaged(builderID, scriptId, extraMetadata, "")
EndFunction

; A quest launch already has a run ID. Direct starts get their own ID here.
int Function StartManaged(int builderID, string scriptId, string extraMetadata, string questRun) global
	if scriptId != "" && !HasScript(scriptId)
		Log("OStimVN.Start: no script '" + scriptId + "'")
		OThreadBuilder.Cancel(builderID)
		return -1
	endif
	string meta = "osv"
	if scriptId != ""
		meta = "osv:script=" + scriptId
	endif
	meta += ",ostimnet:ignore"   ; asks OStimNet (with its opt-out, docs/api.md section 5) to leave the thread alone
	if extraMetadata != ""
		meta += "," + extraMetadata
	endif
	; not while the player is loading into a cell (green void / hang): wait up to ~10 s for the cell and the cast's 3D, else refuse
	string blocked = StartBlocker(scriptId)
	int ticks = 0
	while blocked != "" && ticks < 100
		Utility.Wait(0.1)
		ticks += 1
		blocked = StartBlocker(scriptId)
	endwhile
	if blocked != ""
		StartRefused(scriptId, questRun, blocked)
		OThreadBuilder.Cancel(builderID)
		return -1
	endif
	string runId = SetPendingScript(scriptId, questRun)
	if runId == ""
		OThreadBuilder.Cancel(builderID)
		return -1
	endif
	bool watch = scriptId != "" && IsWatchScript(scriptId)
	OThreadBuilder.SetMetadataCSV(builderID, meta + ",osv:run=" + runId)
	int threadId = OThreadBuilder.Start(builderID)
	if threadId < 0
		ClearPendingScript(runId)
		Log("OStimVN.Start(" + scriptId + "): OStim refused the start")
	elseif watch
		; OStim copies its CSV tags during migration. Per-thread string metadata stays with the NPC thread.
		OThread.SetMetaString(threadId, "osv:watch", "true")
		; an NPC thread sends no event to OStim VN's DLL: OStim gives the id at once, the DLL takes the thread over from here
		BindWatch(threadId, runId)
	endif
	return threadId
EndFunction

; Move a player cast before starting a story or after its thread has released everyone.
; Slot zero is the player. The owner keeps one persistent return marker per slot.
; A failed move may be partial. Keep the markers and call again with returning = true.
bool Function TravelCast(Actor[] cast, ObjectReference[] marks, bool returning = false) global
	if !cast || !marks || cast.Length == 0 || cast.Length != marks.Length || cast[0] != Game.GetPlayer() || !marks[0]
		return false
	endif
	Cell destination = marks[0].GetParentCell()
	if !destination
		return false
	endif
	int i = 0
	while i < cast.Length
		Actor who = cast[i]
		if who
			if !marks[i] || marks[i].GetParentCell() != destination || OActor.IsInOStim(who)
				return false
			endif
			if !returning && (who.GetParentCell() != cast[0].GetParentCell() || who.IsDead() || who.IsDisabled() || who.IsInCombat() || who.GetSitState() || who.GetSleepState() || !who.Is3DLoaded())
				return false
			endif
		endif
		i += 1
	endwhile
	; Move the player last so the destination loads with the rest of the cast.
	i = cast.Length
	while i > 0
		i -= 1
		if cast[i]
			cast[i].MoveTo(marks[i])
		endif
	endwhile
	int retries = 60
	while retries > 0
		i = 0
		while i < cast.Length && (!cast[i] || (cast[i].GetParentCell() == destination && (returning || cast[i].Is3DLoaded())))
			i += 1
		endwhile
		if i == cast.Length
			return true
		endif
		Utility.Wait(0.1)
		retries -= 1
	endwhile
	return false
EndFunction

; Build the thread from the script's own `setup` (positions, dominant, furniture, undress, auto) and start it, with the
; player. scriptId is a story (its version that fits the actors plays; they are ordered for it) or one version.
; A watch story ("watch": true, docs/api.md section 12) is an NPC-only scene the player watches: actors are its NPCs
; or creatures (the player is not added). Any other story needs the player: includePlayer = false returns -1.
; A solo story (the player alone): actors = None.
; Returns the thread id, or -1 (the reason is in OStimVN.log).
int Function StartScript(string scriptId, Actor[] actors, bool includePlayer = true) global
	if !includePlayer && !IsWatchScript(scriptId)
		Log("OStimVN.StartScript(" + scriptId + "): includePlayer = false is only for watch stories (a scene without the player gets no other story)")
		return -1
	endif
	return StartQuestScript(scriptId, actors, "")
EndFunction

; Start a watch story with these NPCs / creatures (docs/api.md section 12). The player watches: the camera films them
; like a player's scene, and the page shows the story with the player's lines as thoughts and choices.
; Returns the thread id, or -1 (the reason is in OStimVN.log; a story that is not a watch story is refused).
int Function StartWatch(string scriptId, Actor[] actors) global
	if !IsWatchScript(scriptId)
		Log("OStimVN.StartWatch(" + scriptId + "): not a watch story (watch: true)")
		return -1
	endif
	return StartQuestScript(scriptId, actors, "")
EndFunction

; StartWatch with the story's cast found near the player (every non-optional role with a character id).
int Function StartWatchNearby(string scriptId, float radius = 2000.0) global
	string[] ids = CastIds(scriptId)
	Actor[] actors = NearbyCharacters(ids, radius)
	if actors.Length < ids.Length
		Log("OStimVN.StartWatchNearby(" + scriptId + "): the cast is not all near")
		return -1
	endif
	return StartWatch(scriptId, actors)
EndFunction

; Direct starts. Quest starts come from the DLL (QuestStarts.cpp Play): it calls StartAtDestination, or a story's
; destination controller (osv.destination.<story>) by its own script, not by a cast here: the VM finds a bound script
; only by its exact name, so `Game.GetForm(id) as OStimVN_Destination` is None on a ref whose script is a subclass.
int Function StartQuestScript(string scriptId, Actor[] actors, string questRun) global
	return StartAtDestination(scriptId, actors, questRun)
EndFunction

; A destination's thread (docs/api.md, "Travel before a player story"): 1 OStim runs it, 0 OStim VN's start of it still
; waits for OStim (the player's thread is id 0 at once but runs only after the dialogue closes and the fade: seconds),
; -1 it ended or never started. Poll this, not OThread.IsRunning, to know when a visit's story is over.
int Function ThreadState(int threadId) global native

; Complete a pending start without dispatching its travel hook again. A story routed to a destination had all but its
; furniture checked before the travel; the full check (furniture near the cast) runs here, after it.
int Function StartAtDestination(string scriptId, Actor[] actors, string questRun) global
	ObjectReference preferred = TakeNextFurniture()   ; one start only, whatever happens to it
	string why = CheckScript(scriptId, actors)
	if why != ""
		Log("OStimVN.StartScript(" + scriptId + "): can't play: " + why)
		DestinationRefused(scriptId, questRun, why)   ; a destination's run: logged and notified once, then backs off
		return -1
	endif
	string version = FurnishedVersion(scriptId, actors)   ; the version that plays, its required furniture near
	if questRun != "" && version != ""
		if !RememberQuestVersion(questRun, version)
			return -1
		endif
	endif
	bool watch = IsWatchScript(version)
	Actor[] ordered = OrderActors(version, actors, !watch)
	if version == "" || ordered.Length == 0
		Log("OStimVN.StartScript(" + scriptId + "): the actors don't fit the cast")
		return -1
	endif
	int b = OThreadBuilder.Create(ordered)
	if b < 0
		Log("OStimVN.StartScript(" + scriptId + "): OStim refused an actor")
		return -1
	endif
	Actor[] dominant = DominantActors(version, ordered)
	if dominant.Length > 0
		OThreadBuilder.SetDominantActors(b, dominant)
	endif
	ObjectReference furnitureRef = None
	string useType = FurnitureType(version)
	string actualType = ""
	bool furnitureRequired = RequiredFurniture(version) != ""
	string preferredNote = ""
	if useType != ""
		; the caller's own furniture (SetNextFurniture), when it fits and is free: no search, no line-of-sight check
		if preferred
			string prefWhy = PreferredFurnitureProblem(preferred, useType, FurnitureSearchCenter(ordered), FurnitureRadius(version))
			if prefWhy == ""
				furnitureRef = preferred
				preferredNote = " (the caller's furniture)"
			else
				Log("OStimVN.StartScript(" + version + "): the caller's furniture " + preferred + " is not used: " + prefWhy + "; searching")
			endif
		endif
	endif
	if useType != "" && !furnitureRef
		; optional furniture ("Snap to nearby bed if free"): only on the same floor, as OStim's own bed search
		float sameFloor = 0.0
		if !furnitureRequired
			sameFloor = 96.0
		endif
		furnitureRef = FindFurnitureNearOnFloor(useType, ordered, FurnitureRadius(version), sameFloor)
	endif
	if furnitureRef
		OThreadBuilder.SetFurniture(b, furnitureRef)
		actualType = OFurniture.GetFurnitureType(furnitureRef)
	else
		OThreadBuilder.NoFurniture(b)   ; no "use bed?" question
	endif
	; Always a starting scene: without one OStim asks who the player plays and offers to add nearby actors (its "add
	; actors at start" option), and a third actor breaks a two-person story. OStim's own setting is left alone.
	string startScene = StartSceneOf(version)
	string authoredStart = startScene
	if startScene == "" || !StartSceneFitsFurniture(startScene, actualType)
		startScene = FallbackStartScene(ordered, furnitureRef)
	endif
	if useType != ""
		; one line per start: where the story plays (docs/api.md section 5, "Furniture")
		string where = "on the floor: no free " + useType + " in sight within " + FurnitureRadius(version) + " on this floor"
		if furnitureRequired
			where = "no " + useType + " within " + FurnitureRadius(version)
		elseif !furnitureRef
			; OStim's own pick (nearest free, walls not counted), to tell a bed out of sight from no bed at all
			ObjectReference hidden = OFurniture.FindFurnitureOfType(useType, FurnitureSearchCenter(ordered), FurnitureRadius(version), 96.0)
			if hidden
				where = where + " (" + OFurniture.GetFurnitureType(hidden) + " " + hidden + " is out of sight)"
			endif
		endif
		if furnitureRef
			where = "on " + actualType + " " + furnitureRef + preferredNote
		endif
		string opening = "opening " + startScene
		if authoredStart != "" && authoredStart != startScene
			opening = opening + " (" + authoredStart + " doesn't fit there)"
		endif
		Log("OStimVN.StartScript(" + version + "): furniture " + useType + ", radius " + FurnitureRadius(version) + ": " + where + "; " + opening)
	endif
	if startScene == "" || (useType != "" && furnitureRequired && !furnitureRef)
		OThreadBuilder.Cancel(b)
		Log("OStimVN.StartScript(" + version + "): no compatible opening for the ordered actors and furniture")
		string missing = MissingAnimations(version)
		if missing != ""
			Debug.Notification("No starting animation. Check " + missing + ".")
		endif
		return -1
	endif
	OThreadBuilder.SetStartingAnimation(b, startScene)
	if !SetupFlag(version, "undress", true)
		OThreadBuilder.NoUndressing(b)
	elseif SetupFlag(version, "undress", false)
		OThreadBuilder.UndressActors(b)
	endif
	; The DLL pauses auto mode when it binds a watch. The builder flag would also forbid resuming it when the watcher leaves.
	if !watch && !SetupFlag(version, "auto", true)
		OThreadBuilder.NoAutoMode(b)
	endif
	if !SetupFlag(version, "postDialogue", true)
		OThreadBuilder.NoPostDialogue(b)
	endif
	if watch
		OThreadBuilder.SetDuration(b, WatchMinutes(version) * 60.0)   ; OStim's NPC threads end after 5 minutes by default
	endif
	return StartManaged(b, version, "", questRun)
EndFunction

; A start scene for a script whose beats name none: what OStim itself would pick (an "intro", else an "idle" scene for
; these actors on this furniture, by OStim's own library), so OStim gets a starting scene and asks nothing. "" if none.
string Function FallbackStartScene(Actor[] actors, ObjectReference furnitureRef) global
	string furnType = ""
	if furnitureRef
		furnType = OFurniture.GetFurnitureType(furnitureRef)
	endif
	string pick = OLibrary.GetRandomFurnitureSceneWithSceneTag(actors, furnType, "intro")
	if pick == ""
		pick = OLibrary.GetRandomFurnitureSceneWithSceneTag(actors, furnType, "idle")
	endif
	return pick
EndFunction

; StartScript with up to four actors (None is skipped), e.g. from a dialogue fragment: StartScriptWith("id", akSpeaker)
int Function StartScriptWith(string scriptId, Actor a1, Actor a2 = None, Actor a3 = None, Actor a4 = None) global
	return StartScript(scriptId, OActorUtil.ToArray(a1, a2, a3, a4))
EndFunction

; StartScript with the script's cast found near the player (every non-optional role with a character id).
int Function StartScriptNearby(string scriptId, float radius = 2000.0) global
	string[] ids = CastIds(scriptId)
	Actor[] actors = NearbyCharacters(ids, radius)
	if actors.Length < ids.Length
		Log("OStimVN.StartScriptNearby(" + scriptId + "): the cast is not all near")
		return -1
	endif
	return StartScript(scriptId, actors)
EndFunction

; ---------------------------------------------------------------------------------------------------------------------
; Requirements
; ---------------------------------------------------------------------------------------------------------------------

; "" when the story (or that version) can play with these actors (the player is added), else the failing
; requirement's key. For a story with versions it is the reason of the version that got furthest.
string Function CheckScript(string scriptId, Actor[] actors) global
	string why = CheckScriptGame(scriptId, actors)
	if why != ""
		return why
	endif
	if FurnishedVersion(scriptId, actors) == ""
		return "no-" + RequiredFurniture(PickVersion(scriptId, actors, true))
	endif
	return ""
EndFunction

; The version that plays with these actors and whose required furniture (requires.furniture, or setup.furniture with
; "required": true) is near, within that version's own radius: when the first version's furniture is missing, the next
; version that fits is tried. "" when none has its furniture near.
string Function FurnishedVersion(string scriptId, Actor[] actors) global
	string except = ""
	int tries = 0
	while tries < 16
		string version = PickVersionExcept(scriptId, actors, true, except)
		if version == ""
			return ""
		endif
		string needType = RequiredFurniture(version)
		if needType == "" || FindFurnitureNear(needType, actors, FurnitureRadius(version))
			return version
		endif
		except = except + version + ","
		tries += 1
	endwhile
	return ""
EndFunction

; CheckScript with the script's cast found near the player; "nearby" when someone in it isn't.
string Function CheckScriptNearby(string scriptId, float radius = 2000.0) global
	string[] ids = CastIds(scriptId)
	Actor[] actors = NearbyCharacters(ids, radius)
	if actors.Length < ids.Length
		return "nearby"
	endif
	return CheckScript(scriptId, actors)
EndFunction

bool Function CanPlay(string scriptId, Actor[] actors) global
	return CheckScript(scriptId, actors) == ""
EndFunction

; The nearest bed OStim can use, or None.
ObjectReference Function FindBed(ObjectReference center, float radius = 1500.0) global
	return OFurniture.FindFurnitureOfType("bed", center, radius)
EndFunction

; Furniture of an OStim type ("bed", ...) near the first of the actors that is not the player, or near the player.
; OStim returns the nearest free one (not disabled, in use or in another scene); "bed" includes its subtypes (single
; and double beds, bedrolls).
ObjectReference Function FindFurnitureNear(string type, Actor[] actors, float radius = 1500.0) global
	return FindFurnitureNearOnFloor(type, actors, radius, 0.0)
EndFunction

; FindFurnitureNear within sameFloor height of that actor (0.0: any height). With sameFloor > 0 (the optional bed,
; "Snap to nearby bed if free") only furniture that actor can see counts (FurnitureInSight): the radius alone reaches
; through walls into the next room. The nearest one in sight of the type that is free (not in use or reserved, not in
; a scene) wins.
ObjectReference Function FindFurnitureNearOnFloor(string type, Actor[] actors, float radius, float sameFloor) global
	Actor center = FurnitureSearchCenter(actors)
	if sameFloor <= 0.0
		return OFurniture.FindFurnitureOfType(type, center, radius, sameFloor)
	endif
	ObjectReference[] seen = FurnitureInSight(center, radius, sameFloor)
	int i = 0
	while i < seen.Length
		ObjectReference ref = seen[i]
		if ref && OFurniture.IsChildOf(type, OFurniture.GetFurnitureType(ref))
			; in use = someone sits or lies on it. A reservation alone doesn't count: an NPC's own bed is reserved by its
			; sleep package (the T playtest: Colette's bed 116 units away was skipped, the story played on the floor)
			if ref.IsFurnitureInUse(true)
				Log("furniture search: " + ref + " is in use")
			elseif OFurniture.GetSceneID(ref) >= 0
				Log("furniture search: " + ref + " is in another OStim scene")
			else
				return ref
			endif
		endif
		i += 1
	endwhile
	return None
EndFunction

; Why the caller's furniture (SetNextFurniture) can't be used for a story with furniture type `type`, or "" when it can:
; loaded, of that OStim type (or a subtype), free (a reservation alone doesn't count), not in a scene, within radius of
; center. No line-of-sight or floor check: the caller picked it.
string Function PreferredFurnitureProblem(ObjectReference ref, string type, Actor center, float radius) global
	if !ref.Is3DLoaded()
		return "not loaded"
	endif
	string actual = OFurniture.GetFurnitureType(ref)
	if !OFurniture.IsChildOf(type, actual)
		return "its OStim type is '" + actual + "', not " + type
	endif
	if ref.IsFurnitureInUse(true)
		return "in use"
	endif
	if OFurniture.GetSceneID(ref) >= 0
		return "in another OStim scene"
	endif
	if center && center.GetDistance(ref) > radius
		return "farther than " + radius + " from " + center
	endif
	return ""
EndFunction

; The furniture search's center: the first of the actors that is not the player, or the player.
Actor Function FurnitureSearchCenter(Actor[] actors) global
	int i = 0
	while i < actors.Length
		if actors[i] && actors[i] != Game.GetPlayer()
			return actors[i]
		endif
		i += 1
	endwhile
	return Game.GetPlayer()
EndFunction

; ---------------------------------------------------------------------------------------------------------------------
; Then: a story's end that leads on (docs/api.md section 5, "Then")
; ---------------------------------------------------------------------------------------------------------------------

; OStimVN.dll calls it when a story ends on a beat with `then`. The same thread moves to furniture of furnType near the
; actors (preferred first, when it is loaded, free and within radius) and starts there in startScene (or what OStim
; would pick), with OStim's own ChangeFurniture: OStim fades out, places the actors on the furniture and fades in (with
; its "use fades" setting on). The actors keep their clothes as they are; undress = true undresses them first.
; Returns the scene the thread moves to ("*" when OStim picks it), "same" when they stay (no furnType, or they are on
; such furniture already), "" when no such furniture is near (OStimVN.dll then plays the fallback story or ends).
string Function ChainMove(int threadId, string furnType, ObjectReference preferred, float radius, string startScene, bool undress) global
	Actor[] actors = OThread.GetActors(threadId)
	ObjectReference current = OThread.GetFurniture(threadId)
	ObjectReference target = None
	if furnType != "" && current && OFurniture.GetFurnitureType(current) == furnType
		furnType = ""   ; on such furniture already
	endif
	if furnType != ""
		if preferred && preferred.Is3DLoaded() && !preferred.IsDisabled() && !preferred.IsFurnitureInUse() && OFurniture.GetFurnitureType(preferred) != "" && preferred.GetDistance(Game.GetPlayer()) <= radius
			target = preferred
		else
			target = FindFurnitureNear(furnType, actors, radius)
		endif
		if !target
			Log("OStimVN.ChainMove(" + threadId + "): no " + furnType + " within " + radius)
			return ""
		endif
	endif
	if undress
		int i = 0
		while i < actors.Length
			OActor.Undress(actors[i])
			i += 1
		endwhile
	endif
	if !target || target == current
		return "same"
	endif
	if startScene == ""
		startScene = FallbackStartScene(actors, target)
	endif
	OThread.ChangeFurniture(threadId, target, startScene)
	if startScene == ""
		return "*"
	endif
	return startScene
EndFunction

; ---------------------------------------------------------------------------------------------------------------------
; Natives
; ---------------------------------------------------------------------------------------------------------------------

bool Function HasScript(string scriptId) global native
bool Function IsWatchScript(string scriptId) global native            ; a watch story (NPC-only scene the player watches, docs/api.md section 12)
Function BindWatch(int threadId, string runId) global native          ; internal: StartManaged hands an NPC thread over to the DLL
float Function WatchMinutes(string scriptId) global native            ; a watch story's thread duration in minutes (setup.duration)
; Animation availability for this exact id without actors. "" is ready; see docs/api.md for the other results.
string Function ScriptStatus(string scriptId) global native
string Function GetPlayingScript() global native                      ; the player's running scene's script (the version that plays), or ""
; The version of this story (its id or any of its versions' ids) that plays now, or "". The ModEvents (OSV_ScriptStart,
; OSV_Beat, OSV_Choice, OSV_Back, OSV_ScriptEnd) carry the version id; GetScriptStory gives its story.
string Function GetScriptVersion(string scriptId) global native
string Function GetScriptStory(string scriptId) global native        ; a version's main script id; a main script's own id; "" if unknown
; The version of the story that would play with these actors (the player is added unless includePlayer is false), or "".
string Function PickVersion(string scriptId, Actor[] actors, bool includePlayer = true) global native
; PickVersion leaving out the versions in exceptIds (comma separated), e.g. one whose required furniture is not near.
string Function PickVersionExcept(string scriptId, Actor[] actors, bool includePlayer, string exceptIds) global native
; One line in OStimVN.log (Documents\My Games\Skyrim Special Edition\SKSE).
Function Log(string msg) global native
; Furniture center can see (a clear line from its eyes, no wall or door on the way) within radius and, with sameFloor
; > 0, within that height of it, nearest first. Any furniture: check its OStim type and that it is free yourself.
ObjectReference[] Function FurnitureInSight(Actor center, float radius, float sameFloor = 0.0) global native

; The furniture the next story start uses (StartScript, StartScriptWith, StartScriptNearby, StartQuestScript,
; StartAtDestination), when the story has furniture (setup.furniture) and this reference fits its type, is loaded, free
; and within the story's furniture radius: no search and no line-of-sight check. Else the start searches as usual and
; logs why. It applies to the very next start only (taken at its beginning, whatever happens to it). None clears it.
Function SetNextFurniture(ObjectReference furniture) global native
ObjectReference Function TakeNextFurniture() global native

; Characters by id ("Skyrim.esm|0A2C8E", as on the Characters page) within radius of the player.
Actor[] Function NearbyCharacters(string[] characterIds, float radius = 2000.0) global native
string Function CharacterId(Actor akActor) global native

; Queue the named {"on":"script","event":"..."} start in quests.json. True means queued.
bool Function FireQuestEvent(string packFolder, string eventName) global native

; Flags: saved with the game (SKSE co-save). Scripts change them with `sets`; requires.flags reads them.
int Function GetFlag(string key) global native
Function SetFlag(string key, int value) global native
; Read the immutable payload delivered as strArg of OSV_ScriptResult.
int Function GetRunResultFlag(string payload, string key, int fallback = 0) global native
string Function GetRunResultInfo(string payload, string field) global native
; Flags are global: every story reads and sets the same flags (name them after your mod). Only the last choice is per
; story, shared by its versions.
; The last choice the player made in a story (any of its versions): "<beat>:<choice index>", or "".
string Function GetLastChoice(string scriptId) global native

; The MCM (OStimVN.esp, script OStimVN_MCM; docs/player-guide.md "Settings"). OStimVN.dll keeps the settings: it reads
; SKSE\Plugins\OStimVN.ini, then the MCM's files (MCM\Config\OStimVN\settings.ini, MCM\Settings\OStimVN.ini) on top.
; One MCM value changed: asId as MCM Helper names it ("iTextSize:Overlay"), asValue its value as text (toggles "1"/"0").
Function MCMSet(string asId, string asValue) global native
; Read OStimVN.ini and the MCM's files again (the MCM calls it on start and on every load).
Function SettingsChanged() global native
string Function StoriesInfo() global native     ; "12 stories in 3 packs"
string Function MissingAnimations(string scriptId = "") global native ; unavailable animation sources, or "" if none
string Function PlayingStory() global native    ; the title of the story that plays now, or ""
string Function CharactersUrl() global native   ; "http://127.0.0.1:8790/characters.html", or "" when the web server is off
bool Function ReloadStories() global native     ; read Data\OStimVN\scripts again
string Function GetVersion() global native      ; OStimVN.dll's version, e.g. "0.9.0"
int Function GetApiVersion() global native      ; the API version for story packs and scripts (docs/api.md section 1), e.g. 1

; Used by the functions above
bool Function RememberQuestVersion(string questRun, string version) global native
string Function SetPendingScript(string scriptId, string questRun) global native
; "" when the player and the story's cast are in an attached cell with 3D loaded and no loading screen or fade, else why not. Instant.
string Function StartBlocker(string scriptId) global native
; the start gave up waiting: logs, fails the quest run and shows a message
Function StartRefused(string scriptId, string questRun, string why) global native
Function DestinationRefused(string scriptId, string questRun, string why) global native
Function ClearPendingScript(string runId) global native
string Function CheckScriptGame(string scriptId, Actor[] actors) global native
Actor[] Function OrderActors(string scriptId, Actor[] actors, bool includePlayer) global native
Actor[] Function DominantActors(string scriptId, Actor[] actors) global native
string Function StartSceneOf(string scriptId) global native
bool Function StartSceneFitsFurniture(string sceneId, string furnitureType) global native
string Function FurnitureType(string scriptId) global native
float Function FurnitureRadius(string scriptId) global native
string Function RequiredFurniture(string scriptId) global native
bool Function SetupFlag(string scriptId, string key, bool defaultValue) global native
string[] Function CastIds(string scriptId) global native
