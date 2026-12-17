# OStim VN for story mods: the API

What a separate mod uses to build on OStim VN: quest NPCs, dialogue expansions, stories in chapters. The script format
itself is in `ostimvn-studio/docs/reference.md` (every field); the tutorial is `ostimvn-studio/docs/writing-stories.md`, complete packs are in
`ostimvn-studio/docs/recipes.md`, and the doc map is `docs/README.md`. The example mods in `ostimvn-studio/examples/` are listed in section 8.

## 1. Script packs

Scripts ship the way portrait packs do, so mods never overwrite each other:

```
My Lydia Story/                                 the MO2 mod
  OStimVN/scripts/my-lydia-story/
    pack.json                                   { "name": "My Lydia Story", "author": "...", "version": "1.0.0", "api": 1 }
    ch1-the-road.json                           { "<script id>": script, ... }: one or more scripts per file
    ch2-after-the-barrow.json
  Scripts/                                      your Papyrus (.pex), if any
  MyLydiaStory.esp                              your plugin, if any
```

- The DLL loads every pack in `Data/OStimVN/scripts/` when the game starts (`OStimVN.log`: `scripts: N scripts from …`)
  and gives them to the page. Packs load in folder-name order; a script id used twice: the later pack wins, and the
  log says so. Prefix your ids with your mod (`mylydia-ch1`).
- `spec/script.schema.json` describes a pack file; `node ostimvn-studio/tools/check-scripts.js <folder>` checks one.
- **API version.** `pack.json` `"api"` is the lowest OStim VN API version the pack needs (a whole number; missing = 1).
  A pack that needs a newer API than the installed OStim VN is left out, and the log says
  `scripts: pack x needs API 2, this OStim VN has API 1: the pack is left out (update OStim VN)`. The API version grows
  only when the script format, the Papyrus API or the ModEvents gain something packs depend on; within one API version
  there are only additions.
  OStim VN 0.9.0 has API 1; 0.10.0 has API 2; 0.12.0 has API 3. API 2 adds quests made without code (a pack's `quests.json`, section
  7, "Quests"; `ostimvn-studio/docs/quests.md`) and a story's end that leads on to another story (`then`, section 5); a pack with
  either sets `"api": 2`. Papyrus `OStimVN.GetApiVersion()` and the web server's
  `/api/info` (`"api"`) return the version. On your mod page, write "Requires OStim VN 0.9.0+ (API 1)", or for a pack
  with quests or `then`, "Requires OStim VN 0.10.0+ (API 2)". API 3 adds watch stories (`"watch": true`, `leave`, `then.join`,
  `setup.duration`, `StartWatch`; section 12): a pack with one sets `"api": 3` ("Requires OStim VN 0.12.0+ (API 3)").
  API 4 adds the `summon` quest effect for quest starts and story endings (section 7). A pack that uses it sets
  `"api": 4` ("Requires OStim VN 0.14.0+ (API 4)").

## 2. Cast: lines tied to characters

```json
"cast": {
  "lydia": { "id": "Skyrim.esm|0A2C8E", "name": { "en": "Lydia", "ru": "Лидия" } },
  "aela":  { "id": "Skyrim.esm|01A696", "optional": true },
  "guest": { }
}
```

- A role with an `id` is that character (the id the Characters page shows). A role without one is any other actor.
- `who: "lydia"` and `{lydia}` in text resolve by role, wherever OStim put her. `player`, `partner`, `partner2`… and
  `narrator` keep working.
- A role's `name` (optional, a text: a string in the pack's main language or a language map, translated like lines)
  is what the speaker tab and `{lydia}` show for that role. Without it they show the actor's name from the game
  (Lydia's own record name, in the game's language). Use it when the story calls a character something else
  ("Colette" for "Colette Marence") or when a translation needs its own spelling. Packs without it stay valid at API 3.
  The SkyrimNet memory uses it too (English first, like the memory text), for `{lydia}`, `{partner}` and the auto summary.
- A script whose cast doesn't fit the scene's actors doesn't play (`CheckScript` says `"cast"`).
- The fields, the binding order and the id format: `ostimvn-studio/docs/reference.md` section 8.

## 3. When a script plays

**OStim VN acts only on scenes started through its API**: `StartScript` / `StartScriptWith` / `StartScriptNearby`,
`Start` (your own `OThreadBuilder` thread handed over), and the dev console commands `OSVTest` (only with
`[Dev] Commands = 1` in `OStimVN.ini`) / `OSVCall`. A scene the player or another mod starts on its own gets nothing: no overlay, no story (`OStimVN.log`:
`scene start (thread 0): not started through OStim VN, ignored (Show=api)`). Players who want the panel in every scene
set `Show = all` in `OStimVN.ini`; then every player scene gets the overlay, and `"scene"` scripts may start by
themselves in any of them. Only the player's own scene gets the overlay, and a watch story's NPC-only scene (section 12), which the DLL follows through OStim's mod events.

| `trigger` | Plays when |
|---|---|
| `"manual"` (the default) | the scene is OStim VN's and has no story yet: the overlay offers a **Play** button for each such story that can play, highest `priority` first. A mod can also start it (section 4) |
| `"quest"` | only when a mod starts it (section 4) |
| `"scene"` | a scene OStim VN owns with no story yet (`OStimVN.Start(builder, "")`), or any player scene with `Show = all`, **starts** in the start beat's `scene`, the cast fits, a version fits the actors and `requires` pass. When several fit, the highest `priority` wins |
| `"test"` | dev tests only (`tests/packs/ostimvn/osvdev-basic`, `tests/packs/`; their ids start with `osvdev-`): `OSVTest` / `OSVCall` start them; never offered, never auto-started, `CheckScript` from a mod returns `"test"` |

`trigger` can be a list (`["quest", "manual"]`). A script whose beats name no `scene` only adds dialogue and leaves the
OStim scene alone.

### Pairing versions

A story can come in versions for different pairings (the fields: `ostimvn-studio/docs/reference.md` sections 6 and 7; complete
examples: `ostimvn-studio/docs/recipes.md` recipes 2–4). Each version is a whole script with its own
beats; the main script is the story's id, and the versions name it with `versionOf`:

```json
{
  "evening-walk":    { "title": "An evening walk", "pairing": "MF", "start": "...", "beats": { } },
  "evening-walk-ff": { "versionOf": "evening-walk", "pairing": "FF", "start": "...", "beats": { } }
}
```

- `pairing`: who the story is for, one letter per actor, `M`, `F` or `*` (any): `"MF"`, `"FF"`, `"F*"`,
  `"MFF"`. The order doesn't matter (below, "Order and dom / sub"). Without it the script takes any sexes, and as many actors as its start scene has (`"actors"` otherwise). Sexes are counted the way OStim fills slots (below).
  The letters are people's slots (OStim's actor type `npc`). For creatures, `pairing` is a list of slots instead
  (`ostimvn-studio/docs/reference.md` section 7): `[ { "sex": "F" }, { "type": "troll" } ]`. Each slot has `type` (OStim's actor
  type, lower case, default `"npc"`) and `sex` (`"M"`, `"F"` or `"*"`; default `"*"` for a creature slot, required for
  an `npc` slot). `"MF"` is short for `[ { "sex": "M" }, { "sex": "F" } ]`. 1 to 8 slots; anything else is `"invalid"`.
- **A creature slot's sex counts too.** The DLL checks the sex of a creature slot the same way as a person's: the
  scene file's `intendedSex` for that slot must fit the actor. Example: a woman and a flame atronach don't fit
  `OCrAtronachFlameIdleMX` (its person slot is male), so `CheckScript` says `"sexes"`. Write a
  version per case (`ostimvn-studio/docs/recipes.md` recipe 10), or a solo stand-in.
- **Solo stories (the player alone).** A one-letter pairing (`"M"`, `"F"`, `"*"`) is a story for one actor, the
  player, in one-actor scenes (base OStim's `OStim1P...` ones, an animation pack's solo scenes, on furniture or not).
  It has no cast roles (a role is a second actor: the checker says "the cast needs 2 actors"), and its lines are the
  player's and the narrator's: a `partner` line is an error (it would show with no name) and `{partner}` /
  `{partners}` a warning (they read "them"). Start it with `StartScript("id", None)` (no actors: the player is
  added) or `StartScriptNearby("id")`; `OSVCall start <id>` leaves out an actor selected in the console. A story
  without a `pairing` whose start scene has one actor is solo too: the DLL compares the actor count with the start
  scene's (`"actors"` otherwise), so it is never offered or started with a partner. A story can mix sizes: a pair
  main script with a `"F"` version (give it `"cast": {}` if the main one has roles) plays the version when the player
  is alone. A one-actor scene of an NPC with the player watching is a watch story with a one-slot pairing (section 12).
- **Actor types, as OStim gives them.** OStim gives each actor a type from its "actor properties" files
  (`Data/SKSE/Plugins/OStim/actor properties/*.json`: a perk whose conditions OStim runs on the actor, and a `type`).
  Of the files whose perk conditions are true for the actor, the one whose perk has the highest level wins. Base
  OStim's file gives people `npc`; creature packs (OCreatures) add theirs. An actor no file matches has no type
  and fits no slot. The DLL reads the same files the same way (if no file gives `npc`, people with the `ActorTypeNPC`
  keyword count as `npc`). A slot fits an actor when the types are equal and the sex fits (below). `GET /api/actor-types`
  (the local web server) lists the installed types, `"npc"` included, and `GET /api/scenes` gives each scene slot's
  `type` (`actors: [{ intendedSex, type, dominant }]`, `"npc"` when the scene file names none).
- **Order and dom / sub.** A pairing says who is in the story, in any order: `"FM"` and `"MF"` are the same people,
  and `[ { "sex": "F" }, { "type": "werewolf" } ]` fits werewolf-first scenes (most creature scenes put the creature in
  slot 1). OStim fills a scene's slots in order and keeps each actor in their slot for the whole thread, so at load
  the DLL seats the pairing in the slot order of the story's first scene (the start beat's, else the first beat with
  an installed scene) and checks every other beat's scene against that order; a scene with the same people in other
  slots turns the version off (logged; the Studio's checker says which beat). `setup.dominant` (cast roles; the
  others are submissive) puts those actors in the first scene's dominant slots: the slots its scene file tags
  `dominant`, else slot 1 (OStim sorts dominant actors first). That works for the player as dom or sub and for 3+
  actors; the start order is ranked: dom / sub on the first scene's dominant slots first, then `positions`, then the
  order the actors were given in, among the orders that fit the pairing and the first scene's slots (types, sexes) and
  that OStim itself accepts for that scene (its start check, actor requirements included; else reason
  `requirements`).
- A version inherits the main script's `title`, `trigger`, `priority`, `cast`, `requires`, `setup` and `sets` unless it
  sets them. It must be in the same pack, and name a main script (not another version); otherwise it is off
  (`"invalid"`, logged).
- **Choosing.** Everything that takes a script id (`StartScript`, `CheckScript`, the Play button, `OSVCall`) takes the
  story id: the main script and its versions, main first, then in file order. Each version is tried in full (the
  actors as given, then in every other order, ranked as above) before the next one, so the file order decides, not the
  order the actors are passed in. The cast is bound once, on the order the actors are given in (roles with an `id`
  first, then unnamed roles in that order), and that binding stays for the whole thread. A running scene keeps
  OStim's slots. A version's own id plays only that version. `Start(builderId, id)` with a story id plays the version
  that fits the thread's actors. When the picked version's required furniture is missing, the next version is tried
  (`PickVersionExcept`), each with its own `radius`.
- **Sexes, as OStim counts them.** A male actor fits `M`; a female fits `F`. A female that OStim lets take male slots
  (OStim's "futa uses male role" setting, with SoS or TNG, and that actor counted as such) fits both `M` and `F`. The
  DLL first looks for a version that fits the game sexes, and only then counts such an actor as either. In a running
  scene it asks OStim (its thread actor data); for a new scene it mirrors OStim's rule from its settings and the
  SoS / TNG factions (OStim's per-actor `actor properties` sex overrides are not mirrored there).
- **Checked at load.** Every beat's `scene` and each `fallback` must have as many actors as the `pairing`, the same
  type in each slot (the scene file's `type`, lower case, `npc` when it names none), and, where the scene file's slot is
  male or female, the same sex (OStim's reading of `intendedSex`: `male` / `female` in any case; anything else takes any
  sex). A pairing `type` that no installed actor-properties file gives is logged (no actor can fit it). The DLL reads the scene files on a background thread after the game's data loads and
  checks once a game has loaded and they are read, logs each mismatch (`script X (pack P): beat B: scene S has 2 actors
  (MF), the pairing is FF: the version is off`) and turns that version off (`"scenes"`). Until the check has run, a
  version with a `pairing` is `"pending"` (normally only for a moment after the first load).
- **Events and flags.** `OSV_ScriptStart` / `OSV_Beat` / `OSV_Choice` / `OSV_Back` / `OSV_ScriptEnd` carry the id of the version that
  plays; `GetScriptStory(id)` gives its story, `GetScriptVersion(storyId)` the version playing now. The last choice
  (`GetLastChoice`) is per story: versions share it. Flags are global: every script and mod reads the same flag by its
  name (`ostimvn-studio/docs/reference.md` section 13).

## 4. Papyrus: script `OStimVN`

Shipped with OStim VN (`Scripts/OStimVN.pex`, source in `Source/Scripts/OStimVN.psc`). Compile against it and
OStim's own sources.

**Compiling your scripts (houseCARL `compile_script`)**

| Your script | `auto_imports` | `import_dirs` |
|---|---|---|
| Uses SKSE functions (`RegisterForModEvent`, `SendModEvent`, ...) or other mods' scripts | `true` (finds SKSE's and the load order's sources) | `dll/papyrus;dll/papyrus/stubs` |
| Same, without `auto_imports` | `false` | `dll/papyrus;dll/papyrus/stubs;<SKSE's Scripts/Source folder>` |
| `OStimVN.psc` itself (this repo only) | `false` | `dll/papyrus/stubs` |

- `auto_imports=false` with only `dll/papyrus/stubs` is for `OStimVN.psc` alone. A story mod's script with it fails
  on `RegisterForModEvent` ("is not a function").
- A `.pex` you ship or commit: run `node tools/pex-scrub.js <file.pex>` (in place) on it first. The compiler
  writes your user name and computer name into the file; the scrub replaces them.

**Starting a scene**

```papyrus
; Build the thread from the script's `setup` and start it, with the player. scriptId is a story (the version that
; fits the actors plays, and they are ordered for it) or one version. Returns the thread id, or -1 (OStimVN.log says why).
; includePlayer = false is for watch stories (section 12); any other story is refused (-1): a story without the player in it would get no events.
int Function StartScript(string scriptId, Actor[] actors, bool includePlayer = true) global
int Function StartWatch(string scriptId, Actor[] actors) global   ; a watch story (section 12): the NPCs, the player watches
int Function StartWatchNearby(string scriptId, float radius = 2000.0) global
int Function StartScriptWith(string scriptId, Actor a1, Actor a2 = None, Actor a3 = None, Actor a4 = None) global
int Function StartScriptNearby(string scriptId, float radius = 2000.0) global   ; finds the cast by id near the player

; Start a thread you built with OStim's OThreadBuilder as OStim VN's: use it in place of OThreadBuilder.Start.
; scriptId "" = no story yet (a "scene" story may pick it, else the Play buttons). extraMetadata: see below.
; Set a starting animation on the builder: without one OStim may offer to add nearby actors (section 5).
int Function Start(int builderID, string scriptId, string extraMetadata = "") global
```

**Requirements**

```papyrus
; "" when the script can play with these actors (the player is added), else the first failing requirement's key
string Function CheckScript(string scriptId, Actor[] actors) global
string Function CheckScriptNearby(string scriptId, float radius = 2000.0) global
bool   Function CanPlay(string scriptId, Actor[] actors) global
string Function FurnishedVersion(string scriptId, Actor[] actors) global   ; the version that plays and has its required furniture near, or ""

ObjectReference Function FindBed(ObjectReference center, float radius = 1500.0) global   ; OFurniture.FindFurnitureOfType("bed")
ObjectReference Function FindFurnitureNear(string type, Actor[] actors, float radius = 1500.0) global
Function SetNextFurniture(ObjectReference furniture) global native   ; the next start's furniture when it fits (section 5)
Actor[] Function NearbyCharacters(string[] characterIds, float radius = 2000.0) global native
string  Function CharacterId(Actor akActor) global native
bool    Function FireQuestEvent(string packFolder, string eventName) global native
bool    Function HasScript(string scriptId) global native
string  Function ScriptStatus(string scriptId) global native
string  Function MissingAnimations(string scriptId = "") global native
string  Function GetPlayingScript() global native        ; the player's running scene's script (the version), or ""
string  Function GetScriptVersion(string scriptId) global native   ; the version of this story playing now, or ""
string  Function GetScriptStory(string scriptId) global native     ; a version's story id (a main script: itself)
string  Function PickVersion(string scriptId, Actor[] actors, bool includePlayer = true) global native   ; the version that would play
string  Function PickVersionExcept(string scriptId, Actor[] actors, bool includePlayer, string exceptIds) global native   ; the same, leaving out the versions in exceptIds (comma separated)
        Function Log(string msg) global native             ; one line in OStimVN.log
```

`NearbyCharacters` also accepts `"pack-folder:npc-key"` from a pack's `quests.json` alongside ordinary
character IDs. Studio MCP's `list_quests` reports the qualified value in `nearby_key`.
[Nearby quest actors in Papyrus](https://github.com/JognSkyrim43/ostimvn-studio/blob/main/docs/reference.md#nearby-quest-actors-in-papyrus).

`ScriptStatus` checks animation availability for the exact id you pass. Pass the creature version's id if you
need to decide whether to summon its actor. This check needs no actors and ignores cast, quest and nearby furniture
requirements. A main story id checks the main script itself. Check a solo alternative by passing its own id.

| Result | Meaning |
|---|---|
| `""` | The script is enabled, its slot check has run, an opening scene resolved, and every beat that asks for a scene has an installed scene or fallback. |
| `pending` | The scene slot check is still pending. |
| `unknown-script` | The id was not found. |
| `scenes`, `invalid`, `newer-api` | The script is disabled by the slot check, has invalid data, or belongs to a pack that needs a newer API. |
| `missing:<names>` | At least one beat has no installed scene or fallback, or no opening scene resolved. Names are comma-separated animation sources as in `MissingAnimations`. If there are no sources to name, the result is `missing:opening-scene`. |

`MissingAnimations` also reports original scenes that have installed fallbacks. Those substitutions alone allow
`ScriptStatus` to return `""`.

The other natives in `OStimVN.psc` (`SetPendingScript`, `ClearPendingScript`, `CheckScriptGame`,
`OrderActors`, `DominantActors`, `StartSceneOf`, `FurnitureType`, `FurnitureRadius`, `RequiredFurniture`, `SetupFlag`,
`CastIds`) are the parts the functions above are built from. Call those functions instead.

Reason keys: `unknown-script`, `invalid` (a broken `versionOf` or `pairing`), `cast`, `actors` (no version takes this
many actors; without a `pairing`, the start scene has another count: a solo story with a partner), `sexes` (the actors don't fit any version, or its start scene's slots: their types or sexes, even reordered), `requirements` (OStim's own start check refuses every fitting order: an actor lacks what a slot requires), `pending` (the version has a `pairing` and the
load-time scene check hasn't run yet), `busy`, `scenes`, `test`, `quest`, `global`, `not-follower`, `rank`, `item`, `hour`, `flags`,
`nearby`, `condition`, `no-bed` (or `no-<furniture type>`). `scenes` means a scene doesn't fit the version's `pairing`.
`busy` means an actor (the player included) is already in an OStim thread, so a new
scene can't take them (OStim's `IsActorInAnyThread`); it is only checked by `CheckScript`, not for the running scene's
own Play button. For a story with versions the reason is the one of the version that got furthest (cast, then actor
count, then sexes, then the rest). OStim's "intended sex only" setting no longer decides: versions are checked against
the scenes' slots either way. Every failure is also logged to `OStimVN.log`. Compare reasons with `==` (Papyrus ignores case; the game may hand back `"Scenes"`).

**Why `sexes` or `requirements`.** The reason key stays one word. When a start is refused for one of these two (a quest
start, `StartScript`, `OSVCall start`), OStim VN also prints a few lines to the console (`OStim VN: ...`) and to
`OStimVN.log`: the start scene, each actor (type, sex as OStim counts it), each slot (type, intended sex, the actor
requirements of the slot and its actions) with which actors fit it and why the others don't (wrong type, wrong sex,
lacks `mouth`...), and one line that names the slot no actor can take. `OSVCall check <id>` prints the same lines.
`CheckScript` alone prints nothing (mods poll it). The actor requirements are mirrored from OStim's `actor properties`
files. A requirement that hangs on OStim's schlong check can't be read outside OStim's own check; the lines say "not
checked" for it and never name it as the cause. When nothing explains OStim's refusal, they say so. A quest start's
default notice names that slot: `Lydia: Not now: slot 1 of <scene id> is for a male actor (details: console ~)`; a
start with its own `refuse` text keeps it.

**Another mod's animations.** A beat can use any pack's scene. Give it a `fallback` (a base OStim scene, or a list) for
players without that pack. On the first game load the DLL swaps in the first installed fallback. A beat without one
keeps the current scene. A new thread starts with the first available story scene or lets OStim pick its opening
scene. The overlay and the MCM Story options page name the unavailable animation sources. See the `open-animations-walk`
example and [the script manifest reference](https://github.com/JognSkyrim43/ostimvn-studio/blob/main/docs/reference.md#2-packjson-script-pack).

**State**

```papyrus
int    Function GetFlag(string key) global native
       Function SetFlag(string key, int value) global native
string Function GetLastChoice(string scriptId) global native   ; "<beat>:<choice index>", or ""
```

**Full control with OStim's builder** (positions, bed and a third actor chosen by the modder):

```papyrus
Actor[] actors = OActorUtil.ToArray(Game.GetPlayer(), Lydia, Aela)   ; the order is OStim's positions: 0 first
int b = OThreadBuilder.Create(actors)
OThreadBuilder.SetDominantActors(b, OActorUtil.ToArray(Game.GetPlayer()))
ObjectReference bed = OStimVN.FindBed(Lydia)
if bed
    OThreadBuilder.SetFurniture(b, bed)
else
    OThreadBuilder.NoFurniture(b)
endif
OThreadBuilder.SetStartingAnimation(b, "<the script's start scene>")
OThreadBuilder.NoAutoMode(b)
OStimVN.Start(b, "lydia-aela-campfire")
```

**The shortcut**, from a dialogue topic's end fragment on Lydia that brings Aela in:

```papyrus
OStimVN.StartScriptWith("lydia-aela-campfire", akSpeaker, AelaRef)
```

`Start` writes `osv:run=<run id>`, `osv:script=<id>` (`osv` with no script), and `ostimnet:ignore` (section 5) to
the builder before `OThreadBuilder.Start`. `OSVTest` also adds `osv:test`. When the player's thread starts,
OStim VN reads that thread's metadata using `OThread.GetMetadata` and claims a pending request only if its run ID
matches. A thread with missing or unreadable metadata leaves pending requests alone. Pass your own metadata as
`extraMetadata` (comma-separated), since `OThreadBuilder.SetMetadataCSV` replaces the builder's list.

There is no time limit while waiting for OStim's dialogue or questions. A pending request can be replaced by another
start or dropped on load. When the matching thread starts, OStim VN checks the version again against the actors OStim
actually started. If it no longer fits, the scene runs without it and ends the story run with status `-1`.

**Jumps.** To reach a beat's scene the Director uses OStim's own move when one lands there, else a jump, which OStim
doesn't check. The DLL refuses a jump to a scene with another actor count than the running scene, or whose slot types
don't match the actors' types (once the scene files are read) (the story then stops with "The scene could not move
on"); pairing versions are checked against the scenes at load, so this is a
safety net.

**Settings (OStim VN's own MCM).** These natives serve OStim VN's MCM (`OStimVN.esp`, script `OStimVN_MCM`); story
mods have no need for them. OStimVN.dll keeps the settings: `SKSE/Plugins/OStimVN.ini`, then the MCM's
`MCM/Config/OStimVN/settings.ini` and `MCM/Settings/OStimVN.ini` on top.

```papyrus
Function MCMSet(string asId, string asValue) global native   ; one MCM value changed: "iTextSize:Overlay", "2"
Function SettingsChanged() global native                     ; read the files again (the MCM calls it on start and load)
string Function StoriesInfo() global native                  ; "12 stories in 3 packs"
string Function PlayingStory() global native                 ; the playing story's title, or ""
string Function CharactersUrl() global native                ; the Characters page's address, or "" (web server off)
bool Function ReloadStories() global native                  ; read Data/OStimVN/scripts again
string Function GetVersion() global native                   ; OStimVN.dll's version, e.g. "0.10.0"
int Function GetApiVersion() global native                   ; the API version (section 1), e.g. 1
```

## 5. Positions (dom/sub), furniture and other characters

OStim's own prompts, from OStim NG's source (`Core/ThreadStarter/PlayerThreadStarter.cpp`):
- **"Who do you want to be?"** (Dom / Sub / Third…) and **"add actors?"** appear only for a player thread started
  **without a starting scene**, and only with the matching MCM options.
- **With a starting scene**, OStim skips both, and the actors keep the order they were passed in, as long as the start
  scene fits them (count, and sex with "intended sex only" on); otherwise OStim drops the start scene and picks its own.
  So a script with a `scene` on its start beat and a fitting `pairing` decides the positions, and the player is never
  asked.
- **"Use bed?"** appears unless the furniture is set or turned off. `StartScript` always does one or the other.

```json
"setup": {
  "positions": ["player", "lydia"],
  "dominant": ["player"],
  "furniture": { "type": "bed", "radius": 1500, "required": true },
  "undress": false,
  "auto": false,
  "postDialogue": false
}
```

Every `setup` field, its default and what `StartScript` does with it: `ostimvn-studio/docs/reference.md` section 10. `positions` is
a preference (the seated pairing comes first, then `dominant`); `dominant` actors sit in the first scene's dominant
slots (the Studio's "Who" panel sets it per actor: Dom / Sub / Any); unset `furniture` is the same as `false`.

Every beat's `scene` must fit the furniture the thread runs on, by OStim's furniture types (`furniture types/*.json`,
`supertype`): a scene fits when the thread's furniture is the scene's type or a subtype of it. So a bed scene needs
`furniture: { "type": "bed" }` (a single bed, double bed or bedroll all take "bed" scenes; a "doublebed" scene needs a
double bed, and a single bed doesn't take it); standing scenes also play on a bed ("bed" is a child of "none"), not on
a chair. The Director refuses a jump (and a prop fallback) into a scene whose furniture doesn't fit the thread's
(`OStimVN.log`: `jump -> <id> refused: scene <id> is for a doublebed, the thread is on a singlebed`); the story then
stops with "The scene could not move on", like any failed jump. The Studio's checker warns about such beats.

**Snap to nearby bed if free** (the Studio's Story → Scene setup → Furniture checkbox) is optional furniture:
`"furniture": { "type": "bed", "radius": 512, "required": false }`. When a free bed is within the radius,
`StartScript` starts the story on it, and OStim places furniture-less scenes (lying, kneeling, on all fours) on the
mattress; otherwise the same opening plays on the floor where the actors stand, and nothing else changes:

- The search starts at the first actor who is not the player (else the player). The nearest free bed wins: not
  disabled, nobody on it and not in another scene (a reservation alone, such as an NPC's own bed held by their sleep
  package, doesn't count); single beds, double beds and bedrolls all count.
  Optional furniture is searched on the same floor only (within 96 units of height, as OStim's own bed search) and
  only in sight (a clear line from that actor's eyes or waist, or the player's eyes, to the middle, the top or the
  foot of the bed; bedding, a canopy or curtains placed as their own objects count as the bed; a wall or door on the
  way doesn't), so a bed upstairs, in the cellar or in the next room isn't taken. Required furniture keeps the plain
  radius. A bed skipped for its floor is logged (`... is on another floor ...`), and so is one in use.
- **Your own furniture:** `OStimVN.SetNextFurniture(ref)` before `StartScript` (or `StartScriptWith`,
  `StartScriptNearby`, `StartQuestScript`, `StartAtDestination`) makes the next start use that reference when the
  story has furniture, the reference is loaded, of the story's furniture type, free and within its radius: no search,
  no sight check. Otherwise the start logs why and searches as usual. It applies to the next start only.
- `OStimVN.log` has one line per start with the outcome:
  `OStimVN.StartScript(<story>): furniture bed, radius 512.000000: on doublebed [ObjectReference < (0001A2B3)>]; opening <scene>`
  or `...: on the floor: no free bed in sight within 512.000000 on this floor; opening <scene>`, which ends with
  `(singlebed [ObjectReference < (0005EDA7)>] is out of sight)` when a free bed is in range behind a wall; the
  `furniture search: <ref> at <distance> out of sight of <actor> (<what blocks it>)` lines above it name what blocked
  each piece of furniture.
- Every beat must work on both. A standing scene plays standing on the mattress when a bed was found. A scene that
  needs a bed can't play on the floor: the Director refuses the jump (`jump -> <id> refused: scene <id> is for a
  bed, the thread has no furniture`) and the story stops. When the opening needs a bed and none is free,
  `StartScript` takes an OStim intro scene for the floor instead. The Studio's scene picker has a "Works on bed or
  floor" filter (every actor lying, kneeling or on all fours, no furniture) and the checker warns about the rest.
- For a story that is part standing and part on a bed, keep it on the floor and move to a bed with `then` and a
  `fallback` story (below): the fallback plays where they are when no bed is free.

A script that names no start `scene` still starts in one: `StartScript` asks OStim's own library for an "intro" scene
(else an "idle" one) for those actors and that furniture, as OStim would. Only when OStim has none does the thread start
without one, and then OStim asks its questions. With OStim's "intended sex only" setting, an MF start scene needs one
male and one female actor: give the script a `pairing` (and versions for other pairings) so `CheckScript` says
`"sexes"` instead.

### Replaying a finished story

Replay is a rehearsal in the current OStim thread. The cast must still be loaded and nearby in the same interior
cell or exterior worldspace. OStim moves the live thread to the opening in its existing slot order and furniture.
A standing ending on a bed still replays on that bed. A story with no opening node starts where the cast is.
If enabled, bystander privacy applies throughout a private replay. If the opening move fails,
Finish stays available. Replay skips the story's entry conditions. Requirements on lines, choices and routes
read current game state, including the flags after the
original story's end effects, with the replay's own choices on top (below). A quest start's `onEnd` and ending-specific effects run once for the original ending.
A replayed ending closes the scene, including an ending that normally leads into `then`. Scene playback and temporary
actor presentation still run during rehearsal.

A replay looks like the first play and changes no story state. Per event kind:

| On the first play | On a replay |
|---|---|
| `OSV_ScriptStart` | `OSV_ReplayStart` (strArg the script id), once the thread is back at the opening and before the first beat |
| `OSV_Beat` | `OSV_ReplayBeat` (`script:beat`) |
| `OSV_Back` | `OSV_ReplayBack` (`script:beat`) |
| `OSV_Choice`, the last-choice write | nothing |
| `OSV_ScriptEnd`, `OSV_ScriptRunEnd`, the story's own `sets`, `onEnd` | `OSV_ReplayEnd` (strArg the script id; numArg 1 = the replay reached its end, 0 = it stopped first) |
| beat and choice `sets` | effect arguments (flags with a dot-separated part `fx`: `mymod.fx.actor`, `fx.anchor`) as on the first play; every other flag only for this replay (below) |

So a story mod keeps its quest logic (stages, rewards, journal, counters) on the story events and its visual effects
(wards, overlays, shaders, body changes, invisibility) on both: register the effect handler for `OSV_Beat` and
`OSV_ReplayBeat`, reset the effects on `OSV_ReplayStart` (the first run's end may have left them on) and clear them on
`OSV_ReplayEnd` as on `OSV_ScriptEnd`. An effect that takes its target from a flag gets it from an `fx` flag the beat
sets: those are applied on a replay too, before the beat's event.

Every other flag a replay's beat or choice sets is the replay's own. The replay's requirements on lines, choices and
routes see it first, then the saved value, so a different choice in the replay plays its own route (a choice that sets
`mymod.route` to 2 reaches the beats that require it, even when the first run left 1). The saved flags never change:
after the replay, or when it stops early, every story flag, done flag and booking has the first run's value again and
the replay's own are dropped. Back in a replay restores the replay's own flags the same way. Papyrus doesn't see a
replay's own flags: `OStimVN.GetFlag` and quest dialogue conditions read the saved values during a replay too, so an
effect that must follow the replay's choice reads an `fx` flag. The rule is in `dll/src/ReplayRules.h`.

### Then: one evening, several stories, other furniture

An end beat can lead on to another story with the same people, on other furniture: stand and talk, then sit on a
chair, then go to bed, as one evening made of three stories.

```json
"sit": { "say": [ ... ], "end": true,
         "then": { "story": "mymod-by-the-fire", "furniture": "chair", "fallback": "mymod-stay-standing" } }
```

| Field | Default | What it does |
|---|---|---|
| `story` | required | the story that plays next; its version that fits the actors in the running scene plays |
| `furniture` | the next version's `setup.furniture.type`, else none | an OStim furniture type: the nearest free one is used. None: they stay where they are |
| `ref` | none | a placed furniture reference (`"MyMod.esp\|00ABCD"`) to use first, when it is loaded, free and within `radius` |
| `radius` | `1500` | how far to look, from the first actor who is not the player |
| `fallback` | none | the story that plays where they are when no such furniture is near (or the next story can't play). None: the scene ends as usual |

How it plays. The story ends as any story does (its `sets`, then `OSV_ScriptEnd` with 1, so a quest start's `onEnd`
applies). Then the same OStim thread moves on; no new thread starts. OStim VN calls OStim's own
`OThread.ChangeFurniture` (OStim 7.3.2+; Papyrus `OStimVN.ChainMove`): OStim fades to black (with its "use fades"
setting on), places the actors on the new furniture in the next story's start scene, restarts its scene camera and
fades back in, about 1.3 seconds in all. Nobody walks there: OStim has no walk step, and a walk would need the thread
to end (the actors would dress and stand up). Clothes stay as they are; a next story with `setup.undress: true`
undresses them first, and its other `setup` fields don't apply (the thread is already built). If the actors are on
such furniture already, the next story starts where they are.

Checked in the Studio and by `check-scripts`: `then` only on an end beat, not to its own story; the next story (and
the fallback) has a version for this story's pairing and the same named characters; its first scene fits the
furniture (`then.furniture`, or this story's for the fallback). `would_play` (MCP) says for each `then` whether the
next story and the fallback would play for the same actors.

A save made during a scene comes back without its story (section 7), and OStim itself ends its threads on load and
frees the actors, so nothing is left halfway; the move takes only the fade.

**Questions at the start.** OStim VN never changes another mod's settings, not even for one start. What it does per
thread:

| Question | From | OStim VN |
|---|---|---|
| "Add actors?" (a list of nearby people), "Who do you want to be?" | OStim | skipped: `StartScript` and `OSVTest` always give a starting scene the actors fulfil (`CheckScript` says `"requirements"` otherwise; the console says which slot, section 4 "Why `sexes` or `requirements`") |
| "Use bed?", furniture choice | OStim | skipped: `StartScript` sets the furniture or turns it off |
| "Configure Scene" (intent and roles), AI evaluation, undressing, narration, AI actions in the scene (position, pace, intent, stop, join) | OStimNet for SkyrimNet | every OStim VN thread carries the metadata `ostimnet:ignore`. OStimNet doesn't read it yet; until it does it treats the thread like any other. Its window's Cancel leaves the thread to OStim VN; any other choice hands it to OStimNet's AI |

`OStimVN.Start(builder, ...)` starts your builder as it is: give it `OThreadBuilder.SetStartingAnimation` and furniture
(or `NoFurniture`), or OStim may ask these questions, and "add actors" can bring a third actor into a two-person story.

## 6. Gating on the game

```json
"requires": {
  "quest":     { "MyStory.esp|000D62": ">=20" },
  "global":    { "MyStory.esp|000D63": ">=2" },
  "follower":  "lydia",
  "rank":      { "lydia": ">=3" },
  "item":      { "MyStory.esp|000D70": 1 },
  "hour":      [18, 4],
  "flags":     { "lydia.ch1": 1 },
  "condition": "MyStory.esp|000D80",
  "nearby":    { "aela": 2000 },
  "furniture": "bed"
},
"priority": 10
```

When each key passes, its value format and the reason key it gives: `ostimvn-studio/docs/reference.md` section 11. Anything more involved stays in Papyrus: the quest decides, then starts the
script.

## 7. State in the save, and talking back to quests

For values that belong to a single completed quest story, add `resultFlags` to its `onEnd` or
to the chosen beat in `endings`. Register for `OSV_ScriptResult` in the listening Papyrus script.

```papyrus
Event OnOSVScriptResult(string eventName, string payload, float completed, Form sender)
    If OStimVN.GetRunResultInfo(payload, "pack") == "guild-college"
        int command = OStimVN.GetRunResultFlag(payload, "osvg.col.command", 0)
        ; Handle the command and its other arguments from the same payload.
    EndIf
EndEvent
```

Use `RegisterForModEvent("OSV_ScriptResult", "OnOSVScriptResult")` to bind the callback.
[Result flags and metadata](https://github.com/JognSkyrim43/ostimvn-studio/blob/main/docs/reference.md#run-results-from-quest-endings).

- **Progress belongs to the story mod:** its quest stages and globals.
- **OStim VN flags:** integers in the SKSE co-save (`OStimVN.dll`'s records, cleared on a new game or another save).
  One set for the whole game: any script or mod reads any flag by its name, so prefix names with your mod
  (`ostimvn-studio/docs/reference.md` section 13).
  - Scripts change them with `sets` on a beat, a choice or the whole script (at its end):
    `"sets": { "lydia.trust": "+1", "lydia.met": 1 }` (`"+1"` / `"-1"` add, a number sets).
  - Papyrus reads them with `GetFlag`; `requires.flags` gates on them.
  - The page keeps no story state.
- **ModEvents.** Register with `RegisterForModEvent`. SKSE restores registrations from the loaded save's co-save.

| Event | strArg | numArg |
|---|---|---|
| `OSV_ScriptStart` | the script id | 0 |
| `OSV_ScriptRunStart` | run payload | 0 |
| `OSV_Beat` | `script:beat` | 0 |
| `OSV_Choice` | `script:beat:choice index` | the choice index |
| `OSV_Back` | `script:beat` (the beat the player went back to) | 0 |
| `OSV_ScriptEnd` | the script id | 1 = reached its end, 0 = the scene ended first, -1 = never started |
| `OSV_ScriptRunEnd` | run payload | 1 = reached its end, 0 = the scene ended first, -1 = never started, -2 = dropped by loading a save |
| `OSV_ScriptResult` | quest result payload | 1 |
| `OSV_ReplayStart`, `OSV_ReplayBeat`, `OSV_ReplayBack`, `OSV_ReplayEnd` | as above, during a replay only (section 5, "Replaying a finished story") | `OSV_ReplayEnd`: 1 / 0 |

  The script ID is the version that plays (section 3). A failed quest launch reports the selected version in
  `OSV_ScriptEnd(-1)`, including failures while preparing the builder or opening scene. A failure before version
  selection reports the requested ID, which may be a story group. `OSV_ScriptStart` fires once when the Director begins a
  story, before its first `OSV_Beat`. This includes stories started within a running thread by Play or a chain.
  Beat, choice and completion events follow their corresponding `sets`, so a handler reads the new flags.

  The companion events carry an immutable payload. Read its `run` and `script` fields with
  `OStimVN.GetRunResultInfo(payload, "run")` and `OStimVN.GetRunResultInfo(payload, "script")`.
  A quest result for that run carries the same `run` value. Treat IDs as opaque strings.

  Every accepted `Start` request gets its own ID, including repeat requests for the same script. Replacing a pending
  request for the same script with another direct start reports `-1` for the replaced ID through `OSV_ScriptRunEnd`.

  On the next successful save load in the same Skyrim process, `OSV_ScriptRunEnd` fires once with `-2` for any running
  or pending story that OStim VN dropped when leaving the previous game state. The ID belongs to that outgoing run.
  The callbacks run in the loaded save and require a registration already present in its co-save. Compare the ID
  with the one your script is tracking before clearing any state. A pending story may have an end without a start.
  Failed loads defer delivery. Starting a new game or closing Skyrim discards the notifications. The notification
  applies no story sets, quest ending effects, or result flags.

```papyrus
Event OnScriptStart(string eventName, string scriptId, float numArg, Form sender)
    ; scriptId identifies the version that started
EndEvent
```
- **Back** undoes the step it leaves: the flags that the choice (or Next) and the next beat's `sets` changed get their
  values from before that step, and `OSV_Back` is sent. So Back and the same choice again change a flag once, not
  twice. `OSV_Beat` / `OSV_Choice` are sent again when the player goes forward again: a quest that counts them should
  also listen to `OSV_Back`, or read flags instead.

```papyrus
Event OnScriptEnd(string eventName, string scriptId, float finished, Form sender)
```

**Loading an earlier save** rolls everything back (stages, globals, flags). The page drops a playing story without an
end event. A save made during a scene comes back without its script.

### Quests: the dialogue and prompt triggers (API 2)

A pack may have a `quests.json` (made in the Studio's Quests step or with the MCP; format and plugin layout:
`ostimvn-studio/docs/quests.md`, schema `spec/quests.schema.json`) and ship the light plugin exported from it. The plugin has no
Papyrus; `OStimVN.dll` (`dll/src/QuestLoad.cpp`, `QuestStarts.cpp`, `QuestState.cpp`) runs it:

- **Load.** At `kDataLoaded`, with the script packs, each pack's `quests.json` is read when its plugin is enabled
  (`OStimVN.log`: `quests: pack x: N quests, M starts (plugin X.esp)`). A pack whose `pack.json` needs a newer API is
  left out with its quests. `quests.json` is never read as a script file.
- **The trigger.** A `TESTopicInfoEvent` at the end of a topic whose INFO is a Talk to start's: the DLL calls the
  Papyrus static functions `OStimVN.CheckScript(story, actors)` and, when that returns `""`,
  `OStimVN.StartScript(story, actors)`, which is what a dialogue fragment would call (section 4). `actors` is the
  speaker, then the story's other named cast found near the player (`requires.nearby` gives the distance, else 2000
  units), so a three-person story brings the third actor along. The version that fits the player and the actors
  plays. When `CheckScript` returns a reason key, the start's `refuse` text shows as a notification and nothing
  changes.
- **Several stories.** A start with `stories` tries them in order (`CheckScript` each) and plays the first that can
  play (`pick: "first"`, the default), or, with `pick: "menu"` and more than one that can play, shows the overlay's
  story menu: "Which story do you want to play?" with their titles (the page's osv_event `menu`, styled like a SkyUI
  list; Up / Down / Enter / Esc or the mouse). The pick comes back as the op `menu` `{ token, story }`; `""` (Esc,
  Cancel) plays nothing. A story whose pairing has one slot (the player alone) is checked and played without the
  actor.
- **The spell trigger (Cast a spell).** A start with `"spell": "Pet"` is a lesser power (SPEL + MGEF in the plugin,
  the start's conditions on the effect). The DLL gives the player the power while the start's quest runs and takes it
  away when the quest stops (`Actor::AddSpell` / `RemoveSpell`, on load and on each quest start or stop). Cast at an
  actor (`TESMagicEffectApplyEvent`), the DLL checks the effect's conditions on the target and starts the story as
  above; on anything else a notification says "<name> doesn't react.".
- **The prompt trigger.** An Interact start (`"interact": "Pet"`) is an Activate entry of its quest's perk (two
  condition tabs; the start's conditions on the target), which casts the start's spell on the actor. The DLL gives the
  player each quest's perk on every game load and after a reload of the packs (`Actor::AddPerk`; it stays in the
  save). A `TESMagicEffectApplyEvent` for the start's effect, cast by the player, starts the story with the actor it
  landed on, the same way as the dialogue trigger (`CheckScript`, then `StartScriptWith`). A creature works like a
  person here: the version whose pairing has the creature's type and sex plays (section 3).

- **The end.** `OSV_ScriptEnd` for that story with `numArg` 1 applies the start's `onEnd`: `Quest.SetStage` on the
  quest (and on other quests of the pack), `CompleteQuest`, then the flags (as `sets`, so `OSV_` listeners and
  `GetFlag` see them), then a `transform` or `turnBack` (below).
- **Transform** (`dll/src/Transform.cpp`). `"transform": { "npc", "into": "werewolf", "back": true, "requires" }`
  turns the actor once they are out of the story's OStim scene: it refuses (a notification, "<name> doesn't turn
  now.") when the actor is dead, in combat, in another quest's scene (`GetCurrentScene`), or when `requires` fails
  (`quests`: a quest's stage; `globals`; `property`: a script property read through the Papyrus VM, e.g.
  `CompanionsHousekeepingScript.FarkasHasBeastBlood` on `C00`). It stores the actor's race and unequips their armor
  and weapons (kept, like vanilla `ObserverTurnBack` gives them back), casts `WerewolfChangeFX` (else plays
  `IdleWerewolfTransformation`), then `Actor::SwitchRace(WerewolfBeastRace, false)` on the main thread, and waits for
  `TESSwitchRaceCompleteEvent` (`DoReset3D` after 3 seconds without it). With `back`, the actor turns back when their
  next story ends; `"turnBack": "<npc>"` turns them back as an end effect. The original race is kept in the SKSE
  co-save (record `TRNS`): a save made mid-story turns them back on load. OStim reads the actor type live, so a
  turned actor counts as `werewolf` and the werewolf version of the next story plays. An end with 0 or -1 changes nothing. A start without a story applies `onEnd` right after the
  reply.
- **Summon** (API 4). Put this on a quest start to place an actor before its story checks, or in `onEnd` or an
  `endings` entry to place one after completion.

  ```json
  "summon": { "base": "Skyrim.esm|0204C0", "as": "flame", "at": "player", "fx": "conjure", "dismiss": "end" }
  ```

  `base` is the actor's NPC_ base form. Use the same `as` key for the story's cast role. Its `id` can name the same
  actor base, or it can be omitted and the story's pairing can specify the actor type. A story can include the
  trigger's speaker as a separate role if its scene fits the full cast. Spell starts use their normal quest power
  and conditions. Event starts can summon directly around the player. Talk starts with a summon start where the
  actors are when it fires, without a Follow me prompt. A Talk start can include the speaker and summons in a watch
  story without a player slot. A new summon is nonaggressive and joins the player's faction so it can stand with
  the player and followers.

  Use a creature slot such as `{ "type": "atronachflame" }` in the pairing. The DLL and Studio accept any sex
  for that creature slot. A plugin can override a creature's sex, so prefer scenes whose creature slots also
  accept any sex. Scenes with a specific `intendedSex` still follow OStim's settings.

  You can pass an array of one to four summons with distinct `as` keys. `at` defaults to `"player"` and can name a
  quest actor or an earlier summon in the array. The DLL tries the navmesh about 176 units in front, then alongside
  the anchor. It gives the new references up to four seconds to load their 3D and AI before setting their faction
  and aggression and checking the cast. `fx` defaults
  to `"conjure"` for vanilla summon art and sound and a banish effect at dismissal. `"none"` skips both effects.

  `dismiss` defaults to `"end"`. The actor is disabled and deleted after the story releases its cast, including
  early exits. When the watcher leaves or walks out of range, cleanup waits for the NPC thread to finish.
  A successful Join carries the summon into the joined story and dismisses it after that scene releases the actor.
  For `onEnd` or a storyless start, `"end"` keeps the actor available for the next quest story that takes that
  reference, or until the next load. `"never"` keeps the friendly actor once the story completes or the storyless
  effect finishes. In another session you can find a kept actor by base.
  An invalid base, failed placement or 3D timeout cleans up the batch. Before a story, this cancels the start.
  If a candidate story
  has no compatible scene, the start checks its next story, including any available fallback. Check
  `OStimVN.log` for the reason. The SKSE co-save records temporary and unfinished references in `SUMN` and deletes
  them on a successful load.
- **Objectives.** On `TESQuestStageEvent`, `TESQuestStartStopEvent` and each game load, a quest's objectives follow
  its stage: displayed from their stage on, completed once a later stage is reached or the quest completes. A quest
  that runs without having reached its start-up stage (an existing save that didn't have the plugin) is set to it.
- **Flags in conditions.** Each start with `when.flags` has a global in the plugin; the DLL sets it to 1 while the
  flags pass (after every flag change and on load), and the INFO checks it.

Your own Papyrus can read these quests like any other (`GetStage`, `IsCompleted`, `OnStoryUpdate`); they are ordinary
quests in the plugin.

## 8. Example mods (`ostimvn-studio/examples/`)

Each is laid out as an MO2 mod with a README (with its animation requirements, scene by scene) and a `TEST.md` (how to
check it in game). `node ostimvn-studio/tools/test-examples.js` walks every
quest example through the Studio's quest preview. The examples show the mechanics; mods may use any scene.

Complete (install and play):

| Example | Shows |
|---|---|
| `jenassa-showcase` | a quest with journal entries and a marker, Skyrim dialogue that starts the story, choices, flags, emotions, a bench chapter with a standing fallback, a portrait pack you make yourself (`ostimvn-studio/tools/portraits/recipes`) (hand-made plugin) |
| `farkas-blood-of-the-wolf` | **Requires OCreatures.** A quest made in the Studio: talk starts in human form, a Transform effect (Farkas turns into a werewolf at a story's end and back after the next), a Cast a spell start whose story version follows his form, gates on the base game (Proving Honor, his beast blood) |
| `ember-flame-atronach` | **Requires OCreatures.** Made in the Studio: Cast a spell starts (Warm your hands on Ember, Greet an atronach on any flame atronach by race), a menu start ("Which story do you want to play?"), creature versions per player sex, a solo fallback, flags |
| `lydia-summon-watch` | **Requires API 4 and OCreatures.** Talk to Lydia while she is following. She summons a flame atronach and the player watches. Keep watching to dismiss it at the end, or leave and let the NPC scene finish. |
| `lydia-chapters` | made in the Studio: three chapters gated on stage, follower, hour and a flag; a chapter that needs a bed; `manual` stories the Play button offers with no plugin |
| `lydia-aela-campfire` | made in the Studio: a talk start that plays a three-person story; the rest of the cast joins when near (`requires.nearby`); an animation-pack scene with a fallback |
| `amorous-adventures-extension` | **Requires Amorous Adventures.** Extend a mod (`ostimvn-studio/docs/extend-a-mod.md`): a story for Aela that starts after that mod's own romance with her, made in the Studio without editing that mod |
| `evening-chain` | stories chained across furniture (`then`, section 5): a standing talk, then a chair, then a bed, with a standing fallback when no chair is near |
| `open-animations-walk` | beats on another mod's scenes (Open Animations RE) with base OStim `fallback` scenes for players without it; a role with no id, so any partner |
| `recipe-*`, `tutorial-first-story` | the recipes of `ostimvn-studio/docs/recipes.md` (two people, versions, choices, flags, a translation) and the tutorial's finished story |

TODO: the story and the Papyrus are written, the plugin is not built yet, so these can't be played. Each has a
`TODO.md` and `"status": "draft"` in its `pack.json`, and the release leaves them out:

| Example | Shows (once its plugin exists) |
|---|---|
| `custom-follower` | a new NPC from the mod's plugin (the Studio can't make an NPC), her portrait pack, a quest script and a `manual` script gated on a flag |
| `recipe-quest-start` | for modders: a story started from your own Papyrus (a dialogue fragment, and a quest that hears its end) |

## 9. For AI authors

- Read `ostimvn-studio/docs/rules.md`, then copy the nearest recipe (`ostimvn-studio/docs/recipes.md`) and change it. Check with
  `node ostimvn-studio/tools/check-scripts.js <your pack folder>`; every message and its fix is in `ostimvn-studio/docs/errors.md`. With the Studio
  MCP server: `ostimvn-studio/docs/mcp.md`.
- Preview in the browser: `ostimvn-studio\tools\ui-serve.ps1` serves the dev test pack (`tests/packs/ostimvn/`) and the examples' packs; open
  `index.html?script=<id>`, or `index.html?offers=<id>,<id>` for the Play button.
- In game (dev): the console command `OSVCall` calls the API: `OSVCall check <id>`, `OSVCall start <id>` (the
  `*Nearby` functions; with an actor selected in the console, `CheckScript` / `StartScriptWith` with that actor, for
  casts whose roles name no character), `OSVCall flag <key> [value]`, `OSVCall choice <id>`, `OSVCall playing` (the
  version and its story), `OSVCall version <story>`. `check` / `start` may name `trigger: "test"` scripts. Results go
  to the console and `OStimVN.log`.
- `OSVCall setup <story>` (dev: `[Dev] Commands = 1`): puts the game where the story can start, then starts it. The
  gate is the story's `requires` plus the `when` of the quest start that plays it: the hour into its range, other
  quests' stages raised (never lowered), flags and globals set, the player to the start's actor (or `coc` to the
  interior cell of a `where.places` location when the actor is elsewhere), the cast moved to the player; once their 3D
  is loaded the story starts through that quest start (its end effects run), else with `StartScriptWith`. Everything
  is checked first and nothing changes when it can't: each reason is printed (`refused:` then one line per reason, for
  example a cast member who is dead or disabled, a stage that would have to go back, the wrong player sex for the
  start's pairing, a place it can't reach). The Studio MCP's `preview_setup` prints the same steps as console lines.
- Timed reading (the lines and choices move on by themselves) is a dev-test feature only: `index.html?test=<id>` in
  the browser and `OSVTest` in game (choice beats take their `test` index; `OSVTest` needs `[Dev] Commands = 1` in
  `OStimVN.ini` and a dev install from `tools/stage.ps1`). Players have no such setting: lines move on when they
  click.
- Headless test hooks, while a script plays in the running scene: `OSVCall next` clicks Next as the player would on
  the beat's last line (the Director's next beat; at an `end` beat the script ends), `OSVCall choose <i>` picks choice
  `i` (0-based) of the current beat. The page logs each step to `OStimVN.log`, for example
  `page: debug: next: osvdev-basic 'intro' -> 'closer', moving`, then `page: debug: next: now at 'closer'`; an ignored step
  says why (`next: ignored (osvdev-basic at 'apart', 2 choices: use choose <i>)`, `... the scene is moving ...`).

### Live overlay automation

Set `[Dev] Commands = 1` in `OStimVN.ini` and use info-level logging. Start a story with `OSVCall start <id>` or
its usual trigger for manual pacing. The timed `OSVTest` reader can move the story independently of these commands.

| Console command | Result |
| --- | --- |
| `OSVCall vn-state [ticket]` | Reads the shown overlay. The state includes `storyId`, `versionId`, `beatId`, `busy`, the visible line's zero-based `lineIndex` within the beat after conditions and absent roles are filtered, `speaker`, `speakerSlot`, and the full resolved `text`. `pageText` is the portion on screen. Each actor has a slot, character ID, name and current portrait emotion, which can use default artwork if the emotion image is missing. `choices` lists visible choices with their display index, authored index, localized text and destination. While a beat is moving or checking conditions, query again once `busy` clears. |
| `OSVCall vn-next [ticket]` | Advances one line in the current beat and returns its state. On a long final line, it can reveal the final page with `advanced: false` and `pageAdvanced: true` so choices appear. Once at the end it returns `last-line`. `OSVCall next` still advances the whole beat. |
| `OSVCall vn-choose <i> [ticket]` | Selects the visible choice with zero-based display index `i` and returns the resulting state. A move may still be in progress. |
| `OSVCall refusal <short\|long> [ticket]` | Queues a fixed refusal through the native quest refusal message-box queue. The reply reports the text and confirms queuing. Close the console and any blocking menus to let the box appear. |

Each reply is a single `OSVCall: test <ticket> <JSON>` line in `OStimVN.log` with an `ok` boolean. The optional
ticket accepts up to 64 ASCII letters, digits, underscores and hyphens. It defaults to `console`. The page replies
asynchronously. Use a distinct ticket per request and wait for its result before issuing another action.

**Open questions:** a script that pauses for gameplay in the middle of a scene; beats that
follow OStim's own moves (the scene graph is in `GET /api/scenes`).

## 10. Licence for story mods

OStim VN is GPL-3.0-or-later, with an additional permission (GPL section 7, in `LICENSE-EXCEPTIONS.md`): script packs, portrait
packs, Papyrus scripts that call `OStimVN.psc` or receive its ModEvents, plugins that start scenes through it, and
programs that use its local web API may use any licence. The permission does not cover modified versions of OStim VN.
Never ship `Scripts/OStimVN.pex` or `OStimVN.psc` in your own mod: it would overwrite the API.

Your stories are yours, and OStim VN puts no licence on them. If you want one, a permissive Creative Commons licence works well: CC0 (public domain) or CC BY 4.0 (people may reuse your story if they credit you).

## 12. Watch stories: an NPC-only scene the player watches (API 3)

A story with `"watch": true` is played in a thread that holds only its cast (NPCs and creatures). The player is not in
it: they stand and watch. The page is the same as in a player scene: NPC lines with names, portraits and emotions,
narration, the back-log, the hotkeys, the cursor and Esc. The player's own lines (`"who": "player"`) are shown as
thoughts (italic, "You"), and the player's choices are the watcher's: stay, leave, knock, step in.

```json
{ "title": "Behind the door", "watch": true, "pairing": "FF",
  "cast": { "lydia": { "id": "Skyrim.esm|0A2C8E" }, "aela": { "id": "Skyrim.esm|01A696" } },
  "setup": { "positions": ["aela", "lydia"], "duration": 30 },
  "start": "door",
  "beats": {
    "door":  { "scene": "OStim2PStandingCloseFF", "say": [ {"who": "narrator", "text": "Two voices behind the door."}, {"who": "player", "text": "Should I hear this?"} ],
               "choices": [ {"text": "Keep watching", "next": "more"}, {"text": "Slip away", "next": "away"}, {"text": "Knock", "next": "caught"} ] },
    "away":  { "say": [ {"who": "narrator", "text": "They carry on without an audience."} ], "end": true, "leave": true },
    "caught":{ "say": [ {"who": "lydia", "text": "My Thane!"} ], "end": true },
    "more":  { "say": [ {"who": "narrator", "text": "..."} ], "end": true, "then": { "story": "mymod-three", "join": true } }
  } }
```

Rules
- `pairing` counts the NPCs only (`"FF"`, `"MF"`, a list with creature slots; 1 to 8). The cast holds no `player` role, and `setup.positions`
  / `dominant`, `undress`, `expression`, `climax` and the other per-person fields never name `player` (checker errors).
- The pack needs `"api": 3` in `pack.json` (checker error otherwise): an older OStim VN would not know `watch`.
- `watch` is the main script's, like `trigger`: a version cannot change it. A watch story and a player story are separate stories.
- **Climax.** The DLL holds natural climaxes with `StallClimax` for the whole watch. Any beat can trigger one with
  `"climax": "now"`, and the story can go on after it, as in a player story: more beats (an afterglow: cuddling, lying
  together, talk) through `next`, choices or `onClimax`, then an end beat. On OStim Standalone 7.5.2a (OStim.dll
  7.5.2.1), OStim VN's climax guard keeps the NPC thread running through every beat and scene change until the end
  beat. OStim's end-on-climax settings (OStim's NPC-scene, male, female and all-actors end options in its MCM) normally
  stop an NPC thread 4 seconds after a climax. On other OStim builds the guard is off and those settings apply: if
  OStim ends the scene after a scripted climax, the beat on screen stays readable, its choices are hidden, Next ends the
  story (not completed unless it was the end beat), and `OStimVN.log` says why (`watch: OStim ended the NPC scene ...
  after a scripted climax`). A join still needs a live NPC thread. `"allow"` in a watch story is a checker warning.
- **Time.** OStim stops an NPC thread after 5 minutes by default; OStim VN sets `setup.duration` minutes (default 120, 1-600) on the builder.
- **Moves.** OStim offers navigation only to the player's UI, so a watch thread's moves come from OStim VN's own scene index
  (the same list `GET /api/scenes` serves). Beats move, jump and fall back exactly as in a player story.
- **Endings.** An end beat decides what happens next:
  | End beat | What happens |
  |---|---|
  | `"end": true` | The scene stops. The story counts as completed. This is "caught / interrupted": put the flags in `sets`. |
  | `"end": true, "leave": true` | The watcher walks away. The NPCs carry on on their own: climax allowed, OStim's auto mode back on. |
  | `"then": { "story": "id", "join": true }` | The player joins: OStim's `MigrateThread` moves the NPCs' thread to include the player (a fade, the same furniture) and `story` plays, an ordinary story whose pairing is the watch pairing plus the player. Required named NPC roles in the joined story bind by actor ID to actors already in the watch scene. Role names may differ between the stories. If the player does not fit the next scene, the join fails with a corner message and the NPCs carry on. |
  The player's panel button reads "Leave" in a watch story; its armed second click leaves the same way as `leave`.
- **Other endings.** Walking beyond `WatchDistance` (default 3000 units) or leaving the cell after the story starts ends the run
  with status 0. A cell exit during startup shows the same lost-sight message and reports a failed start (status -1).
  Combat or death can end the NPC thread. Loading a save drops the run (status -2), and a save made during a watch
  records the cast's pre-watch positions for cleanup on load. All these endings release the camera and close the page.
- **Starting.** (a) A quest start (walk-in "arrive" or a Talk start) whose story is a watch story starts it with the cast found near.
  (b) Papyrus: `OStimVN.StartWatch(scriptId, actors)` and `OStimVN.StartWatchNearby(scriptId, radius)`; `StartScript(id, actors, false)` is the
  same for a watch story and still refused (-1) for any other. (c) A thread built with `OThreadBuilder` and started with `OStimVN.Start(builder, id)`.
  The start is refused (`cell`: an actor is in another cell than the player; `busy`: the player is in a scene or a watch runs).
  If the overlay is disabled or unavailable at bind time, the watch reports `OSV_ScriptRunEnd` with status -1.
  For integrations, `OThread.GetMetaString(threadId, "osv:watch")` returns `"true"` on the NPC thread after startup.
  The joined player thread inherits the ordinary run tag and has no watch marker.
- **Camera.** A watch scene gets the camera of a player scene (`WatchCamera` in `OStimVN.ini`, the MCM "Watch camera" menu):
  `auto` = Cinematic OStim Camera when it is installed, else OStim's own scene camera; `cinematic`; `ostim`; `off` (the player's own camera,
  initially aimed at the cast). The MCM's default, “Use INI setting,” uses `WatchCamera`. A saved camera choice overrides it.
  OStim attaches its camera and Cinematic OStim Camera films only for the player's thread, so OStim VN starts them for the watch
  thread (COC: its `WatchToggle` path, tried up to 6 times, then OStim's scene camera in `auto`) and puts everything back on leave,
  end, join (the same camera mode hands over to the player's scene), load, combat and a lost sight. If a player scene
  has already started, its active camera takes over from the watch. OStim VN restores the pre-watch FOV and
  free-camera speed after that player scene ends. The dev command `OSVCall camera` prints
  `state.camera` (`cinematic`, `ostim` or `none`). COC stops when the player moves, opens a menu or talks, and films
  within its own range (`iWatchRange`, 1500); OStim VN does not restart it. COC can show its Watch-key setup hint when
  it sees an NPC thread. Its `COC.ini` setting `[OStim] bWatchNotice=0` disables watch notifications globally.
  On Skyrim VR, native watch modes leave the headset view under player control.
- **Dev tests.** `tests/packs/ostimvn-dev/osvdev-watch.json` (Lydia and Aela, every ending but join); `OSVCall watch osvdev-watch` starts it.

### Seat and focus (API 5)

A watch story can seat the player. `setup.seat` puts the player in a chair (or on a bench) near the cast, in a
one-actor OStim scene of their own (the seat thread), while the NPCs play in the watch thread. The story then
switches the camera between the NPCs (`focus: "main"`) and the player (`focus: "seat"`).

```json
"setup": { "positions": ["aela", "lydia"],
           "seat": { "who": "player", "furniture": "chair", "radius": 1500, "required": false,
                     "scene": { "M": "OStimChair1PSittingM", "F": "OStimChair1PSittingF" } } },
"beats": {
  "look":  { "say": [ ... ], "next": "turn" },
  "turn":  { "seat": { "speed": 1 }, "focus": "seat", "say": [ ... ], "next": "back" },
  "back":  { "focus": "main", "say": [ ... ], "end": true, "leave": true } }
```

| Field | Meaning |
|---|---|
| `setup.seat.who` | `"player"` in a watch story. In the target story of a swap: the cast role who now sits (see "Swap places"). |
| `setup.seat.furniture` | `chair` (a bench when no chair is free), `bench`, or `none` (no seat: the player stands). Default `chair`. |
| `setup.seat.radius` | How far from the first cast actor to look, in units. Default 1500, never past `WatchDistance`. |
| `setup.seat.scene` | The seat's scene: an id, or `{ "M": id, "F": id }` picked by the player's sex. Needed unless `furniture` is `none`. |
| `setup.seat.undress` | `false` / `true` / `"top"` / `"bottom"` / a list of slots: undresses the player once seated. |
| `setup.seat.required` | `true`: no free seat ends the story with a message. Default `false`: the player stays standing (a corner message, "You stay standing."), and the story plays as a plain watch. |
| `setup.seat.summon` | `true`: no free chair or bench near, so a chair is conjured between the player and the cast (a spell flash and sound), 280 to 400 units from the first cast actor, and the player sits on it. Before that, a chair is looked for once more at 1.5 times `radius` (OStim may set the scene a little off its marker). When nobody sits on it any more (the seat ends; after a swap, when the one who took it gets up) it fades out and is deleted. A save made meanwhile keeps it; loading that save removes it. Default `false`. Use `furniture: "none"` for a story where the player always stands. |
| beat `seat` | `{ "scene", "speed", "climax": "now", "undress", "dress" }` for the seat thread. A string is short for `{ "scene" }`. The scene carries forward to later beats (and is sent again when the seat binds late); speed, climax, undress and dress happen once. |
| beat `focus` | `"main"` or `"seat"`. Carries forward. Default `main`: the story opens on the NPCs. |

Rules
- The pack needs `"api": 5` in `pack.json`. A script with `setup.seat`, a beat `seat` or a beat `focus` in an older pack
  is turned off on load (`OStimVN.log`: `... needs "api": 5 in pack.json (it says N): the script is off`). A wrong seat
  field (focus not `main` / `seat`, a seat scene that is not an id or an `{M, F}` map, furniture not
  `chair` / `bench` / `none`) turns the script off too.
- **Search.** Chair first, then bench, within the radius around the first cast actor, never the main scene's own furniture.
  The seat thread starts with the chair, the scene and no undress or auto mode; OStim VN waits up to 5 s for it. No seat
  in time: the player stands (or the story ends when `required`). A seat that starts later is stopped.
- **Standing.** Without a seat, `seat` and `focus` beats are skipped and the camera is the plain watch camera.
- **Focus.** The page has a focus button and a key (`KeyV` by default, rebindable in the page's settings; it works while
  the page has the cursor). The player's switch holds until the next beat that sets `focus`.
- **Camera.** With Cinematic OStim Camera installed and `WatchCamera` `auto` or `cinematic`, `main` films the watch
  thread through COC's watch path (`WatchToggle`, as an unseated watch) and `seat` films the seat thread as a normal
  player scene. OStim VN never switches COC off. Otherwise (no COC, `ostim` / `off`, or COC's watch didn't start after
  its tries), `main` is a free-camera shot of the cast from near the seated player, aimed between the NPCs' chests and
  heads: the first of a few spots (beside each shoulder, above, behind and above, then closer to the cast) with a clear
  line of sight to the cast is used. `seat` is a front shot of the player.
- **Cinematic OStim Camera.** COC films every player scene that starts. OStim VN claims COC's scene for itself before the
  seat starts, in every `WatchCamera` mode, so COC never films the seat on its own. With `auto` / `cinematic` the claim
  is released once the seat runs and COC is pointed at the watch. On `focus: "seat"` it hands COC the seat as an OStim
  scene; on `focus: "main"` it takes it back. (Holding the claim for the whole watch makes COC's own watch logic treat
  the player as busy and stop filming the watch.) With `ostim` / `off` the claim holds while the player sits.
- **Improved Camera.** The seat's start (and any OStim player scene) leaves the third-person zoom at Improved Camera's
  first person, and COC's watch won't start then. Before it asks COC to watch, OStim VN sets the zoom past that limit
  (the player's own third-person zoom, else 0.35) and puts the player's zoom back when the watch ends.
- **Speed.** A seat `speed` is OStim's speed index in the seat's scene (0 is the first). Past the scene's last speed the
  last one is used and the log says so (`speed 1 is past the last speed of ...`). With a `scene` in the same beat the
  speed is set once that scene runs.
- **Climax.** The climax guard moves to the seat thread while it runs: the seat does not end on a climax, `"climax": "now"`
  in a beat's `seat` makes the player climax, and the story goes on.
- **Endings.** Leave, end, a lost sight, load and combat stop the seat thread too and stand the player up. A fight ends
  any watch, seated or not, also when OStim has already ended the seat for it. A join waits for the seat to close, then
  joins as from a standing watch. If OStim ends the seat thread mid-story outside a fight (the player got up), the story
  goes on as a standing watch.
- **Log.** `OStimVN.log` has `seat: found ...`, `seat: conjured a chair ...`, `seat: the conjured chair ... is gone`, `seat: start: ...`, `seat: bound: ...`, `seat: beat <id>: ...`, `focus: main|seat (by the player|story)`
  and `camera: focus main|seat via coc|shoulder|front`.
- **Dev test.** `tests/packs/ostimvn-dev/osvdev-watch-seat.json`: `OSVCall watch osvdev-watch-seat` (Lydia and Aela,
  a chair near; focus switches by beat, a seat climax, leave, and a join to `osvdev-watch-seat-join`).
  `OSVCall focus main|seat` is the player's switch from the console (the same as the page's button).

### Swap places (API 5)

A seated watch can end with the player and one of the NPCs trading places: the NPC gets up and takes the player's
seat, and the player steps into the NPC's slot in the main scene. Put `swap` in the end beat's `then`:

```json
"swap": { "say": [ ... ], "end": true, "then": { "story": "after-swap", "swap": "farkas" } }
```

The next story is an ordinary player story with the same people. Its cast names the one who left, and its
`setup.seat.who` says that role sits:

```json
"after-swap": { "pairing": "MF",
  "cast": { "player": { "id": "player" }, "lydia": { ... }, "farkas": { ... } },
  "setup": { "positions": ["player", "lydia"], "furniture": false, "undress": false,
             "seat": { "who": "farkas", "furniture": "chair", "scene": { "M": "OStimChair1PSittingM", "F": "OStimChair1PSittingF" } } },
  "start": "hello", "beats": { ... } }
```

Rules
- `then.swap` is a cast role of the watch story. It goes with neither `join` nor `furniture` (the script is turned off
  on load). The pack needs `"api": 5`. There is no swap back.
- **Check first.** Next on the swap beat asks OStim VN before the story completes. A refusal keeps the beat, its choices
  and Back, and shows a corner message "You can't swap places. <reason>". Reasons: the scene ended, the seat is still
  starting, a fight, an actor too far away or in another cell, no version of the next story fits (its cast, pairing,
  requirements), its opening scene doesn't fit the new actors, no seat scene for the one who leaves, no free seat.
- **Same node or rebuild.** When the player fits the leaver's slot in the scene that plays (the slot's sex and the
  scene's actor requirements), OStim moves the scene over with the player in that slot (same node). Otherwise (a male
  player for a woman's slot, for example) the main scene stops and a new one starts with the player, in the next story's
  opening scene; OStim VN then puts the other actors' excitement and clothes back as they were.
- **Handoff.** The screen goes black while it runs. Steps: the player gets up from the seat; the player moves to the
  main scene's spot; the main scene moves over or is rebuilt and the next story binds; the one who left sits in a seat
  scene for their sex, in the chair the player sat in (with `furniture: "none"`, where they stand). The whole handoff has 15 s.
- **Failures.** Before the main scene is touched, a failure ends the watch ("You can't swap places. They carry on
  without you."). After it, the story ends ("The scene could not continue.") and the NPCs' scene, if it still runs,
  goes back to OStim's auto mode. A seat that doesn't start leaves the one who left standing aside; the story plays on.
- **In the next story.** The one who left has their own seat thread. Beat `seat` fields (scene, speed, `climax: "now"`,
  undress, dress) and their lines, faces and excitement reach them; the climax guard keeps their seat going. The camera
  stays on the main scene (no focus switch). When the story ends, their seat ends too.
- **Log.** `swap: preflight <story> mode same|rebuild: ...`, `swap: refused: <reason>`, `swap: start: ...`,
  `swap: step N ok in N ms` (1 snapshot, 2 the seat ends, 3 the move, 4 the main scene, 5 the next story bound,
  6 the leaver's seat), `swap: failed at N: <reason>`, `swap: done in N ms`.
- **Dev test.** `tests/packs/ostimvn-dev/osvdev-watch-swap.json`: `OSVCall watch osvdev-watch-swap` (Farkas and Lydia, MF,
  same node; a second choice is refused: its next story is FF) and `OSVCall watch osvdev-watch-swap-ff` (Aela and
  Lydia, FF; a male player rebuilds into an MF scene). `OSVCall swapfail 2|4|6` makes the next swap fail at that step.

Limits (v1): a thread OStim ends (combat, death, the NPCs leaving the cell) ends the story outside the scripted finale fallback.
Studio's `new_story` does not yet take an NPC-only cast (make the story, then `edit_story` with
`"set": {"watch": true, "cast": {...}}`; the checker validates it). `would_play` plays watch stories with the NPCs as
the actors (seat and swap included), and `find_scenes` takes `fits_story` and `seat` for them.

## Travel before a player story

`bool OStimVN.TravelCast(Actor[] cast, ObjectReference[] marks, bool returning = false)`
is latent. Put the player first. Supply equal array lengths and a distinct marker per participant
in one destination cell. Empty partner slots are skipped. Before travel, move separate persistent
return markers to each actor and keep them in a saved quest or reference script.

Entry requires a loaded, living, standing cast together in one cell and out of combat. Both directions
refuse actors in OStim. Partners move first. Entry waits up to six seconds for the cell and 3D.
Call StartScript with only the partners after success. Its requirements run at destination.
Check location and booking eligibility at source.

False can mean partial travel. On failure, cancellation, load or thread release, use the same
cast and original markers with returning true. Retry until true. Return checks the cell even for dead
actors and skips the 3D requirement. The owner handles followers and stops its own thread if necessary.
Travel creates no story result or Back entry.

In game, test a solo round trip, two separate return headings, an occupied actor (no movement),
a failed start after travel and a save reloaded at destination. Check controls and positions on return.

For a quest start, attach a subclass of `OStimVN_Destination` to a persistent reference.
On initialization and each load, call `OStimVN.SetFlag("osv.destination." + scriptId, ref.GetFormID())`
for the exact quest start story ID. Refresh after load because the runtime index can change.
Clear with zero. This key routes quest starts only. Direct starts and unregistered stories keep their original path.
A missing controller fails the start: OStimVN.log names why once (no such form, not a reference, or no attached script
that extends `OStimVN_Destination`), and the story is not tried again until its flag changes or a save loads.
OStim VN finds your subclass among the reference's attached scripts, so a parent-type cast is never needed. Watch stories cannot travel.
Before the travel a routed story is checked for everything but furniture: a required chair or bed
(`requires.furniture`, or `setup.furniture` with `"required": true`) is looked for at the destination, by
`StartAtDestination`, so it may be a piece your controller enables on arrival. If it is still missing there,
OStimVN.log names the reason once (`refused at its destination ... no-chair`), the player sees a notice naming the
furniture, and the story backs off like a missing controller (not tried again until its flag changes or a save loads).
Your `TravelAndStart` gets -1 and sends the cast home as on any failure.

Override `int Function TravelAndStart(string scriptId, Actor[] actors, string questRun)`.
After travel call `OStimVN.StartAtDestination(scriptId, actors, questRun)` once, returning its thread ID.
Preserve actor order and the run token for version selection and quest effects. Return -1 on failure.
Keep dialogue before dispatch. A pending quest launch has a watchdog, so never wait for user input here.

To know when the story is over (and the cast goes home), poll `int OStimVN.ThreadState(int threadId)`, not
`OThread.IsRunning`: 1 the thread runs, 0 it is still starting, -1 it ended or never started. OStim gives the player's
thread ID 0 at once and registers the thread only after the cast leaves dialogue and its fade (a booking from a
conversation: about two seconds), so `OThread.IsRunning(0)` is false at first. A start that OStim never takes counts
as ended after 30 s. While a beat moves the cast to other slots, OStim stops the thread and builds it again; that
gap reads 1 (the story still plays). Leave only when two polls about a second apart both read -1. Log who ends a visit
and why with `OStimVN.Log`.
