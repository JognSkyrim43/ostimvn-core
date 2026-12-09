<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo.webp">
    <img alt="OStim VN: visual novel dialogue for OStim" src="docs/images/logo-light.webp" width="700">
  </picture>
</p>

OStim VN is a Skyrim SE/AE mod that shows OStim scenes like a visual novel: a dialogue box with names and portraits
over the scene. You read at your own pace, and in a story your choices move the scene along.

This repo is the mod itself: the SKSE plugin, the overlay, the Papyrus scripts and the story format. The app for
writing stories, OStim VN Studio, lives in [ostimvn-studio](https://github.com/JognSkyrim43/ostimvn-studio).

- Dialogue box with names and portraits whose expressions follow the scene
- Branching stories: click to read on, pick choices, and the scene follows
- Story mods can add quests: a dialogue line on an NPC, journal entries, map markers
- A small control bar: excitement, speed, free camera, end scene
- Settings in the overlay and in the MCM, dialogue in several languages

Beta. Please report bugs on the [issue tracker](https://github.com/JognSkyrim43/ostimvn-core/issues) and attach
`OStimVN.log`.

## Requirements

- Skyrim SE or AE with [SKSE](https://skse.silverlock.org/) and
  [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [OStim Standalone](https://www.nexusmods.com/skyrimspecialedition/mods/98163) 7.4a or newer (tested with 7.5.2a)
- Magelight UI 1.9.2 or newer
- [Cinematic OStim Camera](https://www.nexusmods.com/skyrimspecialedition/mods/198336). Without it the text box covers
  the actors.
- Optional: SkyUI and MCM Helper for the MCM
- Optional: [OCreatures](https://www.loverslab.com/files/file/49059-ocreatures/) 2.1.12 or later, only for stories
  with creatures

If OStim or Magelight UI is missing or too old, a message in the top-left corner says so when you load a game.

## Install

1. Download `OStimVN-<version>.7z` from the [releases page](https://github.com/JognSkyrim43/ostimvn-core/releases).
2. In Mod Organizer 2: Install a new mod from archive, pick the file, tick the mod.
3. For the MCM, enable `OStimVN.esp` after `MCMHelper.esp` and `SkyUI_SE.esp`.

By default the overlay shows in scenes that story mods start. To get it in every OStim scene you are in, set
Mod Configuration > OStim VN > Overlay > Show the overlay to Every OStim scene. Left Alt hands the mouse to the camera
and back.

## Docs

- [Player guide](docs/player-guide.md): controls, settings, portraits, troubleshooting
- [Docs map](docs/README.md)
- [Story mod API](docs/api.md): start stories from quests and dialogue
- [Portrait packs](docs/packs.md)
- Writing stories: see [ostimvn-studio](https://github.com/JognSkyrim43/ostimvn-studio)

## Development

Build and tests: [docs/development.md](docs/development.md). `node tools/run-tests.js` runs the checks;
`node tools/run-tests.js --native` adds the C++ tests. Contributing: [CONTRIBUTING.md](CONTRIBUTING.md). Changes:
[CHANGELOG.md](CHANGELOG.md).

## Licence

GPL-3.0-or-later ([LICENSE](LICENSE)), with an additional permission and CC0 exceptions in [LICENSE-EXCEPTIONS.md](LICENSE-EXCEPTIONS.md). Third-party notices: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
