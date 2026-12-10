# Summon in-game test

Use a disposable female-player save with a living Lydia, OCreatures' `OCrAtronachFlameIdleFX`,
`OCrTrollIdleFC` and `OCrWerewolfIdleFC` scenes, and the animation assets from
`OCreatures - Billyy (fork)` and `SLALAnimObjBillyy.esp`. Use a build with API 4 and an OStim
version that supports watch migration.

The story pairings leave creature sex open. The flame idle and the test-only Join scene also leave
it open. The Troll and Werewolf idles specify a male creature in OCreatures itself, so those scene
slots still follow OStim's Intended Sex Only setting.

Put this pack's JSON files under `OStimVN/scripts/summonqa/` in a test mod. Copy
`spec/fixtures/OSVDev_Summon.esp` to the mod root and `spec/fixtures/OSVDev_Summon.seq` into its
`SEQ/` folder. Copy `spec/fixtures/SummonQAJoinIdle.json` to `SKSE/Plugins/OStim/scenes/SummonQA/`
and enable the plugin. The quest gives the powers on load. The test-only Join scene takes the
installed flame atronach idle and puts a third actor at an offset so a join can be tested with
Lydia and the atronach still present.

## Talk to Lydia and watch

Recruit Lydia as a follower, take her somewhere with room to stand, and pick **[VN] Could we light
the trail?** The flame atronach should appear near Lydia. Lydia and the creature join the watch
scene while the player stays outside the cast. Neither should start combat.

- **Keep watching.** Advance the last line and check that the summon is dismissed after the thread ends.
- **Step in.** Accept the Join and check that all three actors are present. The atronach should remain
  through the handoff and disappear after the joined story ends.
- **Leave.** Lydia and the creature should carry on. The creature should disappear when the NPC
  scene ends. Repeat and walk beyond `WatchDistance` with the watch camera off to test the same cleanup.

## Spell starts

1. Run `help "VN Summon" 4 SPEL` for the four power IDs. If needed, use
   `player.moveto 000A2C94` to find Lydia. Use `player.equipspell <ID> voice`, close the console,
   aim at Lydia and press the shout/power key.
2. **Flame** should appear in front of the player with conjuration FX. **Troll** uses type matching
   with FX off. **Werewolf** appears by Lydia. In each case, the creature joins the player, the
   narrator's line displays, and the creature is dismissed when the scene releases it. Try finishing
   one normally and ending another early.
3. While a temporary summon is in a running story, open the console and use `save SummonQA-Mid`,
   then `load SummonQA-Mid`. The dynamic reference ID is on the `summon: … placed` line of
   `OStimVN.log`. Look for `removed unfinished reference` on load and verify the actor is gone.
4. Finish **Afterward**. The cast member should go away and the quiet summon at the end should
   remain, including across a save and reload.
5. On a disposable copy of the pack, change Flame's `base` to `Skyrim.esm|000014` (the player
   reference). After reload, the power should log that the base is missing or is not an NPC_.
   With the original pack and creature scenes disabled, the power should log the story refusal
   and remove its temporary summon. Reload the original test save between these checks.
