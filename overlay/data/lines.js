/* OStim VN dialogue lines. The mod plays over any OStim scene; these are generic lines for scenes without a script.
   triggers.<kind> is a list of beats; a beat is a list of lines played in order. When a trigger fires, one beat is
   picked at random (not the one played last for that kind) and its lines are queued after what is on screen.
     kinds: start (the scene starts), node (the scene changes), faster / slower (speed changed),
            auto (OStim's auto mode turned on), climax (an actor's count went up), end (the scene ends)
   A playing script (a script pack) brings its own lines; these triggers stay quiet while it plays.
   A line: { who, text, emotion }, as in a script: who is "player", "partner", "partner2"... or "narrator";
   {player}, {partner}, {partner2}... and {partners} are filled in; `text` is a string (English) or a map of languages,
   { en: "...", ru: "..." }; `emotion` switches the speaker's portrait (docs/packs.md). */
window.OSV_LINES = {
  triggers: {
    start: [
      [
        { who: "narrator", text: "For a moment the road, the jobs and the dragons can wait." },
        { who: "player", text: "Stay a little while, {partner}." },
        { who: "partner", text: "As long as you like." },
      ],
      [
        { who: "partner", text: "You've been quiet all day. Something on your mind?" },
        { who: "player", text: "Just you." },
      ],
      [
        { who: "narrator", text: "{partner} smiles, a little surprised." },
        { who: "partner", text: "Here? Now?" },
        { who: "player", text: "Why not?" },
      ],
    ],
    node: [
      [{ who: "partner", text: "Like this?" }],
      [{ who: "player", text: "Come closer." }],
      [{ who: "narrator", text: "Neither of you is in any hurry." }],
      [{ who: "partner", text: "You're warm." }, { who: "player", text: "You're the one who's warm." }],
      [{ who: "player", text: "Is this all right?" }, { who: "partner", text: "More than all right." }],
    ],
    faster: [
      [{ who: "partner", text: "Someone's eager." }],
      [{ who: "narrator", text: "The moment picks up its pace." }],
    ],
    slower: [
      [{ who: "player", text: "Slowly. We have time." }],
      [{ who: "partner", text: "Mm. Better." }],
    ],
    auto: [
      [{ who: "narrator", text: "You let the moment lead." }],
    ],
    climax: [],
    end: [
      [{ who: "partner", text: "We should get going." }, { who: "player", text: "In a minute." }],
      [{ who: "narrator", text: "You step apart, still smiling." }],
    ],
  },
};
