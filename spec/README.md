# spec/: the contracts between OStim VN (the DLL and the overlay) and the Studio

The DLL is the truth: when a file here and the DLL differ, the DLL's behaviour wins and this folder is fixed to match
it. Every Studio tool (the checkers, the MCP server, the browser Studio, the desktop app, the mocks) reads these files
instead of keeping its own copy.

| file | what | read by |
|---|---|---|
| `script.schema.json` | a story pack file (`ostimvn-studio/docs/reference.md` has the rules in words); `x-inherited`: what a version takes from its main script (the DLL's `kInherited`) | the MCP resource `osv://schema`; `x-inherited`: check-core.js, through it wouldplay.js |
| `pack.schema.json` | a portrait pack's `pack.json` (`docs/packs.md`) | docs only |
| `quests.schema.json` | a pack's `quests.json` (`ostimvn-studio/docs/quests.md`) | `ostimvn-studio/tools/test-quests.js` |
| `api-version.json` | the API version (`docs/api.md` section 1); the DLL keeps it as `kApiVersion` (`dll/src/Common.h`) | `ostimvn-studio/tools/check-scripts.js`, the app (`build.rs`); the harness's ctest `core-spec` compares the DLL's |
| `places.json` | the kinds of place of `requires.where.places` / a quest start's `when.where.places`: Skyrim.esm location keywords; the DLL keeps the same table (`dll/src/Requires.cpp` `PlaceKeywords`) | check-core.js, quest-core.js; the harness's ctest `core-spec` compares the DLL's |
| `web-api.md` | which web API route the DLL and each mock serve | people |
| `api-fixtures/characters.json` | the characters the mocks stand in for the game with (`/api/characters`, `/api/nearby`) | the app's mock (`mock.rs`), the Studio MCP's fallback (`ostimvn-studio/tools/studio-mcp/data.js`) |
| `api-fixtures/portraits.json` | fixture portrait packs, a playing story and the expected `/api/portraits` rows | the app's mock, `tools/test-portraits.js`, the app's cargo test |

| `schema.md` | the script pack format in words | people |
| `fixtures/` | `OSVEx_GreetActivate.esp` (a perk plugin with one Activate entry, "Greet", on any person) and `scene-assets-story.json` | `ostimvn-studio/tools/test-quests.js`, `ostimvn-studio/tools/studio-mcp/test.js` |
| `fixtures/harness/` | the offline core harness's inputs: script packs (`packs/`: inheritance, type errors that turn a script off, duplicate ids, a newer `api`, files that don't parse) and `requires` cases with their game facts (`gates.json`); `expected/` holds the DLL's answers (golden files) | `dll/tests/CoreCli.cpp` (ctest `core-load`, `core-gates`); `ostimvn-studio/tools/test-core-fixtures.js` (the checker and wouldplay.js on the same files) |

Fixture paths inside `api-fixtures/` (portrait images) are relative to `core/`.

The Studio reads this folder only from its git-ignored copy, `ostimvn-studio/vendor/ostimvn-core/spec/`, which its
`tools/sync-core.js` fills from this repo at the commit in its `core.ref` (its test runner and builds run it). The
browser Studio can't read files, so the Studio's build also writes the parts it needs into its git-ignored
`web/js/spec.js` (`window.OsvSpec`); in node, that file reads the vendored `spec/` itself.
