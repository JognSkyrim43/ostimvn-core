# OStim VN: licensing (draft)

Not legal advice. Findings checked on 2026-12-03 against the local checkouts and the upstream pages listed at the end.

## 1. Result

- **OStimVN.dll and the repo: GPL-3.0-or-later.** This is not a free choice: CommonLibSSE-NG (alandtse `ng`, the
  pinned submodule `extern/commonlibsse-ng`) is now GPL-3.0-or-later with a Modding Exception and a GPL-3.0 Linking
  Exception. Its README: a plugin that statically links it "forms a combined work with it and must itself be
  licensed under the GPL-3.0-or-later (or a GPL-compatible license)". The older MIT licence is kept there only for
  history (`licenses/LICENSE-MIT.txt`). The brief's "CommonLibSSE-NG (MIT)" is out of date.
- The GPL-3 OStim NG question becomes moot: `dll/include/OStimVN_OStimAPI.h` (declarations re-typed from OStim NG's
  GPL-3 `ModAPI` headers) and `dll/papyrus/stubs/O*.psc` (signatures copied from OStim NG) live in a GPL-3 project.
- **No licence conflicts found.** Everything else is MIT, BSD, Apache-2.0 or GPL-3-or-later, all compatible with
  GPL-3.0-or-later.
- **Recommended additional permission** (GPL-3 section 7, we can grant it for our own code): works that only use
  OStim VN's documented interfaces (script pack and portrait pack files, calls to `OStimVN.psc`, ModEvents, the local
  web API) may be distributed under any terms. Text below in section 4.
- **Content licences:** examples (`examples/`), the JSON schemas (`spec/*.schema.json`), the placeholder portraits
  (`packs/ostimvn-placeholders`, drawn by our own script) and `tests/packs/ostimvn` under **CC0-1.0**, so writers can copy
  them into packs with no strings. Docs under GPL with the code (simplest) or CC BY 4.0; recommended: GPL with the
  code, no extra licence to track.

## 2. Per-component table

| Component | Where | Licence | Shipped to players? | Obligations |
|---|---|---|---|---|
| OStim VN DLL source | `dll/src`, `dll/include` | GPL-3.0-or-later (ours) | as `OStimVN.dll` | Source for every binary (tag link), LICENSE in the archive |
| OStim NG API declarations | `dll/include/OStimVN_OStimAPI.h` | derived from OStim NG, GPL-3 | compiled in | Keep the header's credit to OStim NG; GPL-compatible (we are GPL-3-or-later; OStim's LICENSE file is GPL-3, check whether "or later" applies; our "or later" still allows GPL-3 use) |
| OStim Papyrus stubs | `dll/papyrus/stubs/OThread.psc`, `OThreadBuilder.psc`, `OActorUtil.psc`, `OFurniture.psc` | from OStim NG, GPL-3 | no (compile-only) | Keep the "copied from OStim NG" comment |
| MCM Helper / PapyrusUtil stubs | `dll/papyrus/stubs/MCM_ConfigBase.psc`, `StringUtil.psc` | signatures only, written by us | no | none (interface declarations); keep the "compile-only stub" note |
| CommonLibSSE-NG | `extern/` (planned submodule) | GPL-3.0-or-later WITH Modding Exception AND GPL-3.0 Linking Exception | statically linked | DLL must be GPL-compatible; corresponding source; keep its COPYING + EXCEPTIONS.md in THIRD-PARTY-NOTICES |
| hde64 (inside CommonLib) | CommonLib `licenses/LICENSE-hde64.txt` | BSD-style | linked | reproduce copyright + licence |
| Magelight UI API header | `MagelightUI_API.h` (vendored in `extern/magelight`, commit `7f18fb6…`) | MIT (Magelight UI page: "Open source, MIT"; the header has no notice of its own) | compiled in (header only) | include Magelight's MIT notice; when vendoring into `extern/magelight/`, copy its LICENSE from the upstream repo |
| cpp-httplib | vcpkg | MIT | linked | notice |
| nlohmann-json | vcpkg | MIT | linked | notice |
| fmt | vcpkg (via CommonLib) | MIT (with optional binary exception) | linked | none required for binaries under fmt's exception; include anyway |
| spdlog | vcpkg | MIT | linked | notice |
| DirectXMath, DirectXTK | vcpkg | MIT | linked if used | notice |
| simpleini | vcpkg | MIT | linked if used | notice |
| toml11 | vcpkg | MIT | linked if used | notice |
| rapidcsv | vcpkg | BSD-3-Clause | linked if used | notice |
| xbyak | vcpkg | BSD-3-Clause | linked | notice |
| Overlay page | `view/` (no third-party code; no external fonts or CDNs) | GPL-3.0-or-later (ours) | yes | none extra |
| MCM and data | `data/` (esp made with houseCARL, MCM config, script, ini, readme) | GPL-3.0-or-later (ours) | yes (main file) | none extra |
| Papyrus API | `dll/papyrus/OStimVN.psc` | GPL-3.0-or-later + section 7 permission | yes | permission text so callers are free |
| Built-in packs | `tests/packs/ostimvn` (dev installs only), `packs/ostimvn-placeholders` | CC0-1.0 (recommended) | yes | none |
| Examples | `examples/` | CC0-1.0 (recommended) | inside the Studio exe; Jenassa as its own archive | none |
| Studio, harness, anim preview | `view/dev/` | GPL-3.0-or-later (ours) | inside the Studio exe | none extra |
| three.js r160 | today from cdn.jsdelivr.net (importmap in `view/dev/anim.html`, `view/dev/studio/index.html`) | MIT | not shipped (to be vendored) | vendor `three.module.js` + `OrbitControls.js` with three.js's LICENSE |
| osv-anim | `tools/osv-anim` | GPL-3.0-or-later | linked into the Studio exe | source by the tag link, LICENSE, keep the vendoring notes |
| mudcrab decoder (in osv-anim) | `tools/osv-anim/src/animation/*` | GPL-3.0-or-later | inside osv-anim.exe | keep "vendored from mudcrab, commit 9464e9f…" headers; **replace the local folder path in line 1 with the public URL** |
| osv-anim Rust deps | `Cargo.lock`: color-eyre, log, serde_json (+ transitive) | MIT / Apache-2.0 dual | inside osv-anim.exe | generate notices with `cargo about` or `cargo license` at release |
| frontend-design skill | `.claude/skills/frontend-design` (anthropics/skills @6e83444) | Apache-2.0 | no | if kept in the public repo: keep LICENSE.txt, note changes; recommended to leave `.claude/` out of the public repo |
| unslop-ui skill | `.claude/skills/unslop-ui` (@78cf65d) | MIT | no | same: keep LICENSE if published |
| Scene preview data | `out/anim*`, `out/skeletons` (the decoded clip and skeleton files) | other authors' animation data | no | don't ship the decoded files themselves; each user decodes their own installed packs. Pictures and recordings made from them are fine, like any gameplay media: screenshots, stick-figure stills or videos, GIFs, on Nexus pages, docs or demo sites. Name the animation packs shown. |

## 3. THIRD-PARTY-NOTICES.txt (to assemble)

Goes in the main archive at `OStimVN/docs/THIRD-PARTY-NOTICES.txt` and in the repo root. Contents, in this order:

1. Header: "OStim VN is free software under the GNU GPL version 3 or later. Source: <github url>/tree/v<x.y.z>."
2. CommonLibSSE-NG: copyright line from its repo, the licence id, and EXCEPTIONS.md verbatim.
3. hde64: the BSD text from `licenses/LICENSE-hde64.txt`.
4. Magelight UI API header: MIT text with Magelight's copyright line (from its GitHub LICENSE).
5. For each vcpkg package: the copyright file from `vcpkg_installed/x64-windows-static-md/share/<pkg>/copyright`
   (cpp-httplib, nlohmann-json, fmt, spdlog, directxmath, directxtk, simpleini, toml11, rapidcsv, xbyak).
   `tools/release.ps1` can concatenate these automatically.
6. OStim NG: "The OStim NG mod API declarations in this program are derived from OStim NG (GPL-3), https://github.com/VersuchDrei/OStimNG."

The Studio archive adds `THIRD-PARTY-LICENSES-studio.txt` (the Rust crates' licence texts, `tools/studio-app-licenses.js`).

## 4. Additional permission text (draft; now in LICENSE-EXCEPTIONS.md and docs/api.md)

> Additional permission under GNU GPL version 3 section 7
>
> As a special exception, the copyright holders of OStim VN give you permission to create and distribute, under
> terms of your choice, works that interact with OStim VN only through its documented interfaces: script pack and
> portrait pack files (JSON and images under `Data/OStimVN/`), Papyrus scripts that call the functions declared in
> `OStimVN.psc` or receive its ModEvents, plugins that start scenes through it, and programs that use its local web
> API. Such works are not considered derived from OStim VN by reason of that use. This exception does not cover
> modified versions of OStim VN itself, and it does not change the licences of third-party components.

Note: this permission only covers OStim VN's own code. It does not grant anything for OStim NG or CommonLibSSE-NG,
which story mods don't link anyway (a JSON pack or a Papyrus script calling `OStimVN.psc` doesn't contain them).

## 5. What the Nexus permissions panel should say

- Other user's assets: none included (all third-party code is open source and credited in THIRD-PARTY-NOTICES).
- Upload / modification / conversion permission: yes, under the GPL-3.0-or-later; credit and a link back required;
  source must stay available.
- Asset use: the placeholder portraits and examples are CC0.
- Commercial use: the GPL allows selling, but Nexus forbids paywalling mods; state "no paid versions on any site".
- Fork/AI permission fields (new on Nexus from 2026-11): "forks allowed (GPL)"; AI-use disclosure: "AI-Generated
  Content".

## Sources

- CommonLibSSE-NG licence and exceptions: https://github.com/alandtse/CommonLibVR/blob/ng/README.md (and in the
  submodule `extern/commonlibsse-ng`: `README.md`, `EXCEPTIONS.md`, `licenses/README.md`)
- Magelight UI ("Open source, MIT. Source, docs and examples on GitHub."): https://www.nexusmods.com/skyrimspecialedition/mods/193303
- OStim NG (LICENSE = GPL-3): https://github.com/VersuchDrei/OStimNG (`LICENSE` in that repo)
- mudcrab (GPL-3.0-or-later): https://github.com/Mudcrab-Team/mudcrab
- three.js licence (MIT): https://github.com/mrdoob/three.js/blob/dev/LICENSE
- Python licence (PSF): https://docs.python.org/3/license.html
- Nexus permissions rules: https://help.nexusmods.com/article/28-file-submission-guidelines
