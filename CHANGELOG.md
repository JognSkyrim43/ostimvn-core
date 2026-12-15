# Changelog

## Unreleased

- Fixed: A toy, plug, ring or strap-on a story put on vanished when a later beat swapped the actors' positions (OStim restarts the scene to swap them and takes such items off). OStim VN now puts the story's items back on the same actors after the swap, leaves off what a beat took off, and forgets them when the story ends.
- Fixed: A replay played the first run's route after a different choice (College 09: Void salts picked in the replay, the Glow dust beats played). A replay's choices now steer its own routes; the flags they set count for that replay only, and the saved story keeps the first run's choices (docs/api.md, "Replaying a finished story").
- Changed: Replaying a finished story shows its effects again. During a replay OStim VN sends `OSV_ReplayStart`, `OSV_ReplayBeat`, `OSV_ReplayBack` and `OSV_ReplayEnd` (never `OSV_Beat`, `OSV_Choice` or `OSV_ScriptEnd`) and applies only the effect flags (`*.fx.*`) of a beat's `sets`, so a story mod can play its wards, overlays and invisibility again and reset them at the replay's start and end, while quests, rewards and journal entries stay as the first play left them (docs/api.md, "Replaying a finished story").
- Fixed: A beat that swaps the actors' positions no longer makes Cinematic OStim Camera hand the view back and start over. OStim restarts the scene to swap positions; Cinematic OStim Camera now films on across the restart.
- Changed: When Cinematic OStim Camera films a story page that shows no one, OStim VN asks it for a new shot up to four times (was two) before it leaves the shot as it is.
- Fixed: With a Cinematic OStim Camera build that has no `CutNow`, a shot of a wall, a painting or an empty bath stayed on screen for whole stories. OStim VN now stops that camera, shows its own shot of every face until the scene moves to the next position, and starts Cinematic OStim Camera again. Its later cuts are checked every few seconds on every page, and a face hidden under the text box counts as out of frame.
- Fixed: "Snap to nearby bed" missed beds a few steps away: bedding or a canopy on the bed counted as a wall, and an NPC's own bed counted as taken because their sleep package reserves it. Stories now start on the player's bed in the Hall of Attainment and on Colette's bed.
- Added: `OStimVN.SetNextFurniture(ref)`: a story mod can name the bed (or other furniture) the next start uses.
- Fixed: In Russian, the choice header "What do you do?" and the seated watch's "You, seated" were in English (all panel languages now have them).
- Fixed: OStim VN no longer sends story memories to SkyrimNet while SkyrimNet's Global AI is off, or in an automated playtest (`[Dev] Testing = 1` or `OSTIMVN_TESTING=1`). The first version of this fix asked SkyrimNet for the switch under the wrong name and always got "on"; it now reads SkyrimNet's own config file and asks its API under the right name.
- Fixed: The story camera now notices when a face is hidden behind another actor's head (it saw through heads before and called such shots good), checks a transition page again a few seconds in and fixes the view if no one is still in frame, and checks the first page after a swap or join. After a swap, Cinematic OStim Camera films your new scene even when it couldn't film the watch before it.
- Fixed: The story camera checked its own shot only before placing it, so the log could say every face was in view while the screen showed a wall (07b after the swap). The shot is now checked on screen a second after it is placed and moved to another spot when it shows no one, checked again on each later page while it holds, and Cinematic OStim Camera's shots after it are watched again. A face counts as hidden behind another actor's shoulders or hair, not only the middle of the head, and a bystander standing in front of the camera counts as in the way.
- Fixed: A watch from a chair with the watch camera on Auto looks at the couple from the chair at eye level. Cinematic OStim Camera filmed it from straight above; it still films seated watches when the watch camera is set to Cinematic OStim Camera.
- Fixed: A seated watch with `setup.seat.summon` looks for a chair a little farther out before it conjures one, and a conjured chair stands at least 280 units from the scene (one appeared inside a summoning circle, next to the couple).
- Fixed: The panel's "Story:" before the title is translated (Russian, German, French, Spanish, Polish, Ukrainian).
- Fixed: The game no longer crashes about a second after a conjured creature (`summon`, e.g. a werewolf) leaves at the end of a story. The creature is disabled first and removed a few seconds later.
- Fixed: In a watch story the "You" portrait now matches your character's sex (a male watcher got a female portrait).
- Fixed: Back no longer plays an undressing animation again on actors who have already taken those clothes off. It goes to where that animation ended. Back still doesn't put clothes back on.
- Added: `OStimVN.ThreadState(threadId)` for story mods that move the cast (docs/api.md "Travel before a player story"): 1 the story runs, 0 it is still starting, -1 it is over. A story booked in a conversation starts about two seconds after travel, and `OThread.IsRunning` says false until then.
- Added: A camera selector on the panel (and the C key): the cinematic view, or the view from any actor's eyes, yours included. The camera follows their head and hides their own head, hair and headgear. Creatures with a head bone work too. Cinematic OStim Camera pauses meanwhile and takes the scene back after. The choice holds for the scene.
- Fixed: With Improved Camera's first person, the panel's view was from inside your own head (hair, teeth, helmet). While the panel shows, your head is hidden now. MCM: Story options > Hide your head in first person.
- Added: A seated watch can conjure a chair when no free chair or bench is near (`setup.seat.summon`); it fades away when nobody sits on it any more. Studio sets it in the seat row, next to the "no furniture, stand" option.
- Fixed: A watch story with a conjured actor (`summon`) that ends with a swap no longer loses that actor during the swap. The actor stays for the next story and leaves when it ends. If the swap can't happen, it leaves after the watch as before.

- Added: With Cinematic OStim Camera, a story that moves from standing to lying (or kneeling) gets a new shot half a second later, instead of the old shot staring at the ceiling for 6-12 seconds. Needs a Cinematic OStim Camera build with `CutNow` (sent upstream); older builds work as before. MCM: Story options > New camera shot when the pose changes.
- Added: With Survival Mode (also Survival Mode Improved and Starfrost) you don't get colder during OStim VN's scenes. Warming up still counts. MCM: Story options > Keep warm during scenes.

## 0.16.0

- Added: Story mods can move the cast to another place before a story starts (`OStimVN.TravelCast`, docs/api.md "Travel before a player story"), and bring them back after. The College's love room uses it.
- Added: A seated watch can end with a swap: one of the two gets up and takes your chair, and you take their place in the scene. If you fit their spot, the scene carries on as it was; if not (a man taking a woman's spot), it restarts in a scene that fits, with the other actor's excitement and clothes kept. The screen goes black for the few seconds it takes. If the swap can't happen (someone is too far away, a fight, no story fits), you get a message and the story stays on its last page. Stories need API 5 for this; Studio 0.16.0 can set it up.
- Added: In a watch story you can sit down. The story finds a free chair (or bench) near the couple and seats you in your own scene while they carry on. A button on the page (or the V key, which you can change) switches the view between them and you, and the story can switch it too. With no free chair you stay standing and the story plays as before. Leaving, ending the story, walking away, combat and loading a save all get you up again. Stories need API 5 for this; Studio 0.16.0 can set it up.
- Fixed: With Improved Camera, Cinematic OStim Camera films a watch story that starts right after one of your own scenes. The zoom such a scene leaves behind counts as Improved Camera's first person, and COC wouldn't film. The zoom goes back to yours when the watch ends.
- Fixed: The first line of a story no longer stays blank when the story before it was stopped on that same line.
- Changed: A fight ends any watch story, seated or not.
- Added: Stories can start on a nearby bed. With "Snap to nearby bed if free" on (Studio: Story → Scene setup → Furniture), the story starts on the nearest free bed or bedroll within the radius (default 512, same floor, in sight: not through a wall), and lying and kneeling scenes play on the mattress. With no free bed, the same scene plays on the floor where you stand. Off by default; existing stories don't change.
- Changed: A story that started on the floor can't jump to a scene that needs a bed; the log says why. Before, the jump went through with no bed under the actors.
- Fixed: Watch stories no longer end with a generic line that talks as if the player was in the scene.
- Added: Watch stories can have a climax before the end and then go on, for example to an afterglow scene where the couple lies together and talks. This needs OStim Standalone 7.5.2a. On other OStim versions, if OStim ends the scene after the climax, the text stays on screen and Next closes the story.

## 0.15.0

- Changed: Version number now matches OStim VN Studio.
- Added: Actors can swap places mid-scene, for example a sub/dom swap. Give a beat `positions` with the cast in the new slot order (`["lydia", "player"]`); the order holds until another beat changes it, and Back restores it.
- Added: Quest starts and story endings can summon actors by base form, with optional conjuration effects (API 4). A start can use the summoned actors in its cast. Temporary summons are dismissed after the story and cleaned up when loading an unfinished run. Watch stories that summon creatures need Studio 0.14.1 or newer.
- Changed: Studio uses the defining plugin for character IDs, so actors like Lydia work in summon watch stories even when another plugin overrides them.
- Changed: During your story scene, quest markers on the cast are hidden and load doors stay closed. The normal camera returns after the scene if free camera is still on.
- Changed: The actor tabs keep the story's cast names through the last line. SkyrimNet memories use those names for the other actors and format lists of three or more actors correctly.
- Changed: Summons wait for 3D and AI before configuring the actor and use the actor-value interface for the running Skyrim version.
- Fixed: The story list loads on the first scene after starting the game, without a Reload. If reading it fails, the panel says so and keeps the last good list.
- Changed: The dev installer detects stale staging files, including when the DLL was built outside the checkout. Use `-Force` to skip the check.
- Changed: The GPL text is in `LICENSE` and the existing permissions for story mods are in `LICENSE-EXCEPTIONS.md`.

## 0.14.0

- Actors can swap places mid-scene, for example a sub/dom swap. Give a beat `positions` with the cast in the new slot order (`["lydia", "player"]`); the order holds until another beat changes it, and Back restores it.
- The story list loads on the first scene after starting the game, without a Reload. If reading it fails, the panel says so and keeps the last good list.
- Quest starts and story endings can summon actors by base form, with optional conjuration effects (API 4). A start can use the summoned actors in its cast. Temporary summons are dismissed after the story and cleaned up when loading an unfinished run. Watch stories that summon creatures need Studio 0.14.1 or newer.
- Studio uses the defining plugin for character IDs, so actors like Lydia work in summon watch stories even when another plugin overrides them.
- The actor tabs keep the story's cast names through the last line. SkyrimNet memories use those names for the other actors and format lists of three or more actors correctly.
- During your story scene, quest markers on the cast are hidden and load doors stay closed. The normal camera returns after the scene if free camera is still on.
- Summons wait for 3D and AI before configuring the actor and use the actor-value interface for the running Skyrim version.
- The dev installer detects stale staging files, including when the DLL was built outside the checkout. Use `-Force` to skip the check.
- The GPL text is in `LICENSE` and the existing permissions for story mods are in `LICENSE-EXCEPTIONS.md`.

## 0.13.0

- Split into two repos: the mod is here, the Studio moved to
  [ostimvn-studio](https://github.com/JognSkyrim43/ostimvn-studio). Versions 0.9.0 to 0.12.0 came from the earlier
  combined repo.
- Studio fixes: the app no longer skips packs made for API 3 (all watch stories), and would_play gives a story's
  versions the same fields from the main story as the game does, watch stories included.
- The example and test stories in the repos are SFW stand-ins now. The mod plays any story the same as before.
- SkyrimNet (optional): when a story ends, each character in it remembers a short summary of what happened. It comes up
  in later conversations, not on the spot. Stories can write their own summary (`memory`, also per end beat, and
  `memoryInterrupted` for a story cut short); others get a generic line. MCM > Story options > SkyrimNet turns it or
  the generic line off. Without SkyrimNet nothing changes.
- The test fixture for quest starts on Activate is now a greeting on human NPCs (`spec/fixtures/OSVEx_GreetActivate.esp`).
