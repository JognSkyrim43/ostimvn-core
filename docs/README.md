# OStim VN docs

Start here. Find what you want to do, then read that one file.

## I want to…

| I want to… | Read |
|---|---|
| Install OStim VN Studio and start its guide (new to the Studio? start here) | `studio-getting-started.md` |
| Make a story mod with an AI agent, no coding | `make-a-mod-with-an-agent.md` |
| Write my first story, step by step | `writing-stories.md` |
| Write a story with an AI assistant (Studio MCP: `find_scenes`, `new_story`, `add_beat`, `check`, ...) | `mcp.md`, then `writing-stories.md` ("With an AI assistant") |
| Use the Studio tools from a shell, without MCP (`node ostimvn-studio/tools/osv-studio.js <tool> key=value`) | `mcp.md` ("No MCP client?") |
| Pick a model (and the critic step) | `mcp-models.md`, `make-a-mod-with-an-agent.md` ("Which model") |
| Compare models on writing stories through the Studio MCP (fixed scenarios, scores, a judge) | `mcp-bench.md` |
| Copy a complete working story | `recipes.md` (packs in `ostimvn-studio/examples/`) |
| Look up a field of a script (type, default, what it does) | `reference.md` |
| Know the rules a story must follow, in one page | `rules.md` |
| Understand a checker error or warning | `errors.md` |
| Know why a story doesn't play in game (reason keys) | `api.md` section 4 |
| Give my stories a quest (journal, objectives, a line to pick when talking to someone), no code | `quests.md` |
| Add stories to another mod's quests and characters (an extension, e.g. Amorous Adventures) | `extend-a-mod.md`, `ostimvn-studio/examples/amorous-adventures-extension` |
| Start a story from Papyrus, a quest or a dialogue | `quests.md` (no code), `api.md` sections 3–4 and 7 ("Quests"), `recipes.md` recipe 7 |
| Make versions for other pairings, creatures, 3+ people, a solo story | `api.md` section 3 ("Pairing versions"), `recipes.md` recipes 2–4 |
| React to a story in Papyrus (events, flags, saves) | `api.md` section 7 |
| Translate a story | `recipes.md` recipe 8, `script-text.md` |
| Rewrite a story with an AI chat as plain text | `script-text.md` |
| Add portraits for a character | `packs.md`, `recipes.md` recipe 9 |
| Make portraits with an image model (Nano Banana 2) | `portraits.md` |
| Find a scene id, a character id, a path or an endpoint | `resources.md` |
| Use the Studio (the desktop app, or the browser version) | `modding.md` ("The Studio"), `writing-stories.md` step 10 |
| Change OStim VN itself (the page, trigger lines, built-in packs) | `modding.md` |
| Play OStim VN as a player | `player-guide.md` |
| Capture and process playtest feedback from Skyrim | `review-notes.md` |

Other files: `schema.md` (portraits, the web server, languages and long text in the overlay), `versions.md` (the
design record of pairing versions; the current behaviour is in `api.md` and `reference.md`), `showcase.md` (what to show in a recording), `release/`
(licensing, the Nexus page and release automation). The JSON schemas (`script.schema.json`, `pack.schema.json`,
`quests.schema.json`) and the other contracts between the DLL and the Studio are in `spec/` at the repo root
(`spec/README.md`).

## Glossary

| Term | Meaning | Example |
|---|---|---|
| **pack** | A folder of stories (`OStimVN/scripts/<pack id>/`) or portraits (`OStimVN/portraits/<pack id>/`) with a `pack.json`. The folder name is the pack id | `my-first-pack` |
| **script** | One entry in a pack file: a script id and its fields. It is a main script or a version | `"my-first-walk": { ... }` |
| **story** | A main script and its versions. The story id is the main script's id. Everything that starts a story by id picks the version that fits | `my-first-walk` |
| **main script** | The script of a story that has a `title` and no `versionOf` | `my-first-walk` |
| **version** | A script with `versionOf`: the same story for other people. It has its own pairing, start and beats | `my-first-walk-ff` |
| **beat** | One step of a script: an OStim scene, its lines, then `next`, `choices` or `end` | `"meet": { ... }` |
| **line** | One thing someone says: `{ "who", "text", "emotion" }` | `{ "who": "lydia", "text": "Hello." }` |
| **choice** | A button the player picks at the end of a beat; it names the next beat | `{ "text": "Walk on", "next": "bye" }` |
| **flag** | A whole number saved with the game. `sets` changes it; `requires.flags` and `GetFlag` read it. Shared by every mod | `myfirst.hugs` |
| **cast** | The named roles of a script | `"cast": { "lydia": { ... } }` |
| **role** | One name in the cast. With an `id` it is that character; without, any other actor | `lydia` |
| **character id** | `<plugin>|<6 hex digits>` of a base NPC record, or `player` | `Skyrim.esm|0A2C8E` |
| **pairing** | Who a script is for: one letter per person (`M`, `F`, `*`), or a list of slots for creatures. Any order | `"MF"` |
| **slot** | One actor position in an OStim scene. A scene's slots have an order, an actor type and maybe a sex. OStim keeps each actor in their slot for the whole scene | slot 1: male |
| **seat** | To put the pairing in the slot order of the story's first scene. The DLL does this when packs load | `"FM"` seated as `"MF"` |
| **seat thread** | A seated watch (`setup.seat`, API 5): the player's own 1-actor scene in a chair near a watch story's NPCs. Not the same as **seat** above | `OStimChair1PSittingM` |
| **focus** | In a seated watch: what the camera shows, the NPCs (`main`) or the player in the seat (`seat`) | `"focus": "seat"` |
| **dominant** | The actors in `setup.dominant`. They sit in the first scene's dominant slots (tagged `dominant`, else slot 1); the others are submissive | `["player"]` |
| **scene** | An OStim scene id: one animation state | `OStim2PStandingHugMF` |
| **fallback** | A base OStim scene used when a beat's scene is not installed | `OStim2PStandingHandHoldingLowMF` |
| **trigger** | How a story starts: `manual` (Play button), `quest` (a mod), `scene` (by itself), `test` (dev) | `"quest"` |
| **requires** | Game state a story needs (quest stage, follower, hour, flags, …) | `{ "follower": "lydia" }` |
| **thread** | One running OStim scene and its actors. OStim VN only follows the player's thread | thread 0 |
| **Director** | The part of the overlay that plays a script and moves OStim to each beat's scene | |
| **checker** | `node ostimvn-studio/tools/check-scripts.js`; the Studio runs the same checks | |
| **Studio** | The app to write and play stories without the game: `OStimVNStudio.exe`, or the browser version at http://127.0.0.1:8777/dev/studio/. It calls a pack a **mod** and a beat a **scene step** | |
| **quest** | A pack's quest in `quests.json`: title, stages with journal text and objectives, starts. Exported as a light plugin | `trust` |
| **start** | One line the player can pick when talking to someone; the reply, the story it plays and what changes after | `evening` |
| **reason key** | The word `CheckScript` returns when a story can't play | `sexes` |
