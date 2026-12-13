# Resources

Facts to look up while modding OStim VN: ids, paths, endpoints, tools, references. How to use them:
`docs/README.md` (the doc map) and `ostimvn-studio/docs/modding.md`.

## Scenes

A script can use any OStim scene id. The ones below come with base OStim (OStim Standalone, no animation packs) and are
the ones the dev test `osvdev-basic` uses. All are two-actor MF scenes, so a story built on them has the pairing `"MF"`
and the player must be male (the DLL checks the scenes' slots whatever OStim's "intended sex only" says).

| Scene id | What it is |
|---|---|
| `OStim2PStandingApartMF` | standing apart, facing each other. **Taken as a start scene** by `osvdev-basic` |
| `OStim2PStandingHoldingMF` | standing, holding each other loosely |
| `OStim2PStandingHugMF` | hug |
| `OStim2PStandingCuddleHoldingHeadMF` | close embrace, a hand on the head |
| `OStim2PStandingHeadPattingMF` | head pat |
| `OStim2PStandingHandHoldingLowMF` | holding hands, low |
| `OStim2PStandingHandHoldingHighMF` | holding hands, raised |
| `OStim2PStandingHandHoldingKissMF` | holding hands, kiss |

### Seat scenes (a seated watch)

`setup.seat` and a beat's `seat` take 1-actor scenes on a chair or bench (docs/api.md section 12, "Seat and focus").
Base OStim has `OStimChair1PSittingM` and `OStimChair1PSittingF` (sitting on a chair); the dev test `osvdev-watch-seat`
uses them. Animation packs with chair or bench solo scenes add more. With Cinematic OStim Camera installed, the seat
thread is filmed as an ordinary player scene when the focus is `seat`.

### Open Animations RE test scenes

From [Open Animations RE for OStim Standalone](https://www.nexusmods.com/skyrimspecialedition/mods/98732) (installed in
this list), used by the example `open-animations-walk`. Two actors of any sex, standing, no furniture, so they work
with "intended sex only" on for any pairing. Without the pack the story uses its available fallbacks or keeps the
current scene.

| Scene id | What it is | OStim moves to |
|---|---|---|
| `OARE_StandingHandHolding` | holding hands | `OARE_StandingTwoHandsHolding` |
| `OARE_StandingTwoHandsHolding` | holding both hands | `OARE_StandingHandHolding`, `OARE_StandingTwoHandsHoldingKiss` |
| `OARE_StandingTwoHandsHoldingKiss` | holding both hands, kiss | `OARE_StandingTwoHandsHolding` |
| `OARE_StandingKiss` | kiss | `OARE_HoldingWaistKiss`, `OARE_StandingEmbraceKiss` |
| `OARE_HoldingWaistKiss` | kiss, hands at the waist | `OARE_StandingKiss` |
| `OARE_StandingEmbraceKiss` | embrace, kiss | `OARE_StandingKiss`, `OARE_OutstretchedArmsKiss` |
| `OARE_OutstretchedArmsKiss` | kiss, arms outstretched | `OARE_StandingEmbraceKiss` |
| `OARE_HoldingChinKiss` | kiss, a hand at the chin | |
| `OARE_HoldHandFromBehind` | holding a hand, one behind the other | |

### Furniture test scenes

Two actors, MF slots. The furniture type is the scene file's
`furniture`; a thread on that furniture (or a subtype: OStim `furniture types/*.json`, `supertype`) can play them.

| Scene id | Pack | Furniture | What it is |
|---|---|---|---|
| `OStimChair2PSittingStandingMF` | OStim Standalone | chair | one sits, one stands (idle). Moves to `OStimChair2PSittingOnLapMF` |
| `OStimChair2PSittingOnLapMF` | OStim Standalone | chair | sitting on the lap, holding |
| `OStimSingleBedLeft2PSittingOnLapMF` / `...Right...` | OStim Standalone | singlebed | sitting on the bed's edge, on the lap |
| `OStimSingleBedLeft2PBothSittingKissMF` / `...Right...` | OStim Standalone | singlebed | both sitting on the bed's edge, kiss |
| `OStimDoubleBedLeft2PSittingOnLapMF` / `...Right...` | OStim Standalone | doublebed | as above, double bed |
| `OStimDoubleBedLeft2PBothSittingKissMF` / `...Right...` | OStim Standalone | doublebed | as above, double bed |
| `OARE_BenchBothSittingKiss` | Open Animations RE | bench | both sitting, kiss |
| `OARE_TableKiss` | Open Animations RE | table | kiss at a table |
| `OARE_ShelfReadingKiss` | Open Animations RE | shelf | reading at a shelf, kiss |

The dev test `osvdev-furniture` (`tests/packs/ostimvn-dev/osvdev-furniture.json`) uses the base OStim chair ones; `osvdev-bedsnap` (same file folder) tests "Snap to nearby bed if free" with Bloo's BDG `BDG_Lay_Idle` and `BDG_Lay_Idle_Sleep` (base stand-in `OStim2PBothLyingMF`), and `osvdev-bedsnap-standing` is its standing control.

### Solo test scenes (one actor: the player alone)

Base OStim's idle one-actor scenes: no actions, scene tag `idle`, no furniture. The dev test `osvdev-solo` (`tests/packs/ostimvn-dev/osvdev-solo.json`, pairing
`"M"`, start it with `OSVCall start osvdev-solo`) uses the male ones, so it runs on a save with a male player.

| Scene id | OStim moves to |
|---|---|
| `OStim1PStandingM` | `OStim1PSittingM` |
| `OStim1PSittingM` | `OStim1PStandingM` |
| `OStim1PStandingF` / `OStim1PSittingF` | each other, female (through a transition scene from standing) |

### Furniture types

OStim's furniture types come from OStim Standalone's `SKSE/Plugins/OStim/furniture types/*.json` (the file name is the
type). A type's `supertype` makes it a subtype: a story or scene for a type also takes its subtypes
(`setup.furniture` `"bed"` takes a bedroll, a single bed and a double bed). `bed` has the supertype `none`, so a
standing scene also plays on a bed.

| Type | Subtypes | Notes |
|---|---|---|
| `bed` | `bedroll`, `singlebed`, `doublebed` | |
| `chair` | `bench` | |
| `table` | `alchemytable`, `enchantingtable`, `tableleanmarker` (and its subtype `tableleanmarkerBBLS`) | |
| `wall` | `wardrobe` (and its subtypes `wardrobethick`, `wardrobethin`) | |
| `shelf` | none | |
| `cookingpot` | none | |

A scene file's `furniture` names one of these types. Use the lower-case file name in `setup.furniture.type`.

### Actor types (creatures)

A scene slot's `type` is an OStim actor type. People are `npc` (a slot with no `type`). The other types come from the
"actor properties" files of the installed mods (`SKSE/Plugins/OStim/actor properties/*.json`, the field `type`).

| Source | Types |
|---|---|
| OStim Standalone | `npc` only (its files set properties of people, not new types) |
| OCreatures 2.1.12 | `AtronachFlame`, `AtronachFrost`, `AtronachStorm`, `Bear`, `Boar`, `BoarMount`, `Canine`, `Chaurus`, `ChaurusFlyer`, `ChaurusReaper`, `Chicken`, `Cow`, `Deer`, `Dragon`, `Dragonpriest`, `Draugr`, `DwarvenBallista`, `DwarvenCenturion`, `DwarvenSphere`, `DwarvenSpider`, `Falmer`, `Fox`, `Gargoyle`, `Giant`, `Goat`, `Hagraven`, `Horker`, `Horse`, `Icewraith`, `Lurker`, `Mammoth`, `Netch`, `Rabbit`, `Riekling`, `SabreCat`, `Scrib`, `Seeker`, `Skeever`, `Slaughterfish`, `Spider`, `SpiderGiant`, `SpiderLarge`, `Spriggan`, `Troll`, `VampireLord`, `Werewolf`, `Wisp`, `Wispmother` |

- Scene files spell the type with capitals (`"type": "AtronachFlame"`). OStim VN compares types in lower case: write
  `"atronachflame"` in a pairing (`[{ "sex": "M" }, { "type": "atronachflame" }]`).
- List the types of your own load order without the game: `node ostimvn-studio/tools/osv-studio.js list_actor_types` (reads the
  MO2 instance in `local.config.json`). With the game running: `http://127.0.0.1:8790/api/actor-types`.
- A creature slot has a sex too (`intendedSex`). The DLL checks it like a person's (`docs/api.md` section 3).

### Test scenes for other pairings (the recipes)

Used by `ostimvn-studio/docs/recipes.md`.

| Scene id | Pack | Slots | Used by |
|---|---|---|---|
| `OStim2PStandingCloseFF` | OStim Standalone | F F (idle) | FF versions (recipe 2, the tutorial) |
| `OStim2PSittingFF` | OStim Standalone | F F | FF versions |
| `OStim2PStandingApartMM` | OStim Standalone | M M (idle) | MM version (recipe 2) |
| `OStim3PStandingMFF` | OStim Standalone | M F F (idle) | three-person story (recipe 4) |
| `OA3PP_3PStandingKissF1HoldF2Hand`, `OA3PP_3PStandingKissF1` | Open Animations 3P Plus (Claude) | any, any, any | three-person story, with `OStim3PStandingMFF` as fallback |
| `FlufyWerewolfGoodBoy-1`, `FlufyWerewolfVanhelsingHowl-1` | OCreatures - FlufyFox Animation Pack | werewolf (M), F | creature story (recipe 3). No base fallback exists |

- OStim plays its own transition scenes between some of these. The Director waits them out. A beat whose own scene is such a clip starts with it (`spec/schema.md`, "Clip beats").
- If two beats' scenes have no OStim move between them, the Director jumps. Any order in this list works.
- Scene definitions are JSON files under `SKSE\Plugins\OStim\scenes\`, in OStim Standalone and in each animation pack
  (`<MO2 instance>\mods\<mod>\SKSE\Plugins\OStim\scenes\`). The file name is the scene id; `navigations` lists
  OStim's moves from that scene. At run time the state carries `sceneId`, `name` and `options`.
- OStim NG source (GPL-3): https://github.com/VersuchDrei/OStimNG (`skse/src/ModAPI` for the mod API).

## Speakers, placeholders, emotions

| | |
|---|---|
| `who` | `player`, `partner`, `partner2`, `partner3`…, `narrator`, or a `cast` role |
| Placeholders | `{player}`, `{partner}`, `{partner2}`…, `{partners}`, `{<cast role>}` |
| Emotions offered on the Characters page | `happy`, `sad`, `angry`, `shy`, `surprised`, `aroused`, `pleasure` (`overlay/data/portraits.js`); any image file name works; `default` is the fallback, and the value `"default"` in a line switches back to it |

## Languages

| Code | Picker name | Skyrim `sLanguage` |
|---|---|---|
| `en` | English | `ENGLISH` |
| `ru` | Русский | `RUSSIAN` |
| `de` | Deutsch | `GERMAN` |
| `fr` | Français | `FRENCH` |
| `es` | Español | `SPANISH` |
| `it` | Italiano | `ITALIAN` |
| `pl` | Polski | `POLISH` |
| `ja` | 日本語 | `JAPANESE` |
| `zh` | 中文 | `CHINESE` |
| `pt`, `cs`, `tr`, `ko`, `uk` | (see `i18n.js`) | |

`osvdev-basic` has `en ru de fr es pl zh`. Words the page itself inserts into lines ("and", "you", "them") are in
`overlay/js/i18n.js` → `WORDS`.

## Finding a character id

A character id is `"<plugin>|<local form id, 6 hex>"`, from the **base NPC** record, not the placed reference.
The main character is `player`.

- **While the game runs:** `http://127.0.0.1:8790/api/characters?q=lydia` (search) or `/api/nearby` (who is around).
  Each result has its `id`; a unique NPC with exactly one placed reference also has `ref` (`"<plugin>|<6 hex>"` of
  that reference: quest map markers point at it, `ostimvn-studio/docs/quests.md`).
- **The Characters page** lists each character with its plugin. `characters.html?id=<id>` opens a character by id.
- **In the console:** `help "Lydia" 4` lists `NPC_` records with a full form id such as `000A2C8E`. Drop the
  load-order prefix: the first 2 hex digits, or `FE` plus 3 for an ESL plugin. Pad the rest to 6 digits and add the
  plugin name: `Skyrim.esm|0A2C8E`.
- **Offline, with houseCARL:** `housecarl_records` with `types: ["NPC_"]` and
  `where: ["Name = Jenassa"]` (or `editorid contains ...`). Each row is `XXXXXX:Plugin.esp`: that plugin is the
  defining master. Write it as `Plugin.esp|XXXXXX`.
- **Take the record the defining master holds**, not a mod that edits it: `0B9982:Skyrim.esm` stays `Skyrim.esm`
  even when an NPC overhaul wins the record.
- **Check that it is the NPC, not the placed reference.** Clicking an NPC in the console shows the reference
  (Lydia's is `000A2C94`); the id needs the base record (`000A2C8E`). `housecarl_records` with `formids` on the id
  must say `Npc`.
- Known ids: Lydia `Skyrim.esm|0A2C8E`, Aela the Huntress `Skyrim.esm|01A696`, Jenassa `Skyrim.esm|0B9982`,
  the summoned flame atronach (actor type `atronachflame`) `Skyrim.esm|0204C0`.
- An NPC belongs to the plugin that **first defines** it, even when other plugins edit it.
- NPCs created at run time (no plugin record) get `dynamic|<full form id>`. Their ids change between games, so don't
  ship portraits for them.

## Glossary

The story terms (story, version, beat, cast, pairing, slot, seat, ...) are in the glossary of `docs/README.md`.

| | |
|---|---|
| **OStim scene** (node) | one animation state in OStim, e.g. `OStim2PStandingHugMF`. OStim moves between scenes along its graph |
| **Transition** | a short scene OStim plays while moving between two scenes |
| **Thread** | one running OStim encounter and its actors. Thread 0 is the player's; only that one gets the overlay |
| **Script** | an OStim VN story for one encounter: beats joined by `next` and `choices` |
| **Beat** | one step of a script: a scene, its lines, then what comes next |
| **DAG** | the shape of a script: beats as nodes, `next`/`choices` as arrows, every path ending |
| **Director** | the part of the page that plays a script and moves OStim to each beat's scene |
| **Trigger lines** | generic lines for scenes without a script (`lines.js`) |
| **Pack / pack id** | a folder of portraits or scripts with a `pack.json`; its folder name is its id |
| **Cast / role** | a script's named characters (`lydia`), bound to the scene's actors by character id |
| **Flag** | an integer OStim VN keeps in the save (SKSE co-save) for scripts and quests (`sets`, `GetFlag`) |
| **Character id** | `<plugin>\|<local form id>` of the base NPC, or `player` |
| **Prism** | OStim's own scene menu. It hides while the overlay shows |

## Requirements for the tools

| Tool | Needs |
|---|---|
| `ostimvn-studio/tools/check-scripts.js` | Node.js |
| `ostimvn-studio/tools/ui-serve.ps1` (preview server, mock API) | a build of the Studio app (`cargo build` in `ostimvn-studio/app/src-tauri`; the script builds it when missing) |
| `ostimvn-studio/tools/ui-shot.ps1` (screenshots) | Microsoft Edge and a build of the Studio app (it serves the page) |
| `dll/papyrus/OStimVN.psc` | the Creation Kit's Papyrus compiler (houseCARL `compile_script` against `dll/papyrus/stubs`), output to `out/papyrus/Scripts` |
| `dll/build.cmd` (or `tools/build.ps1`: log in `out/build.log`, ends with `BUILD OK` / `BUILD FAILED`) | Visual Studio 2022 C++, vcpkg, CMake/Ninja; CommonLibSSE-NG (`extern/commonlibsse-ng` submodule or `commonlib` in `local.config.json`) |

## Paths

| | |
|---|---|
| Machine paths | `local.config.json` (git-ignored; keys and env vars in `local.config.example.json`); `powershell -File tools\config.ps1` prints them |
| MO2 instance / profile | `<MO2 instance>` (`mo2`), `<profile>` (`profile`) |
| Installed mod | `<MO2 instance>\mods\<installMod>` (`tools\install.ps1`; default name "OStim VN") |
| Page, installed | `Data/Magelight/OStimVN/views/OStimVN/` (`index.html`, `data/`, `js/`, `css/`) |
| Portrait packs | `Data/OStimVN/portraits/<pack>/` |
| Script packs | `Data/OStimVN/scripts/<pack>/` (`pack.json` + `*.json`) |
| Papyrus API | `Data/Scripts/OStimVN.pex`, source `Data/Source/Scripts/OStimVN.psc` (committed .pex: `dll/papyrus/OStimVN.pex`, scrubbed with `tools/pex-scrub.js`) |
| Player uploads | `<MO2 instance>\overwrite\OStimVN\portraits\user\` |
| Portrait settings | `Data/SKSE/Plugins/OStimVN/portraits.json` (written to MO2 overwrite) |
| DLL settings | `Data/SKSE/Plugins/OStimVN.ini` (`WebPort = 8790`; 0 = off) |
| Log | `Documents\My Games\Skyrim Special Edition\SKSE\OStimVN.log` |
| DLL build output | `<buildOut>\OStimVN.dll` (default `out\build`) |
| Prism override mod | `<MO2 instance>\mods\OStim Prism - hides for OStim VN (Claude)` (made by `tools\prism-override.ps1`) |
| Release archives | `release\` (`tools\release.ps1`) |
| Test saves | any save with a male player (the base test scenes are MF); OStim's free camera off for the cinematic camera |

## Repo map

| | |
|---|---|
| `tests/packs/ostimvn/` | the dev test pack, staged into dev installs only (`osvdev-basic`, the dev test: `trigger: "test"`, `pairing: "MF"`; only `OSVTest` / `OSVCall` start it) |
| `ostimvn-studio/examples/` | example story mods (`docs/api.md` section 8) and the recipe packs (`ostimvn-studio/docs/recipes.md`) |
| `tests/packs/` | test-only script packs (not shipped; `trigger: "test"`, so only `OSVCall` starts them) |
| `overlay/data/lines.js` | trigger lines for scenes without a script |
| `overlay/data/portraits.js` | the emotion list for the Characters page |
| `overlay/js/i18n.js` | languages: text lookup, fallback, picker names, inserted words |
| `overlay/js/vn.js` | the text box, pages, the portrait stage |
| `overlay/js/director.js` | plays scripts and moves OStim |
| `overlay/js/panel.js` | top controls, choices, settings |
| `overlay/js/portraits.js`, `api.js` | portraits from the DLL's web server |
| `overlay/characters.html`, `js/characters.js` | the Characters page (opens in the browser) |
| `overlay-dev/harness.html`, `dev/scenarios.js` | UI preview without the game |
| `ostimvn-studio/web/` | the Studio's page (also inside the Studio app) |
| `ostimvn-studio/app/` | the Studio desktop app (Tauri 2): `OStimVNStudio.exe` |
| `packs/ostimvn-placeholders/` | the built-in portrait pack |
| `dll/src/` | `Scene*.cpp` (state, navigation, which script plays), `PackLoader.cpp`, `PackLoad.cpp`, `Inheritance.cpp`, `Gates.cpp`, `Requires.cpp`, `Seating.cpp`, `CoSave.cpp`, `ModEvents.cpp` (script packs, cast, requires, flags, co-save, ModEvents), `Papyrus.cpp` (natives), `Characters.cpp` (NPCs, packs), `Web.cpp` (server), `View.cpp` (Magelight), `Test.cpp` (`OSVTest`, `OSVCall`), `Dispatcher.cpp` (page calls), `QuestLoad.cpp`, `QuestStarts.cpp`, `QuestState.cpp` (quests without code), `Transform.cpp`, `Climax.cpp`, `Camera.cpp` |
| `dll/papyrus/` | `OStimVN.psc` (the Papyrus API), its compiled `OStimVN.pex` (committed, scrubbed) and compile-only stubs of OStim's scripts |
| `extern/` | `commonlibsse-ng` (CommonLibSSE-NG, pinned git submodule), `magelight/` (`MagelightUI_API.h`, vendored) |
| `docs/` | `README.md` (the map: start there), `writing-stories.md`, `reference.md`, `rules.md`, `errors.md`, `recipes.md`, `api.md`, `quests.md`, `extend-a-mod.md`, `mcp.md`, `mcp-models.md`, `mcp-bench.md`, `make-a-mod-with-an-agent.md`, `script-text.md`, `schema.md`, `packs.md`, `portraits.md`, `modding.md`, `player-guide.md`, `development.md`, this file |
| `ostimvn-studio/tools/` | `check-scripts.js`, `osv-studio.js` and `studio-mcp/` (the Studio tools), `script-text.js`, `ui-serve.ps1`, `ui-shot.ps1`, `anim-export.ps1` and `osv-anim/`, `portraits/`, `build.ps1`, `stage.ps1`, `install.ps1`, `prism-override.ps1`, `make-placeholders.ps1`; machine config `config.ps1` / `lib/config.js`; release `release.ps1`, `pex-scrub.js`, `privacy-check.js` |
| `spec/` | the contracts the DLL and the Studio share: `script.schema.json`, `quests.schema.json`, `pack.schema.json` (`spec/README.md`) |
| `.github/` | CI (`workflows/ci.yml`: the checks and the native tests on pushes and pull requests, the DLL build on pull requests and by hand; `nexus.yml`, run by hand: a published GitHub release to Nexus, or the mod page text), issue templates |
| root | `VERSION` (the one version), `LICENSE`, `LICENSE-EXCEPTIONS.md`, `THIRD-PARTY-NOTICES.md`, `AGENTS.md`, `CONTRIBUTING.md`, `local.config.example.json` |

## The DLL's web server (`127.0.0.1:8790`, this computer only)

| | |
|---|---|
| `GET /api/info` | the server is up: `{ version, api, port }` |
| `GET/POST /api/settings` | the overlay's own settings (as the op `settings`); a POST is a partial object |
| `GET /api/characters?q=&limit=` | NPCs from every plugin (no query: unique named ones); a creature has `"creature": true` |
| `GET /api/nearby?radius=` | the player and actors nearby |
| `GET /api/packs`, `POST /api/packs` | installed packs; create a pack of the player's own |
| `POST /api/pack-settings` | pack order, packs turned off |
| `GET /api/portraits?id=` | a character's images in every pack |
| `GET /api/scripts` | every script pack's scripts, merged by id (each with its `pack`) |
| `GET /api/scenes` | OStim's scenes from the scene files: `[{ id, name, pack, actors: [{ intendedSex, type, dominant, requirements }], navigations, destination, furniture, length, speeds }]` (`pack`: the top folder under `scenes/`; `speeds`: a count; `type`: the slot's actor type, lower case, `"npc"` when the file names none; `dominant`: `true` only on a slot tagged `dominant`; `requirements`: the slot's OStim actor requirements, lower case, only when it has some) |
| `GET /api/actor-types` | OStim's actor types from its actor-properties files, lower case, sorted, `"npc"` always included: `["npc", ...]` |
| `GET/POST /api/portrait-settings` | the player's per-character settings |
| `PUT /api/portrait?pack=&id=&emotion=` (PNG/WebP body), `DELETE` | change images in an editable pack |
| `POST /api/apply` | the Characters page's Save: the game reloads portraits |
| `/portraits/…`, `/portraits-dim/…` | images, and darkened copies for characters not speaking |
| `/` | the page files (`/characters.html`) |

While the game is still loading, the NPC endpoints can return `null`. The Studio's server (`ostimvn-studio/tools/ui-serve.ps1`) mocks all of this with
fixtures, so it works without the game; keep it in step with `dll/src/Web.cpp`.

## Page ↔ DLL

- **The page calls the DLL:** `Bridge.call(op, args)`. Ops: `ready`, `state`, `navigate`, `jump`, `speed`, `auto`,
  `stop`, `cursor`, `ostimui`, `open-characters`, `scripts`, `play`, `sets`, `event`, `settings`, `log`.
- **The DLL sends events:** `start`, `node`, `state`, `end`, `reset` (a game loads), `cursor`, `portraits`, `settings`
  (an MCM change), `debug` (`OSVCall next` / `choose`).
- **State fields:** `active`, `thread`, `sceneId`, `name`, `speed`, `maxSpeed`, `auto`, `transition`, `sequence`,
  `locked`, `options`, `actors[]` (`formId`, `id`, `name`, `female`, `excitement`, `climaxes`, `player`), `player`,
  `web`, `lang`, `test`, `script` (the script bound to the thread), `offers` (`[{id, title}]` for the Play button).

## External references

| | |
|---|---|
| OStim NG | GitHub `VersuchDrei/OStimNG` (GPL-3); our API declaration is `dll/include/OStimVN_OStimAPI.h` |
| Magelight UI | hosts the page (1.9.2+). Ultralight renderer: no CSS `filter`, and canvas does not draw images; `select` popups are unreliable, so use buttons |
| CommonLibSSE-NG | GitHub `alandtse/CommonLibVR` branch `ng` (GPL-3.0-or-later), pinned as the submodule `extern/commonlibsse-ng` |
| MagelightUI_API.h | vendored in `extern/magelight` (MIT, see `extern/magelight/README.md`) |
| cpp-httplib | v0.28.0 (MIT), via vcpkg |
| SkyrimNet | the model for the browser-based Characters page |
| Skills | `.claude/skills/frontend-design`, `.claude/skills/unslop-ui` |
