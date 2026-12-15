# OStim VN data schema (draft 1)

Two kinds of data drive the overlay: **portraits** (who is drawn, and how) and **scenes** (scripts: what is said, what
the OStim scene does, what the player chooses). Both come in packs (portrait packs, script packs) that the DLL loads;
the trigger lines for scenes without a script are `overlay/data/lines.js`. Script fields: `ostimvn-studio/docs/reference.md`. The shapes below are what the code reads. Open questions are marked **Q**.

## Portraits

### The image

| | |
|---|---|
| File | PNG with a transparent background (a cut-out: no box, no backdrop) |
| Facing | the figure **looks to the viewer's left**. The overlay mirrors a portrait that stands on the left, so everyone faces the middle. Art that looks right says `facing: "right"`. |
| Framing | head to hips, the figure centred horizontally, the bottom edge of the image is where the figure is cut off (it stands on the bottom edge of the screen) |
| Size | about 1024 wide × 1024–1536 tall. Drawn at the "Portrait size" setting (a share of the screen height), times `scale` |
| Eye line | about a quarter of the way down, so busts of different art line up |

**Q:** one fixed framing (head to hips) for everyone, or also full-body art with its own anchor?

### Characters and portrait packs

A character is identified by its **base NPC record from the game**: `"<plugin>|<local form id, 6 hex>"`, e.g.
`Skyrim.esm|0A2C8E` for Lydia (modded NPCs the same way); the main character is `player`.

Portraits come in **packs**: `Data/OStimVN/portraits/<pack>/pack.json` plus one folder per character, shipped by MO2
mods (one character or a whole town) or made by the player. A character uses one pack at a time. Layout, `pack.json`,
which image shows and the player's settings: **`docs/packs.md`** (schema: `spec/pack.schema.json`).

### The Characters page and the local web server

OStimVN.dll runs a small web server on `127.0.0.1:8790` (this computer only; `WebPort` in OStimVN.ini, 0 = off), the
way SkyrimNet serves its dashboard. It serves the page files, the portrait images and a JSON API. The portrait part
is below; the full list (also `/api/info`, `/api/settings`, `/api/scripts`, `/api/scenes`, `/api/actor-types`,
`/api/apply`) is in `docs/resources.md`.

| | |
|---|---|
| `GET /api/characters?q=&limit=` | NPCs from every loaded plugin (no query: the unique, named ones); a creature (a race without `ActorTypeNPC`) has `"creature": true` |
| `GET /api/nearby?radius=` | the main character and the actors near them |
| `GET /api/packs` / `POST /api/packs` | the installed packs / a new pack of the player's own |
| `GET /api/portraits?id=` | the character's images in every pack |
| `GET /api/portrait-settings` / `POST ...?id=` / `POST /api/pack-settings` | the player's settings (docs/packs.md) |
| `PUT /api/portrait?pack=&id=&emotion=` (body: PNG / WebP) / `DELETE` | add, replace or remove an image in a pack of the player's own |

The Characters page (`characters.html`) opens in a browser at `http://127.0.0.1:8790/characters.html` while the game
runs. In game, Settings > "Characters and emotions" opens it in your web browser. Search every character, see who is near
you, pick one: show or hide, which way the art looks, size, and the image for each emotion (drop a file or Upload).

**Q:** should NPCs without art get a rendered head shot from the game (as Prism does with Phantasm)?

## Scenes (scripts)

The script format (every field, its type, default and behaviour) is in `ostimvn-studio/docs/reference.md`; how a story plays is its
section 14. The formal schema is `spec/script.schema.json`. This file keeps how the overlay shows texts.

**Beat positions.** A beat may set `positions` to the full list of cast roles in OStim slot order.
Include `player` once in a player scene and omit it in a watch scene. Each actor appears once.
For example, in an FF scene where slot one leads, start with `setup.positions: ["player", "guide"]`
and put `"positions": ["guide", "player"]` on the beat where the guide takes over.
The order applies before the beat's scene and follows the chosen path until another beat changes it.
A change fades through an OStim thread migration: OStim NG can't reorder a running thread, so it stops the thread
and starts a new one on the same node, furniture and speed. The story and role bindings continue, and Cinematic
OStim Camera films on across it (OStim VN keeps the old thread's end from reaching its key script). The new thread
gets back the faces, the partial clothes and the story's equip objects: every `equip` type a beat put on and no later
`unequip` took off goes back on the same actor (matched by actor, not by slot), and the log says
`migration: re-applied N equip(s)`. A beat that equips the same type again needs no workaround: an item already on
stays one item. The list starts empty with each story (and each replay) and is dropped at its end. A refused
change logs a warning and leaves the order alone. A scene with the roles already mirrored (a `_Reversed` scene)
avoids the migration and its fade altogether.

**Clip beats.** When a beat's own scene is a clip OStim plays once and then leaves (a transition scene: an insert, an
undressing), the beat starts with the clip: its lines show, its `sets` and `OSV_Beat` go out and its actor ops (`equip`,
faces, excitement) and clothes apply while the clip plays, and Next and Back wait for the clip's end. One exception: on an
undressing clip (a scene id with `undress` in it, such as `OStim2PUndress*` or `OARE_*Undressing*`) the beat's
`undress` / `dress` waits for the clip's end, so the clothes come off on screen first. OStim's own transitions on the way
to a beat's scene are waited out as before: the beat starts when its scene is reached.

**Stories in a row (`then`).** An end beat's `then` (`{ story, furniture, ref, radius, fallback }`) keeps the OStim
scene going: the same people move to the furniture (OStim's ChangeFurniture, a short fade) and the next story plays.
The overlay shows no story for that moment, then the next one's title. Details: `docs/api.md` section 5, "Then".

### Languages

Only the dialogue is translated (lines, choices, script titles, cast role names). The page's own controls stay English.
A script pack has one main language (`pack.json` `"language"`, default English; the DLL puts it on each script as
`language`). Any `text` (a line, a choice) and a script's `title` is either a string in the main language or a map of
language codes with the main language in it (`ostimvn-studio/docs/reference.md` section 12):

```js
{ who: "partner", text: { en: "Your hands are cold.", ru: "У вас холодные руки.", de: "Eure Hände sind kalt." } }
```

- **Which language:** Settings → Language.
  "Auto" follows the game's language (`sLanguage` in Skyrim.ini, which the DLL reports as `state.lang`), else the
  browser's, else English.
- **Missing text:** a line without the language in use shows its pack's main language (else English, else the first
  language it has). Each miss is logged once to `OStimVN.log` (`i18n: no 'de' text for: …`), so a translator can find
  the gaps. The trigger lines (`overlay/data/lines.js`) are English.
- **The languages offered:** Auto comes first. Green languages have text in at least one installed story. Red
  languages are also selectable and use each story's fallback. English trigger lines do not count as story text.
  The overlay saves additional language codes supplied by story packs. Choose a language in the MCM to replace an
  overlay-only choice with one of the MCM languages.
- `{partners}` joins names with that language's "and" (`overlay/js/i18n.js`, `WORDS`).
- **Names:** a cast role's `name` (a text) is the speaker tab and the `{role}` / `{partner}` name of the actor bound
  to that role, in the language in use with the usual fallback. A role without a `name` shows the actor's game name.
- `osvdev-basic` is in English, Russian, German, French, Spanish, Polish and Chinese, and serves as the example. The
  translations are machine-quality: a native speaker should review them.

### Long text

- **A line longer than the box** (three lines at the current width and text size) is split into pages when it is shown.
  The split falls at a sentence end when it can, else between words, else between characters (Chinese and Japanese
  have no spaces). A split page shows "…" where it carries on. Next and Back step through the pages before they move
  to the next line, so nothing is cut off and the box never grows past three lines. Pages are measured again when the
  window size, text size or language changes.
- **A long speaker name** is cut with "…".
- **Choices** wrap inside a button no wider than 70% of the screen. A long list scrolls instead of reaching the top band.
- **Advice for authors:** one or two sentences per line, and a few words per choice with at most about six choices.
  Text in other languages runs longer (German and Russian run about 30% longer than English), and pages handle that.
- **Fonts:** Georgia and Bahnschrift cover Latin, Greek and Cyrillic. Chinese, Japanese and Korean fall back to
  Windows' own fonts (Microsoft YaHei, Yu Gothic, Malgun Gothic). Right-to-left text gets `dir="auto"`.

**Q:** translations as separate files (a translation pack for someone else's script, like portrait packs), instead of
inline maps. That is easier for translators who don't own the script, but harder to keep in step.

**Q:** a line that changes the scene mid-beat (e.g. a speed change on one line), or keep "one beat = one scene"?
**Q:** loops and returning to an earlier beat are allowed by the format (it is a graph); should Back then follow the
path taken (today) or the graph?
## Quest summon validation

`quests.schema.json` defines `start.summon`, `onEnd.summon`, and `endings.<beat>.summon` for API 4. Validate each
summon separately and point errors at its field, including the array index when present.

| Check | Checker message |
|---|---|
| The resolved form is missing from the target load order | `Summon base {base} is missing. Enable its plugin or choose another actor base.` |
| The form's record signature is anything other than NPC_ | `Summon base {base} must be an NPC_ actor base. Choose the base record for this actor.` |
| The key is `player` or appears twice in one array | `Summon actor key {as} is reserved or already used in this list. Choose a unique actor key.` |
| The anchor is neither `player`, a quest actor, nor a summon available earlier | `Summon anchor {at} is unavailable here. Choose the player, a quest actor, or an earlier summon.` |
| A named cast role matching `as` names a different base | `Cast role {as} names {id}, but this effect summons {base}. Make the bases match or leave the role unnamed.` |
| A story intended to use the summon has no compatible version or playable fallback | `No scene fits {as} ({type}) and the rest of this cast. Choose a compatible scene or add a fallback.` |

For a start, simulate its successful summon batch in the same cast checks as ordinary starts. Prefer the
summoned reference for its role or matching base. Use installed actor-type data and the full pairing, including
sex and actor count, when checking animation availability. The trigger actor only participates when the story needs
that actor. A story with a compatible fallback, including a supported solo fallback, can pass without a creature scene.
For an end effect, validate any later story validated against that summon. A standalone summon used for world effects
has no scene requirement. If a beat-specific end defines `summon`, it replaces the common `onEnd.summon` entirely.
