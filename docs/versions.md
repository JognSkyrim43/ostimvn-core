# Pairing versions and API-only activation (design, 2026-12-03)

Decided with the user after two internal reviews (runtime gaps and authoring gaps).

This is the design record. The current behaviour lives elsewhere, and those files win where this one differs: the
fields in `ostimvn-studio/docs/reference.md` (sections 5–7), the runtime in `docs/api.md` section 3 ("Pairing versions"), examples
in `ostimvn-studio/docs/recipes.md`.

## 1. OStim VN only acts on scenes started through its API

- The overlay, the Director and every script react **only** to OStim threads started through OStim VN:
  `OStimVN.StartScript` / `StartScriptWith`, `OStimVN.Start(builderID, ...)` (a modder's own `OThreadBuilder` thread
  handed over), `OSVTest`, `OSVCall`. A scene the player or another mod starts on its own gets nothing: no overlay,
  no story.
- `OStimVN.ini` `[General] Show = api` (default). `Show = all` restores the old behaviour (overlay on every player
  scene, `trigger: "scene"` scripts auto-pick), for players who want the panel everywhere.
- The default `trigger` of a script becomes `"manual"` (was `"scene"`). `"scene"` auto-pick only happens in a thread
  OStim VN owns that has no script yet (`OStimVN.Start` without a script), or with `Show = all`.
- The dev test scripts (`tests/packs/ostimvn/osvdev-basic`, `tests/packs/*`; ids `osvdev-...`) get `"trigger": "test"`: only `OSVTest` /
  `OSVCall` start them, never the Play list.
- **How a thread is known as ours.** Every API start sets `osv:run=<run id>` on the OStim builder.
  The thread must report that same ID through `OThread.GetMetadata` to claim the pending request.
  See [Papyrus API](api.md#4-papyrus-script-ostimvn) for the runtime behavior.

## 2. Pairing versions

A story can come in versions for different pairings. Each version is a whole script (its own beats, scenes and lines);
nothing about pairings goes inside a beat. Authors write the versions they want; others simply don't exist.

```json
{
  "evening-walk":    { "title": "An evening walk", "pairing": "MF", "start": "...", "beats": { } },
  "evening-walk-ff": { "versionOf": "evening-walk", "pairing": "FF", "beats": { } },
  "evening-walk-mm": { "versionOf": "evening-walk", "pairing": "MM", "beats": { } }
}
```

| Field | |
|---|---|
| `pairing` | who the script is written for, one letter per actor in any order: `M`, `F`, or `*` (any). `"MF"`, `"FF"`, `"MM"`, `"MFF"`, `"F*"`; one letter (`"M"`, `"F"`) is a solo story, the player alone (`docs/api.md`, "Solo stories"). The DLL seats it in the slot order of the story's first scene (`docs/api.md`, "Order and dom / sub"). Without it: any sexes, as many actors as the start scene has |
| `versionOf` | the id of the main script of the group. A version inherits the main script's `title`, `trigger`, `priority`, `cast`, `requires`, `setup`, `sets`, `public`, `watch`, `memory` and `memoryInterrupted` unless it sets them itself (`x-inherited` in `spec/script.schema.json`). Versions are not listed on their own |

- **Choosing a version:** `StartScript("evening-walk", actors)` (and the Play list, and the Papyrus/OSVCall API)
  takes the group: the main script and its versions, in file order, main first. Each version is tried in full before
  the next: the actors in every order that fits its seated `pairing` and its first scene's slots (`*` fits both
  sexes), ranked dom / sub first, then `positions`, then the given order, and accepted by OStim's own start check.
  The first version with such an order plays. Otherwise the check reason is `"sexes"` (or `"requirements"`); a refused
  start prints which slot no actor can take, and why, to the console and the log (`docs/api.md`, "Why `sexes` or
  `requirements`").
- **Sexes as OStim fills slots** (OStim `Trait/Condition.cpp`): male = `M`; female = `F`; a female that OStim lets take
  male slots ("futa uses male role" on, SoS or TNG installed, the actor counted as having one) fits both. The choice
  first tries the game sexes, then counts such actors as either. In a running thread the DLL uses OStim's own actor
  data (`ActorData.hasSchlong`); for a new thread it mirrors OStim's rule from OStim.esp's MCM globals (0xE04, 0xECC,
  0xE48) and the SoS / TNG factions, without OStim's per-actor `actor properties` overrides.
- **Slot check timing:** the scene files are read on a background thread after kDataLoaded. Until that and the
  first game load are done, starting a new story thread or checking a version with a `pairing` returns `"pending"`.
  The slot check then runs on the game thread and the page reloads the scripts.
- **Actor count:** a script with a `pairing` needs exactly that many actors (`"actors"` reason otherwise); one without
  needs as many as its start scene has, when its scene file is known (so a solo story is never offered with a partner).
  A story's versions may differ in count (a pair main script and a `"F"` version for the player alone). Every
  beat's `scene` (and each `fallback`) must have that many actors and, where the scene's `intendedSex` is male or
  female, the same sex in that slot: the DLL checks this with the scene data (`Scenes.cpp`) when packs load, logs
  each mismatch in installed scenes or fallbacks, and turns the version off (`CheckScript`: `"scenes"`).
- **Missing animations:** if the scene is unavailable, the first installed fallback takes its place. If none is
  installed, the beat keeps the current scene and still plays its lines and choices. The player sees which sources
  are missing. The notice uses the story pack manifest's scene prefix rules first, then known scene ID prefixes or
  the scene ID itself. If the opening is missing, a later compatible intro or idle can become the opening. For a
  new thread with no resolved opening, OStim VN looks up an intro or idle for the ordered actors and their
  furniture. When that lookup is empty, the start is cancelled and the notice names the missing sources.
- **Solo fallback for a creature version:** set `"soloFallback": "<solo version id>"` on the version with one human
  and one creature. Give the target a solo human pairing, `"cast": {}` to override the creature cast, and an installed
  opening. On a new story start with the pair, a version with both actors takes priority. If the source version fits
  the cast and requirements but all its scenes and same-cast fallbacks are missing, OStim VN can start the solo version
  with just the player. The overlay names the missing packs using the manifest's scene prefixes. A running thread
  keeps its cast. Add the animation packs to the manifest as optional.
- **Check reasons:** new `"actors"` (wrong number of actors for every version) and `"sexes"` (no version fits the
  sexes). `"busy"` and the rest stay. OStim's "intended sex only" setting is no longer what makes a mismatch fail:
  versions are checked against the scenes' slot sexes regardless.
- **Events and saves:** `OSV_ScriptStart` / `OSV_Beat` / `OSV_Choice` / `OSV_Back` / `OSV_ScriptEnd` send the id of the version that
  plays; `GetScriptVersion(id)` / `OSVCall` can tell which one. The last choice is per story (versions share it);
  flags are global, shared by every script (`ostimvn-studio/docs/reference.md` section 13).
- **Checker and Studio:** `check-core` checks `pairing` letters, `versionOf` targets (exists, same pack, not itself
  a version), count/sex of each beat's scene against `pairing` when scene data is known, and that a group has no two
  versions with the same pairing; in a solo story (one actor) a `partner` line is an error and `{partner}` a warning.
  Pairings read in words: "Man + Woman", and for one actor "Man alone", "Woman alone", "Alone (any sex)". The Studio shows a story's versions in a "Who is in this story" strip over the
  document ("Man + Woman", "Woman + Woman", "+ Add a version for other actors"; a new version starts as a
  copy of the main script; see section 3), the scene picker shows each scene's slots (e.g. "M F", "F F", "3") and can
  filter to scenes that fit the version's pairing, and Play mode has a pairing switch that picks the version like the
  DLL does and draws the actors with those sexes.

## 3. Creatures and slot types (addendum, 2026-12-03)

OStim matches each scene slot on two things: the actor's **type** (`"npc"` for people and elves; creature packs add
types such as a troll or giant type through OStim's "actor properties" files: a perk condition + `"type"`, the
highest `level` wins) and, where the slot says so, the **sex** (`intendedSex`). The letters in `pairing` only cover
`npc` slots, so `pairing` also takes a list of slots:

```json
"pairing": [ { "sex": "F" }, { "type": "troll" } ]          // a woman and a troll
"pairing": "MF"                                              // short for [ {"sex":"M"}, {"sex":"F"} ] (npc slots)
```

| Slot field | |
|---|---|
| `type` | OStim's actor type for that slot, lower case. Default `"npc"` |
| `sex` | `"M"`, `"F"` or `"*"` (any). Default `"*"` for creatures, required for `npc` slots in a list |

Creature sex depends on the load order. Leave `sex` out of creature slots unless the scene needs it. The DLL
and Studio treat an omitted creature sex as any sex. A scene's own `intendedSex` still applies according to
OStim's settings. Choose a scene without a creature sex requirement when the story should work across load orders.

- **Runtime:** an actor's type is computed the way OStim does it (the actor-properties files under
  `Data/SKSE/Plugins/OStim/actor properties/`, perk conditions, highest level; people without a match: `npc` if they
  have the ActorTypeNPC keyword). Version choice, the `"sexes"` reason (renamed in docs to "the actors don't fit any
  version": the reason key stays `"sexes"`) and the load-time scene check compare type and sex per slot; a scene slot
  with a `type` must match it, a slot without one is `npc`.
- **Runtime notes (2026-12-03, as built):** OStim's mod API has no actor-type call, so the DLL mirrors
  `ActorPropertyTable`: it reads the actor-properties files once on a background thread after kDataLoaded (only files
  with a `type`; a perk that isn't loaded skips the file, like OStim), sorts them by the perk's `level` (highest first,
  file order on ties) and gives the first whose perk conditions are true on the actor (`perkConditions.IsTrue(actor,
  actor)`, game thread). No match is `""` like OStim (fits no slot); only when no file gives `npc` at all (base OStim's
  `OStimNPC.json` missing) do people with `ActorTypeNPC` count as `npc`. A pairing `type` is lower-cased and compared
  exactly. A pairing type no file gives is logged at the load-time check but doesn't turn the version off (`"sexes"`
  then at choice time). `Jump` also refuses a scene whose slot types differ from the running actors' types (once the
  scene files are read). OStim's per-actor `sex` overrides in the same files are still not mirrored.
- **Studio:** versions are named in words from their slots ("Man + Woman", "Woman + Woman", "Woman + Troll",
  "Any pair"), never as letter codes, and are made in a small panel (one row per actor: a Human | Creature switch, the creature type
  from a dropdown when Creature; sex: Man / Woman / Any), not a browser prompt.
- **Creature types in the Studio:** the "Who" list comes from `GET /api/actor-types`: the `type` of every JSON file in
  the enabled mods' `SKSE/Plugins/OStim/actor properties/` (folder names in any case), plus `"npc"`, as a list of names
  in the files' spelling (the Studio's server; the DLL's web server has the same endpoint). Without
  it the Studio falls back to the slot `type` values in its scene list; a type can also be typed by hand. `pairing`
  stores types in lower case; the Studio shows them in words ("Spider (giant)", "Vampire lord").
