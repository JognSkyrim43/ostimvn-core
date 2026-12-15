# OStim VN core: the guide for agents and contributors

This is the one home for the project's rules and working notes. `CLAUDE.md` adds only what is specific to one
machine and to Claude Code (paths, saves, MCP servers) and points here.

This repo is the mod itself: the DLL, its Papyrus API, the MCM, the overlay page and the contracts (`spec/`) that
the Studio reads. OStim VN Studio (the story editor, its MCP server and the example story mods) is its own repo,
https://github.com/JognSkyrim43/ostimvn-studio; paths below that start with `ostimvn-studio/` are in that repo.

A standalone SKSE mod for Skyrim SE / AE / VR. When the player is in an OStim scene, it draws a visual-novel dialogue
box and a scene panel over the game (a Magelight UI page). It shares no code or save data with other mods.

What the overlay does in a scene (`overlay/js/panel.js`, `overlay/js/director.js`):

- The VN director plays script packs: it moves the OStim scene to each beat's scene as the player reads. Without a
  script, Next past the last line steps the scene on (faster, then to another scene).
- The top panel shows each actor with their excitement, the speed (− / +), Look around (the mouse turns the camera),
  OStim (switch to OStim's own interface, Prism, to pick moves by hand), Settings and End (asks once).
- Choices and Play buttons (stories for the running scene) sit above the text box.
- OStim's auto mode has no control in the panel. It runs with OStim's own key, and the director waits while it runs.

## Machine paths

Nothing in the repo names a folder on your machine. Copy `local.config.example.json` to `local.config.json`
(git-ignored) and fill in your MO2 instance, profile and, for the DLL, where CommonLib and vcpkg live if not in
`extern/`. Every key has an environment variable that wins over the file. `powershell -File tools\config.ps1` prints
what the tools will use. Read by `tools/config.ps1` and `dll/CMakeLists.txt` (the Studio reads the same keys from its own
`local.config.json`). The keys also hold the build folder, the skeleton for the scene preview and the install folder
name. `"offline": true` builds only from what is installed. No machine path goes into tracked files.

## No NSFW in the repo

The repo holds code, tools and docs only. Nothing tracked may contain sexual text, scene descriptions, or explicit
images or screenshots. That covers README, docs, examples, test fixtures, dev pages and generated data. OStim's own
scene ids and codewords (actions, furniture, positions as OStim publishes them) are fine. Data with descriptive scene
text, such as OStimNet scene descriptions, is generated on the user's PC by a script and kept out of git. Example
and test stories are SFW stand-ins. Story packs people write live in their own repos and mods, not here. The tools
and the mod still work with any content on the user's machine; this rule covers only what git tracks.

## Mod manager rules

- Never edit files inside other mods' folders. New content goes into new mod folders.
- Back up your MO2 profile before you change it, and close MO2 while editing `modlist.txt` / `plugins.txt`.

## Adding content

- Read `ostimvn-studio/docs/modding.md` (how) and `docs/resources.md` (scene ids, character ids, actor and furniture types, paths,
  API) first. The docs map is `docs/README.md`.
- To write or edit stories, use the Studio tools: the MCP server `osv-studio` (`ostimvn-studio/tools/studio-mcp`, registered in
  `ostimvn-studio/.mcp.json`) or, from a shell, `node ostimvn-studio/tools/osv-studio.js <tool> ...` (same tools; `node ostimvn-studio/tools/osv-studio.js guide`
  first). For any call with text in it, write the arguments to a JSON file and pass `--file args.json` (no quoting
  problems). A story is done after `check`, `would_play` and `critic` (the user decides what the critic's findings
  change). Details: `ostimvn-studio/docs/mcp.md`; which model: `ostimvn-studio/docs/mcp-models.md`.
- Run `node ostimvn-studio/tools/check-scripts.js` after editing scripts (every message and its fix: `ostimvn-studio/docs/errors.md`). It reads the
  same installed scenes as the Studio MCP.
- In Skyrim the body slot (32, in `top`) is the whole outfit. `bottom` affects only underwear and pelvis slots 49 and 52–54. Use `top` or `all` to remove the outfit; both also take off helmets, hoods and circlets (head slots 30, 31, 42, 43), never the hair mesh.
- Story ids get your mod's own prefix. Ids that start with `osvdev-` are reserved for OStim VN's dev tests; the
  checker reports them as errors in any other pack.
- The story-mod API (script packs, cast, gating, saves, Papyrus, OStim builder integration) is `docs/api.md`, with
  example mods in `ostimvn-studio/examples/` and recipes in `ostimvn-studio/docs/recipes.md`. The player-facing guide is `docs/player-guide.md`.
- Quests without code (`quests.json`, the Studio exports the plugin): `ostimvn-studio/docs/quests.md`; hooks into another mod's
  quests and people: `ostimvn-studio/docs/extend-a-mod.md`. Quests in hand-made plugins (houseCARL): every objective the player should follow needs a target, or the compass and map show
  no marker. Add a reference alias for the person or place (a forced reference to the placed ref, not the base
  NPC), raise `NextAliasID`, and add a `QuestObjectiveTarget` with that alias's id to each objective's `Targets`. An
  alias added to a quest that is already running in a save fills only after the quest restarts (`stopquest` then
  `startquest`; `resetquest` left it empty; then `setstage` back to where the save was). houseCARL can't
  write a plugin while the game has it loaded: stop the game first.
- A story a player should find needs a way in that isn't the console: a quest and dialogue (`ostimvn-studio/examples/jenassa-showcase`)
  or a perk's Activate entry (`spec/fixtures/OSVEx_GreetActivate.esp`: a "Greet" entry on any person). Activate entries take `PerkConditionTabCount` 2
  (perk owner, target); with 3 the choice never shows.
- In game, `OSVCall` calls the Papyrus API from the console (`docs/api.md` section 9).
- The test scene ids (base OStim, Open Animations RE, furniture, solo, other pairings) live in `docs/resources.md`.
- Portrait packs: `docs/packs.md`. The built-in one lives in `packs/` and is staged to `OStimVN/portraits/` (dev installs
  only). Keep `spec/pack.schema.json`, the DLL (`dll/src/Characters.cpp`) and the mock in step. New portraits with an
  image model: `ostimvn-studio/docs/portraits.md` (`ostimvn-studio/tools/portraits/portraits.js`; the OpenRouter key from the env or
  `~/.config/ostimvn/openrouter.key`, never in chat or the repo).

## Dev tests

- The dev test scripts are ordinary script packs with `trigger: "test"`: `osvdev-basic` in `tests/packs/ostimvn/`, and
  `osvdev-api`, `osvdev-dom`, `osvdev-fallback`, `osvdev-no-fallback`, `osvdev-furniture`, `osvdev-bedsnap`, `osvdev-solo` in
  `tests/packs/ostimvn-dev/` (neither is shipped; a dev install stages `ostimvn/`; copy the others into the installed mod's `OStimVN/scripts/` for a session).
- `OSVTest` (console; only with `[Dev] Commands = 1` in `OStimVN.ini`: `tools/stage.ps1` sets it for dev installs, the
  player file ships 0; it also needs a dev install: the release files leave out `osvdev-basic` and `js/test.js`, so
  on a release install the scene starts but never advances) starts the managed test `osvdev-basic` with the
  console-selected actor, or Lydia (enabled if the save has her disabled). The DLL starts it through OStim's
  `OThreadBuilder` with no furniture, no undressing, no auto mode and no post-scene dialogue (`dll/src/Test.cpp`).
  The page plays the script with timed reading and ends the scene (`overlay/js/director.js`, `overlay/js/test.js`, which `app.js` loads only for a dev test thread). Timed
  reading is a dev-test feature only, not a player setting.
- The base scenes are MF. With OStim's "intended sex only" on, use a save with a male player. With a female player
  the test fails early with a clear message.
- Progress and the result go to `OStimVN.log` (`test: osvdev-basic: … PASS` / `FAIL at '<step>'`). In a browser,
  `overlay/index.html?test=osvdev-basic` plays it against the mock.
- Other mods react to OStim scene starts (for example a "Configure Scene" dialog). Close them right away with their
  Cancel / Keep option, never Confirm, and check a screenshot that they are gone. Never leave one open.

## UI iteration

- Work on the page without the game: `overlay-dev/harness.html` (interactive; serve it with `ostimvn-studio\tools\ui-serve.ps1` and
  open http://127.0.0.1:8777/dev/harness.html) and `ostimvn-studio\tools\ui-shot.ps1` (a PNG per scenario in `out\shots`; run with
  `powershell -ExecutionPolicy Bypass -File`). Look at the shots after every UI change, at 2560×1440 and 1920×1080,
  and check the dashed game-UI zones for overlaps.
- Add a scenario to `overlay-dev/scenarios.js` for every new UI state.
- `ostimvn-studio\tools\ui-serve.ps1` runs the Studio's server: the desktop app with `--serve` (no window; it builds the app
  first when there is no build), which serves the overlay, the harness and the Studio and mocks OStimVN.dll's web API
  (`/api/characters`, `/api/nearby`, `/api/portraits`, ...) with a small fixture list, so `characters.html` works
  without the game. Keep the mock (`ostimvn-studio/app/src-tauri/src/mock.rs`) in step with `dll/src/Web.cpp`:
  `spec/web-api.md` lists which route each server has; the fixtures the mock loads are in `spec/api-fixtures/`.
- The Studio (the editor, the desktop app that also serves the harness above, the scene preview, the MCP server)
  is documented in ostimvn-studio's `AGENTS.md`.

## Build

| Command | What it does |
|---|---|
| `powershell -ExecutionPolicy Bypass -File tools\build.ps1` | runs `dll\build.cmd`, writes the whole output to `out\build.log`, shows the errors (or the last lines), ends with `BUILD OK` or `BUILD FAILED`; exit code 0 or 1 to match. `-Clean` wipes the build folder first |
| `dll\build.cmd` | the build itself (MSVC + Ninja, RelWithDebInfo), output to the console; `build.cmd clean` wipes first |
| `powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Tests` | the native unit tests of the pure headers alone (`dll/tests/CMakeLists.txt`: no CommonLib, only nlohmann_json) in `out\build-tests`, then `ctest`; ends with `TESTS OK` or `TESTS FAILED`. A new test is one `osv_test(...)` line there. The DLL's build folder has the same tests (target `osv-core-tests`) |
| `node tools/run-tests.js` | every test suite with one summary (`--native` adds the native tests above; `--list`, `--only`, `--skip`). It includes the privacy check and the SFW check (`tools/sfw-check.js`) |

If the CMake cache points to another checkout's `dll/`, the build reports why, clears the build folder, and configures it again.

The offline core harness (`dll/tests/CoreCli.cpp`, built by `-Tests`) runs the DLL's own pack loading and
`requires` gates (`PackLoad.cpp`, `Requires.cpp`: no game calls; `Gates.cpp` reads the game facts) on
`spec/fixtures/harness/` and compares the output with the golden files in its `expected/` (ctest `core-load`,
`core-gates`; `core-spec` compares the DLL's constants with `spec/`). The Studio checks the same fixtures
(`ostimvn-studio/tools/test-core-fixtures.js`). When a behaviour change is intended, rewrite the golden file with
`osv-core-cli load|gate <input> --write <golden>` and say so in the commit.

The DLL lands in the configured build folder (`buildOut`, default `out\build`). Third-party code is
`extern/commonlibsse-ng` (pinned submodule, fetched only by `tools\get-commonlib.ps1`: it is `update = none`, so clones
and worktrees skip it; never `git submodule update --recursive`, which pulls all of OpenVR), `extern/magelight` (vendored header) and vcpkg (`dll/vcpkg.json`), unless
`local.config.json` points elsewhere.

## Layout

- Core never reads the Studio's files. The Studio pins a core commit in its `core.ref` and copies what it needs from
  this repo at that commit (`spec/`, the overlay page, the dev test packs, the portrait packs, `OStimVN.esp`, two
  tools, the notices) into its git-ignored `vendor/ostimvn-core/` with its `tools/sync-core.js`. After a change to any
  of those, the Studio needs its `core.ref` moved to the new commit.

- `dll/`: OStimVN.dll (CommonLibSSE-NG, SE + AE + VR). `dll/include/OStimVN_OStimAPI.h`: our own declaration of
  OStim NG's mod API vtables (`RequestPluginAPI_Thread` / `RequestPluginAPI_Scene`). The order must match OStim NG
  (GPL-3, source `skse/src/ModAPI` of VersuchDrei/OStimNG).
- `spec/`: the contracts between the DLL, the page and the Studio: the JSON schemas, `api-version.json`,
  `places.json`, `web-api.md`, `schema.md` (script packs), the mocks' `api-fixtures/` and test `fixtures/`. The DLL
  keeps its own constants (`kApiVersion`, the places in `Requires.cpp`, `kInherited` in `PackLoad.cpp`); the offline
  harness's `ctest` case `core-spec` fails when they differ from `spec/`.
- `overlay/`: the Magelight page (`index.html`, `characters.html`, `css/`, `js/`, `data/`). Plain JS, no build step.
  `overlay/data/lines.js` holds the trigger lines. Scripts (DAGs of beats the Director plays; the dev tests are the
  same scripts) are JSON script packs (`tests/packs/<pack>/` for the dev tests, a story mod's
  `OStimVN/scripts/<pack>/`), which the DLL loads from `Data/OStimVN/scripts/` and hands to the page.
- `overlay-dev/`: the UI harness (`harness.html`, `scenarios.js`); never staged into the mod.
- `packs/`: the built-in portrait packs. `tests/packs/`: the dev test packs. `extern/`: CommonLibSSE-NG (submodule)
  and the Magelight header.

- `dll/papyrus/OStimVN.psc`: the Papyrus API, and its committed `OStimVN.pex`. Compile it with houseCARL
  `compile_script` against `dll/papyrus/stubs` (`auto_imports=false`) to `out/papyrus`; `stage.ps1` ships the .pex.
  Story mods' scripts that use SKSE functions compile with `auto_imports=true` (`docs/api.md` section 4).
- `data/`: the mod's data files besides the DLL and the page: `OStimVN.esp` (ESL: the MCM quest `OSV_MCMQuest`, made
  with houseCARL, and the follow/privacy records of `ostimvn-studio/tools/build-follow-plugin.js`), `OStimVN.ini` (staged to
  `SKSE/Plugins/`), `README.txt` (the player file's readme), `Interface/Translations/`, and the MCM (MCM Helper):
  `MCM/Config/OStimVN/` (config.json, settings.ini), `Source/Scripts/OStimVN_MCM.psc` and `Scripts/OStimVN_MCM.pex`
  (compile with houseCARL against `dll/papyrus;dll/papyrus/stubs`, `auto_imports=false`, `out_path` = `data`).
- Settings: the DLL is the one source of truth: `OStimVN.ini`, then the MCM's files on top (`dll/src/Settings.cpp`).
  The page's own settings come from the DLL (op `settings`), not localStorage (that is only the browser mock's).
- Compiled `.pex` files are committed after `node tools/pex-scrub.js` (CI can't compile Papyrus), for example
  `node tools/pex-scrub.js out/papyrus/Scripts/OStimVN.pex --out dll/papyrus/OStimVN.pex`.
- `out/` (git-ignored) holds only what the tools write: the build (`out/build`, `out/build.log`), `out/papyrus`,
  test output (`out/test-logs`, `out/build-tests`, ...). Agents' own work scripts, notes and scratch go to the workspace, not into the repo's `out/`.
- `tools/stage.ps1` puts the DLL, the ini, the page and the MCM into a mod folder layout; `tools/install.ps1` copies
  that into your MO2 instance (`installMod`).
- Release: `VERSION` (repo root) is the one version, nowhere else. `tools\release.ps1` packs the player archive,
  `ostimvn-studio\tools\release.ps1` the Studio app archive and the optional Jenassa example archive; give both the same
  `-Out` for one `release\` folder with one `SHA256SUMS.txt` (privacy-checked). Changes go to this repo through PRs.
  `tools/privacy-check.js`: no personal or machine data in tracked files, new commits (default: what is not yet on
  `origin/main`; `--history all` for every commit) or a release folder. Intentional matches go in `.privacy-allow`.
  Merge PRs with `gh pr merge --author-email 26386465+JognSkyrim43@users.noreply.github.com`: a squash merge on
  GitHub otherwise takes the account's own e-mail as its author.

## Runtime

- Magelight UI (1.9.2+) hosts the page. The view shows only while a player OStim thread started through OStim VN's API
  runs (`StartScript` / `Start` / `OSVTest` / `OSVCall`); other threads are ignored unless `OStimVN.ini` has
  `Show = all` (`docs/versions.md`).
- While it shows, it holds UI mode without pause, so the cursor is up and the page takes clicks while the scene keeps
  running. Esc drops the cursor; the next scene start takes it again. The cursor key (`CursorKey`, default Left Alt =
  56, like OStim Prism's ToggleFocus) toggles it while the overlay owns the scene, and is then taken out of the game's
  input (`View.cpp` hooks the input dispatch).
- Page ↔ DLL: `window.osv_call(json)` (Magelight JS listener) and `osv_event(json)` (InteropCall). See
  `overlay/js/bridge.js`.
- Log: `Documents\My Games\Skyrim Special Edition\SKSE\OStimVN.log`.
- Camera (owner's decision, 2026-12-15, final): when Cinematic OStim Camera is installed, OStim VN never stops or
  replaces it, seated watches included. A bad COC shot is answered by asking COC for a new one (`CutNow`) or by
  improving COC itself, never by switching it off. COC changes shots every few seconds, so one bad shot in one
  playtest is not a reason to change this. Only the player's own choices (first-person view, `WatchCamera` ostim/off)
  bypass it.

## Commits

Never commit keys. Run `node tools/privacy-check.js` and `node tools/sfw-check.js` before anything goes public.
Commit as JognSkyrim43 with `-s`.
