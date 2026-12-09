# Contributing to OStim VN

- **Licence:** code is GPL-3.0-or-later (inbound = outbound). Sign off your commits (`git commit -s`, Developer
  Certificate of Origin).
- **Story packs** are not taken into this repo: publish them as your own mod that requires OStim VN (`docs/api.md`).
  Small examples are welcome in the Studio repo
  (https://github.com/JognSkyrim43/ostimvn-studio, `examples/`).
- **Before a pull request:**
  - `node tools/run-tests.js` (or `tools\run-tests.ps1`): every test suite, the privacy, SFW and `.pex` checks,
    with one total; `--native` adds the DLL's unit tests; `--only <name>` runs one suite;
  - for UI changes, the Studio repo's `tools\ui-shot.ps1` at 2560×1440 and 1920×1080, and a new scenario in `overlay-dev/scenarios.js`;
  - CI runs the fast checks on every push and pull request, and builds the DLL on pull requests.
  - `node tools/privacy-check.js` (tracked files and your unpushed commits): no personal names, e-mail addresses,
    home folders or machine paths in the change. Put your own paths in `local.config.json` (git-ignored), never in
    code or docs;
  - recompiled `.pex` files go through `node tools/pex-scrub.js` before they are committed.
- **Logs** in issues and PRs: attach `OStimVN.log`, not save files.
- **AI use:** say in the PR whether and how AI tools wrote the change. Most of this project was written by an AI agent
  (`AGENTS.md` has the working notes).
- Setup and builds: `docs/development.md`.
