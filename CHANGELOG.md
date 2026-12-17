# Changelog

## 0.18.0 (unreleased)

Refusals
- A start refused for `sexes` or `requirements` now says why: the console and OStimVN.log list the start scene, each slot and which actors fit it, and name the slot no one can take. `OSVCall check` prints the same.
- A quest start's default notice names that slot, e.g. `Lydia: Not now: slot 1 of <scene> is for a male actor (details: console ~)`. A start with its own refusal text keeps it.

## 0.17.0

Crash fix
- Fixed a crash on the load screen while loading a save (SkyrimSE.exe+0290130: the game read a cell's lighting template before it had set it up). OStim VN now catches that read. Skyrim 1.6.1170 only; on other game versions nothing changes.

Replay
- Replaying a finished story shows its effects again (wards, overlays, invisibility). Quests, rewards and journal entries stay as the first play left them. Story mods get `OSV_ReplayStart`, `OSV_ReplayBeat`, `OSV_ReplayBack` and `OSV_ReplayEnd` (docs/api.md, "Replaying a finished story").
- A replay's choices now steer the replay's own route. Before, a different choice still played the first run's route.
- The saved story keeps the first run's choices and flags.

Positions swap
- Cinematic OStim Camera keeps filming when a beat swaps the actors' positions. Before, it handed the view back and started over.
- Toys, plugs, rings and strap-ons a story put on go back on after the swap (OStim takes them off when it restarts the scene).

Camera
- OStim VN never switches Cinematic OStim Camera off. When its shot shows no one (a wall, a face cut off or under the text box), OStim VN asks it for a new shot, up to 4 times a page, then leaves it. This needs a Cinematic OStim Camera build with `CutNow`.
- The framing check reads the rendered frame's depth, so a curtain, a bed post or hair in front of a face counts as in the way. `DepthCheck = 0` in OStimVN.ini turns it off; try that if the graphics driver crashes during scenes.
- With Cinematic OStim Camera, a story that goes from standing to lying or kneeling gets a new shot half a second later (needs `CutNow`). MCM: New camera shot when the pose changes.
- The camera is better, not fixed. Some pages still get a bad shot, mostly in small rooms.
- New camera selector on the panel (or C): the cinematic view, or the view from any actor's eyes. That view follows the action: it looks at the nearest partner and where the bodies meet, and glides there when the scene changes.
- With Improved Camera's first person, your own head, hair and helmet are hidden while the panel shows. MCM: Hide your head in first person.

Summons and seats
- A seated watch can conjure a chair when no free chair or bench is near (`setup.seat.summon`). It fades when nobody sits on it. Studio 0.17.0 sets it in the seat row.
- A conjured actor in a watch story that ends with a swap stays for the next story instead of vanishing during the swap.
- Fixed a crash about a second after a conjured creature left at the end of a story.

Other
- After a story you are no longer left standing inside an actor or facing a wall.
- "Snap to nearby bed" finds beds a few steps away (bedding and canopies counted as walls, and NPCs' own beds counted as taken).
- With Survival Mode (also Survival Mode Improved and Starfrost) you don't get colder during OStim VN scenes. MCM: Keep warm during scenes.
- Back no longer plays an undressing animation again on actors who are already undressed.
- In a watch story the "You" portrait matches your character's sex.
- No story memories go to SkyrimNet while its Global AI is off.
- "What do you do?", "You, seated" and "Story:" are translated in every panel language.
- For story mods: `OStimVN.SetNextFurniture(ref)` names the bed or furniture the next start uses, and `OStimVN.ThreadState(threadId)` tells whether a story is starting, running or over (docs/api.md).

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
