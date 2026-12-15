# OStim VN: player guide

OStim VN shows OStim scenes like a visual novel. A text box with dialogue and portraits of the characters appear over
the scene, and a small bar of controls sits at the top. You read at your own pace. With a story (a "script"), reading
on also moves the scene on.

## Pick where a story begins

After a story's dialogue, choose **Here** to start or **Follow me** to lead the actors. Talk to the same
speaker again to open the follow menu.

- **Start the scene here** checks if the same story and cast can play here. If the spot won't work, the
  message tells you what to try, such as finding a free bed nearby. The actors keep following.
- **Keep following** closes the menu so you can lead the actors farther.
- **Stop following** ends the plan. You can still ask about the original story later.
- **Talk** opens the speaker's usual Skyrim dialogue. The original follow topics are still available there,
  including **This is the place.**

The actors stop following after 24 game hours, a wait or sleep of at least two game hours, combat involving
a follower, or about 20 seconds too far away or across a worldspace boundary. Loading a save ends any
temporary follow and releases the actors. The **Follow me before a story** toggle is under **OStim VN → Story options**.

## What you need

- Skyrim SE or AE with SKSE and Address Library
- OStim Standalone 7.4a or newer
- Magelight UI 1.9.2 or newer
- [Cinematic OStim Camera](https://www.nexusmods.com/skyrimspecialedition/mods/198336) (COC). The overlay is laid out
  for its cinematic bars: the controls and the text sit in the bars, and the scene plays between them. Without it the
  text box covers the actors.
- Optional: OStim Prism. To hide Prism while the overlay shows, add `OStimVNMenu` to `TrackedMenus` (section
  `[UIBehaviour]`) in Prism's ini. Without that edit, both show.
- Optional, for the settings menu in the game: SkyUI and MCM Helper, with `OStimVN.esp` enabled (see "Settings").
- Optional: [OCreatures](https://www.loverslab.com/files/file/49059-ocreatures/) 2.1.12 or later, for creature support:
  without it creature animations aren't available and creature stories don't play.
  OStim VN itself doesn't need it; only stories with creatures do (the examples Farkas and Ember require it, Farkas
  also its FlufyFox Animation Pack). The older OCreatures Reforged (`OCreaturesReforged.esp`) is not supported: its
  scene names differ.

If OStim or Magelight UI is missing or too old, a message in the top-left corner says so when you load a game.

Install OStim VN with MO2 like any mod and enable it. Portrait packs and story mods from other authors go in the same
way.

## Your first scene

The overlay appears in the scenes **story mods start through OStim VN** (a follower's dialogue that starts a story,
for example), when **you** are in the scene. Scenes you start yourself with OStim's key, and scenes other mods start
on their own, stay as they are: no overlay, no story. It never shows for scenes between NPCs.

Want the panel in every scene? In the MCM (Mod Configuration > OStim VN > Overlay) set **Show the overlay** to
**Every OStim scene**, or set `Show = all` in `SKSE\Plugins\OStimVN.ini` (see "Settings file"). Then every scene
you are in gets the overlay and its Play buttons, and stories made for a scene's start can begin by themselves.

- **The mouse is free** while the scene runs, and the scene keeps playing. Press **Left Alt** (the cursor key, the same
  key OStim Prism uses), **Esc** or the **eye** button to turn the camera with the mouse instead; **Left Alt** again
  brings the cursor back. The next scene gives the mouse back to the overlay too.
- If the scene has a **story**, its first line appears, and the top bar says **Story: <title>**. Otherwise short
  generic lines react to what happens.
- A story mod may come with versions of a story for different pairings (for example a man and a woman, or two
  women); the one that fits the scene's characters plays by itself. If none fits, the story doesn't start.
- If stories from your mods fit this scene, they show as **Play** buttons over the text box ("Stories for this scene").
  Pick one to play it in the running scene.
- For your first few scenes, the buttons at the top have names under them (Settings → Button labels).
- A story mod can also add **quests**: a line to pick when you talk to someone, a power to cast at someone (Warm your hands
  at a flame atronach), journal entries and map markers. When several stories fit, a menu asks which one to play; **Esc** closes it
  and nothing plays.

## Finish or replay a story

**The End** marks the final beat. On the last line, choose **Finish** to close the scene, or **Continue** if the
story leads into another one. Choose **Replay** to read the same version again with the same cast in the same
place, back in the opening scene, dressed as at the start, with the excitement reset. If the cast or placement check fails, the overlay leaves Finish or Continue available and shows a refusal
hint.

The **Replay** tag is visible while you read the rehearsal. Your original choices and quest progress stay saved.
You can choose different routes using the flags from the completed run, and **Finish** closes the rehearsal. **Offer replay at story end** is on by default
and can be turned off in the overlay Settings or under **OStim VN > Overlay** in the MCM.

## Controls

**Top bar, from left to right:**

| | |
|---|---|
| Names with thin bars | each character, with their excitement |
| `− ▮▮▮ +` | the scene's speed (hidden when the scene has only one speed) |
| Camera: **Cinematic** / **Lydia's eyes** | the camera selector (scenes you are in): each click goes to the next view, the cinematic camera or the view from one actor's eyes, your own included (**C** does the same while the cursor is up; change the key in Settings) |
| Eye: **Look** | the mouse turns the camera (Esc and Left Alt do too; Left Alt again brings the cursor back) |
| Arrows: **OStim** | switch to OStim's own menus (Prism) to pick moves yourself; the **OStim VN** button switches back |
| Gear: **Settings** | see below |
| ×: **End** | click once and it asks "End scene?"; click again within 3 seconds to end the scene |

**Text box:**

| | |
|---|---|
| Click the text, or **›** | the next line. In a story, past the last line the scene moves on |
| **‹** | the previous line. In a story, before the first line it goes back a step, and so does the scene |
| **…** in place of › | the scene is moving; wait a moment |
| **…** at the end of the text | the line goes on: click for the rest |
| Buttons above the box | a choice ("What do you do?"): pick one to continue the story; or, with no story playing, stories you can play |

**A story or not?** With a story, Next walks through it and moves the scene to match. Without one, Next past the last
line moves the scene one step (faster, then to another scene).

OStim's own auto mode still works with OStim's key. While it runs, the story waits. The panel has no auto-mode
button, and no setting that turns pages by itself: lines move on when you click. (Timed reading exists only in the
developers' tests.)

## Settings

There are two places, and they show the same values: change one and the other follows.
- **In a scene:** the gear on the panel (below).
- **The MCM:** pause menu > Mod Configuration > **OStim VN** (needs SkyUI, MCM Helper and `OStimVN.esp`). Three pages:
  - **Overlay:** **Show the overlay** (Never / Only story scenes / Every OStim scene), **Mouse cursor when a scene
    starts**, **Cursor key** (default Left Alt; keyboard, mouse or gamepad buttons; clear it for none), and the same
    looks as the gear: portraits, portrait size, text size, text background, button labels, dialogue language, and
    **Offer replay at story end**.
  - **Story options:** installed and currently playing stories, **Reload stories**, **Follow me before a story**,
    **Camera for watch stories**, and two bystander settings. **Keep bystanders away in private scenes** is off by
    default. **Bystander radius** controls how far the mod looks for nearby NPCs (500–2500 game units, default 1500).
    **New camera shot when the pose changes**, **Hide your head in first person**, **Keep warm during scenes** and
    **Marker over story givers** (all on; below). **SkyrimNet**: **Tell SkyrimNet what happened** and **Auto summary when the story has none** (below).
  - **Developer:** how much goes to the log, the web port of the Characters page (needs a restart) and its address,
    and the version of `OStimVN.dll`.

**The cursor key** (default **Left Alt**, like OStim Prism's): while the overlay shows, one press gives the mouse to the
camera, the next brings the cursor back. Then it does nothing else in the game. After you switch to OStim's own
interface (the **OStim** button), the key is left to Prism.

### Camera, warmth and story givers

- **New camera shot when the pose changes:** with Cinematic OStim Camera, when a story moves from standing to lying (or
  kneeling, or back), the camera cuts to a new shot half a second later instead of keeping the old one for several
  seconds. This needs a Cinematic OStim Camera build that has `CutNow`; with older builds the camera changes the
  shot on its own clock, as before.
- **The camera selector** (the camera button on the panel, or **C**): **Cinematic** is whatever films the scene
  (Cinematic OStim Camera, OStim's camera, Improved Camera). Each actor's name is the view from their eyes: the
  camera sits at their head and moves with it, looks at the action (the nearest partner's face and where the bodies
  meet, gliding there as the scene changes; the mouse looks around and the view drifts back after about 2 seconds),
  and their own head, hair and headgear are hidden so they don't block it. Creatures work when their skeleton has a head bone; one without isn't listed. The
  choice holds for the scene (if another camera mod takes the camera away, the panel asks for the view again a few
  times) and goes back to Cinematic when the scene ends. Cinematic OStim Camera pauses while you look through someone's
  eyes and picks the scene up again when you go back. Not in VR, and not in watch stories (they have **Look at**).
- **Choices and the end of a story:** when a choice, the end panel or an effect is on the page (not during an
  undressing or another short transition) and the camera shows none of the actors (a wall, the ceiling, the inside of
  your armour, a face cut off or hidden under the text box), OStim VN puts the camera at a spot that shows every face
  for that page. While Cinematic OStim Camera films, OStim VN asks it for a new shot (builds with `CutNow`); with
  older builds it stops Cinematic OStim Camera, shows its own shot until the scene moves to the next position, and
  then starts Cinematic OStim Camera again. Cinematic OStim Camera's own cuts are also watched on every page: a shot
  that shows no one for a few seconds is replaced the same way. The camera is left alone when you picked someone's
  eyes, in your own first-person view, in watch stories, and when you turned the camera yourself in the last few seconds.
- **Where you stand afterwards:** when a story leaves you standing inside another actor or facing a wall, you are moved
  a step to a free spot facing your partner (also after a trip back from a story's own room).
- **Hide your head in first person:** with Improved Camera's first person, while the OStim VN panel shows, your own
  hair, head and headgear are hidden, so the view isn't from inside them. They come back as soon as the panel goes or
  the camera leaves first person.
- **Keep warm during scenes:** with Survival Mode (also with Survival Mode Improved and Starfrost), you don't get
  colder while an OStim VN scene runs, even undressed in the snow. Warming up at a fire still counts. Frostfall and
  SunHelm aren't covered.
- **Marker over story givers:** a small marker floats above people near you who have a [VN] story topic for you
  right now. It goes away once the topic is gone (the story played, or its time or place no longer fits).

### Private stories

With **Keep bystanders away in private scenes** on, nearby bystanders in a private story get a temporary AI order to give you space, including
people who arrive after the story starts. Skyrim's routes determine how far they can get. The cast, followers,
children, guards, essential and quest-alias actors, OStimNet spectators, NPCs in dialogue, and creatures keep their
usual behavior. Nearby combat or hostility ends the temporary orders for the rest of that run. NPCs return to their
usual schedules when the story ends, is interrupted, or you load a save. Stories marked public leave nearby NPCs
on their usual schedules throughout.

### Watch scenes

Some stories are scenes between other people that you watch (two followers behind a door). The panel looks the same, your
own lines are thoughts, and the End button reads **Leave**: leaving lets them carry on. Their choices (stay, knock, step in) are
yours. The camera frames them the way it frames your own scenes (MCM > OStim VN > Story options > **Camera for watch
stories**: Auto, Cinematic OStim Camera, OStim's scene camera, My own view, or Use INI setting). Walking far away, changing cell, combat or loading a save ends the watch.

### SkyrimNet

With SkyrimNet installed, a story that ends leaves a memory: each character in it remembers a short summary of what
happened (the story's own, or a generic line when it has none) and can bring it up in later conversations. They don't
react to it on the spot. A story you end early is remembered only when its author wrote a line for that. Replay adds
nothing. Turn it off in MCM > OStim VN > Story options > **Tell SkyrimNet what happened**; **Auto summary when the
story has none** off keeps only the stories' own summaries. Without SkyrimNet these settings do nothing.

### The gear

- **Portraits:** show or hide them. **Portrait size:** how big they stand.
- **Text background:** a dark box behind the text. Turn it off for text over the scene.
- **Button labels:** names under the buttons at the top. On for your first few scenes, then off unless you turn it on.
- **Text size:** Small, Medium, Large.
- **Language:** **Auto** follows your game's language. For the story you are in (or played last), a language is green
  when the story has text in it and red when it doesn't (the story then shows its main language, usually English).
  Without a story nothing is coloured. The settings panel itself is translated into every language in the list;
  the story controls (The End, Replay) are translated for the languages that have them.
- **Review notes** (off by default): press **N** on a line or choice to leave a note for the story's author
  (`review-notes.md`).
- **Characters and emotions ↗:** opens the Characters page **in your web browser**. Alt-tab to it if the game runs full
  screen.

## Portraits: the Characters page

The page lists every character in your game, modded ones too, with search and "Near you". Pick one to:
- show or hide their portrait, and set which way their art looks and its size;
- pick which **pack** to use when several mods have art for them;
- add your own image for each emotion (default, happy, shy…): drag a file onto the card, or press Upload. Use a cut-out
  (transparent PNG or WebP) of the figure looking to the left.

**Show in game** makes the running game use your changes now.

Your own uploads are saved in MO2's **overwrite** folder, in the "My portraits" pack. If you clean overwrite they are
gone. To keep them, right-click overwrite in MO2 and choose **Create Mod**.

You can also open the page yourself while the game runs: http://127.0.0.1:8790/characters.html. It only works on your
own computer.

## When something doesn't work

The log is `Documents\My Games\Skyrim Special Edition\SKSE\OStimVN.log`.

| Problem | Check |
|---|---|
| No overlay in a scene I started myself | Intended: by default only scenes started through OStim VN (story mods) get it. In the MCM set **Show the overlay** to **Every OStim scene** (or `Show = all` in the ini) |
| A story mod's story never plays | It may have no version for your character's and partner's sexes (the log says `sexes`). Its requirements (a follower, a quest stage, a bed nearby…) may not be met; its README says what it needs. Stories that fit show as Play buttons |
| Stories go back when you load an older save | That is intended: story progress is kept in your save |
| No overlay at all | Was the scene started by a story mod (or is `Show = all` set)? Is the player in the scene? Are Magelight UI and OStim new enough? Is `OStimVN.dll` loaded (the log exists)? |
| OStim refuses to start a scene | OStim's "intended sex only" setting and the scene's actors; this is OStim's own rule |
| The Characters page says it can't reach the game | Start Skyrim (OStim VN must be enabled), then reload the page. Check `WebPort` in `SKSE\Plugins\OStimVN.ini` (0 turns the page off) |
| A portrait doesn't change | Press **Show in game** on the Characters page |
| No OStim VN page in the MCM | SkyUI and MCM Helper installed, `OStimVN.esp` enabled; on an old save the menu needs a few seconds after loading |
| Left Alt does something in Prism too | Tell us (the log says `input: cursor key hook in` when OStim VN takes the key); meanwhile pick another cursor key in the MCM |
| OStim asks "add actors?" or "who do you want to be?" when a story starts | Stories started through OStim VN skip these. If you still see them, the story mod started its scene without a start scene: tell its author (the log says `no start scene`) |
| Another mod's window pops up when a scene starts (for example OStimNet's "Configure scene") | That window belongs to the other mod; close it with Cancel. OStim VN doesn't change other mods' settings |
| OStimNet (SkyrimNet) undresses, changes the position or the mood, or stops the scene during a story | OStim VN asks OStimNet to stay out of its scenes, but OStimNet doesn't support that yet. Until it does, press **Cancel** in its "Configure scene" window: that leaves the scene to the story. Any other choice hands the scene to OStimNet's AI. Don't turn off **External scenes: Player thread** for this: it hides the window, but then the AI takes every scene over by itself |

## Settings file

`SKSE\Plugins\OStimVN.ini` (edit it in MO2). With the MCM installed, the MCM's values win over `Enabled`, `Show`,
`Cursor`, `CursorKey`, `LogLevel` and `WebPort`: change those in the MCM instead.
- `Enabled`: 0 turns the overlay off;
- `Show`: `api` (the default) shows the overlay only in scenes started through OStim VN (story mods); `all` shows it in
  every scene you are in, with Play buttons and stories that start by themselves;
- `Cursor`: the mouse is free while the overlay shows;
- `CursorKey`: the key that gives the mouse to the camera or the cursor back to the overlay (default 56 = Left Alt;
  keyboard 1-255, mouse 256-265, gamepad 266-281; 0 = none);
- `WebPort`: the Characters page's port (0 = off);
- `LogLevel`: how much goes to `OStimVN.log`;
- `PollMs`: how often the panel refreshes while a scene runs (milliseconds);
- `SkyrimNetMemory`, `SkyrimNetAutoMemory`: the two SkyrimNet settings (1 on, 0 off; the MCM's win); no memory is
  sent while SkyrimNet's Global AI is off;
- `PovFocus` (and `PovFocusSettleMs`, default 400): the view from an actor's eyes follows the action (the nearest
  partner's face and where the bodies meet) and glides there; 0 looks where the head faces;
- `CameraReframe` (and `CameraReframeDelayMs`, default 500), `HideHeadFirstPerson`, `SceneWarmth`, `QuestGiverMarkers`: the
  settings above (the MCM's win); `QuestGiverMarkerModel`: the marker's model, a path under `meshes`;
- `[Dev] Commands`: developer console commands; leave it at 0. `[Dev] Testing` (or the environment variable
  `OSTIMVN_TESTING=1`): an automated playtest; OStim VN then sends nothing to SkyrimNet.
