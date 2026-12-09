# Portrait packs

Portraits come in **packs**. A pack is a folder of character images with a `pack.json` that says what is in it. A pack
can hold one character ("Anime Lydia") or many ("Whiterun", "Bards College", "all Interesting NPCs followers"). Players
can have several packs for the same character and pick one per character. MO2 mods ship packs; the player's own
uploads go to an editable pack.

## Where packs live

```
Data/OStimVN/portraits/
  <pack id>/                 one folder per pack; the folder name is the pack id (a-z, 0-9, - and _)
    pack.json                what the pack is and which characters it has
    <character folder>/      one folder per character
      default.png            the default image
      happy.png              one image per emotion; any file name is an emotion (a-z, 0-9, - and _)
      shy.webp               PNG or WebP
```

Each pack has its own folder, so MO2 mods never overwrite each other: "Lydia Classic" and "Lydia Anime" install side by
side, and the player picks one on the Characters page.

### Two ways to name a character folder

1. **Readable names, listed in pack.json** (recommended for packs): `lydia/`, `ysolda/`, `jarl-balgruuf/`. pack.json
   maps each one to the character it shows.
2. **The convention, no listing needed**: `<plugin>/<local form id>/`, e.g. `Skyrim.esm/0A2C8E/` for Lydia, and
   `player/` for the main character. This is what the Characters page writes for the player's own uploads.

A character is the game's **base NPC record**: `"<plugin>|<local form id>"` (6 hex digits, as xEdit shows it without the
load-order prefix; for an ESL-flagged plugin, the last 3 digits padded to 6). It does not change with the load order,
and modded NPCs work the same way (`"Interesting NPCs.esp|01A2B3"`). The main character is `"player"`.

## pack.json

```json
{
  "name": "Whiterun Portraits",
  "author": "Someone",
  "version": "1.0.0",
  "description": "The people of Whiterun, painted.",
  "facing": "left",
  "scale": 1.0,
  "characters": {
    "Skyrim.esm|0A2C8E": { "folder": "lydia",    "name": "Lydia" },
    "Skyrim.esm|013BAB": { "folder": "ysolda",   "name": "Ysolda" },
    "Skyrim.esm|013BBD": { "folder": "balgruuf", "name": "Jarl Balgruuf", "scale": 1.05 },
    "Skyrim.esm|013BA1": { "folder": "carlotta", "name": "Carlotta Valentia", "facing": "right" }
  }
}
```

| Field | | |
|---|---|---|
| `name` | required | shown on the Characters page |
| `author`, `version`, `description` | | shown on the Characters page |
| `facing` | `"left"` (default) or `"right"` | the way the figures in this pack look. The overlay turns every portrait to face the middle. |
| `scale` | default 1 | a size correction for this pack's art |
| `characters` | | the characters in the pack, by id: `folder` (relative to the pack), `name` (for people browsing the pack), and per-character `facing` / `scale` |
| `characters.<id>.sex` | optional, `"F"` or `"M"` | the sex this entry matches for automatic selection. Omit it to match either. |
| `editable` | optional boolean | Only JSON `true` allows edits. The Characters page sets it when creating a pack. |
| `priority` | number, default 0 | Higher first when automatically sorting mod packs. Clamped to −1000 through 1000. Other types are ignored. |
| `role` | `"fallback"` or omitted | Use for generic art that should rank below regular mod packs. Other values are ignored. |

The formal schema: `spec/pack.schema.json`.

## The image

- PNG (or WebP) with a transparent background: a cut-out, no box, no backdrop.
- The figure looks to the viewer's left (or set `facing`), centred, head to hips, cut off at the bottom edge of the image.
- About 1024 wide and 1024 to 1536 tall. The eye line about a quarter of the way down, so different art lines up.
  The overlay shows a portrait 55% of the screen height by default (about 790 px at 1440p) and up to the full height
  at the largest Portrait size, so art taller than 1536 px only costs space. `node ostimvn-studio/tools/portraits/portraits.js shrink`
  makes a PNG smaller (lossless; `--size`, `--palette`: `ostimvn-studio/docs/portraits.md`).

**Facing.** The overlay stands the main character on the left and everyone else on the right and turns each portrait
toward the middle, so the overlay has to know which way your art looks (`facing`, pack-wide or per character). Judge
by the body (shoulders, chest, belt), not by the eyes: art with a turned body and a camera-facing head is common, and it
looks like it is leaving the screen when `facing` is wrong. Check a pack with

```
node tools/portraits/portraits.js facing <pack folder>
```

It lists every character with its facing and writes `out/facing-check.png`: each character as the overlay shows them on
the right of the screen. All of them must look left, toward the middle. For one that looks right, run
`node ostimvn-studio/tools/portraits/portraits.js facing <pack folder> --set colette=right` (a folder name or a character id; it edits
`pack.json`) and look at the sheet again. Art that is straight on can stay as it is.

With two or more figures on one side (a three-actor scene), the outer figure keeps to the screen edge and the inner
ones step back behind the dialogue box, so they don't overlap.

To make these images with an image model (one base, then each emotion as an edit of it, cut out automatically): `ostimvn-studio/docs/portraits.md`.

## Which image shows

The Characters page shows the pack in use and why it won. OStim VN resolves each character separately:

1. **Your pick.** Hide the portrait or choose any enabled pack with images for this character. The chosen pack wins
   regardless of its sex tag or whether it has a default image.
2. **Your portraits.** The `user` pack and packs made on the Characters page (`editable: true`), by name.
3. **Your pack order.** Mod packs you added to your order in the Packs tab, in that order.
4. **Story pack.** While a story plays, its story pack's `portraits` list, in the listed order.
   The Characters page shows “linked by story” with the name of the first linking story pack by folder ID.
5. **Mod pack.** Other mod packs, higher `priority` first, then by name. The player skips this tier.
6. **Fallback.** Mod packs marked `"role": "fallback"`, higher `priority` first, then by name.
7. **Placeholder.** The built-in `ostimvn-placeholders` pack comes last in automatic selection.

For `player`, a regular mod portrait can win automatically through the playing story's `portraits` list or your
pack order. With neither in effect, the picker uses your own portraits, an eligible fallback, or a placeholder.
You can also explicitly pick any enabled pack with player images.

Name ties use the pack folder ID. Disabled packs are skipped. During automatic selection a sex tag must match the
actor's known sex. OStim VN picks the highest eligible tier first, then prefers packs with a `default` within that
tier before applying its order, priority and name rules.
The chosen pack supplies the image for the actor's latest portrait emotion (set by `emotion` or `emotions`), then its own `default`. If it has neither,
the portrait is absent. Facing and size use the player's settings, then the pack's character entry, then the pack's settings.

## The player's settings

`Data/SKSE/Plugins/OStimVN/portraits.json`, written by the Characters page:

```json
{
  "characters": { "Skyrim.esm|0A2C8E": { "pack": "lydia-anime", "scale": 1.1 }, "player": { "hidden": true } },
  "packOrder": ["whiterun-portraits"],
  "disabled": ["lydia-classic"]
}
```

## Making a pack as an MO2 mod

```
Whiterun Portraits/                       the MO2 mod folder
  OStimVN/portraits/whiterun-portraits/
    pack.json
    lydia/default.png  lydia/happy.png  lydia/shy.png
    ysolda/default.png ...
```

Install it like any mod. The Characters page lists it under Packs and offers it for each character it covers.

## Built in

The repo has `ostimvn-placeholders` (`packs/`): two neutral silhouettes (made by `tools/make-placeholders.ps1`), for
the main character and Lydia. Dev installs (`tools/stage.ps1`) include it; the player release ships no portraits. It
is last in automatic selection and can be turned off in the Packs tab.
