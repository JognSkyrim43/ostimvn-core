# The web API: who serves which route

The DLL's web server (`dll/src/Web.cpp`, `127.0.0.1:8790`) is the truth for every route it has. One mock stands in
for it without the game: the Studio's server (`ostimvn-studio/app/src-tauri/src/server.rs`, `mock.rs`, `studio.rs`), in the
desktop app's window and, run with `--serve` (`ostimvn-studio/tools/ui-serve.ps1`), for the browser Studio and the overlay
harness. It loads its fixtures from `spec/api-fixtures/`, so the fixture data is one file each:

- `api-fixtures/characters.json`: `/api/characters` and `/api/nearby` (the characters, the player, the nearby ids).
  The Studio MCP (`ostimvn-studio/tools/studio-mcp/data.js`) falls back to the same list when no server answers.
- `api-fixtures/portraits.json`: the fixture portrait packs that stand in for mod packs, a playing story, and the
  expected `/api/portraits` rows for Lydia (`tools/test-portraits.js` and the app's cargo test check them).

Formats of the DLL's routes: `spec/schema.md` (portraits, the web server) and `docs/api.md`. Routes only the mock
has are the Studio's own (`/api/studio/*`, the live MCP link, the app's setup); the DLL never serves them.

| route | method | DLL (`Web.cpp`) | Studio server (Rust) |
|---|---|---|---|
| `/api/info` | GET | yes | yes |
| `/api/settings` | GET, POST | yes | yes |
| `/api/characters` | GET | yes | fixture |
| `/api/nearby` | GET | yes | fixture |
| `/api/scenes` | GET | yes | yes |
| `/api/actor-types` | GET | yes | yes |
| `/api/scripts` | GET | yes | yes |
| `/api/apply` | POST | yes | yes |
| `/api/packs` | GET, POST | yes | yes |
| `/api/pack-settings` | POST | yes | yes |
| `/api/portraits` | GET | yes | yes |
| `/api/portrait` | PUT, DELETE | yes | yes |
| `/api/portrait-settings` | GET, POST | yes | yes |
| `/api/ostimnet` | GET | no | yes |
| `/api/furniture-types` | GET | no | yes |
| `/api/studio/packs`, `/pack`, `/new`, `/copy`, `/save` | GET / POST | no | yes |
| `/api/studio/export`, `/mod-file` | POST | no | yes |
| `/api/studio/gamedata`, `/plugins`, `/plugin`, `/script`, `/scene-ids` | GET | no | yes |
| `/api/studio/snapshot` | GET | no | yes |
| `/mcp`, `/api/mcp/poll`, `/reply`, `/status`, `/bye`, `/code` | GET / POST | no | yes |
| `/api/app/*` (info, detect, setup-done, source, instance, scan, browse, open, prefs, install-mod, mo2-mods) | GET / POST | no | yes |

Known differences (2026-12-09): `/api/ostimnet`, `/api/furniture-types`, `/api/studio/*`, the MCP link and
`/api/app/*` only in the Studio's server. With a portable game snapshot (`ostimvn-studio/docs/studio-getting-started.md`,
`snapshot` in the machine config and no live load order) the server answers `/api/scenes`, `/api/ostimnet`,
`/api/actor-types`, `/api/characters`, `/api/nearby` and `/api/studio/gamedata` from it, and `/api/studio/plugins` /
`/plugin` with 409 (a snapshot has no plugin files).
