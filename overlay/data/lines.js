/* OStim VN dialogue lines. The mod plays over any OStim scene; these are generic lines for scenes without a script.
   triggers.<kind> is a list of beats; a beat is a list of lines played in order. When a trigger fires, one beat is
   picked at random (not the one played last for that kind) and its lines are queued after what is on screen.
     kinds: start (the scene starts), node (the scene changes), faster / slower (speed changed),
            auto (OStim's auto mode turned on), climax (an actor's count went up), end (the scene ends)
   A playing script (a script pack) brings its own lines; these triggers stay quiet while it plays.
   A line: { who, text, emotion }, as in a script: who is "player", "partner", "partner2"... or "narrator";
   {player}, {partner}, {partner2}... and {partners} are filled in; `text` is a string (English) or a map of languages (these lines have English and Russian),
   { en: "...", ru: "..." }; `emotion` switches the speaker's portrait (docs/packs.md). */
window.OSV_LINES = {
  triggers: {
    start: [
      [
        { who: "narrator", text: { en: "For a moment the road, the jobs and the dragons can wait.", ru: "Дорога, заказы и драконы могут немного подождать." } },
        { who: "player", text: { en: "Stay a little while, {partner}.", ru: "Побудь со мной ещё немного, {partner}." } },
        { who: "partner", text: { en: "As long as you like.", ru: "Сколько захочешь." } },
      ],
      [
        { who: "partner", text: { en: "You've been quiet all day. Something on your mind?", ru: "Ты весь день молчишь. Что-то на уме?" } },
        { who: "player", text: { en: "Just you.", ru: "Только ты." } },
      ],
      [
        { who: "narrator", text: { en: "{partner} smiles, a little surprised.", ru: "{partner} улыбается, слегка удивлённо." } },
        { who: "partner", text: { en: "Here? Now?", ru: "Прямо здесь? Прямо сейчас?" } },
        { who: "player", text: { en: "Why not?", ru: "А почему бы и нет?" } },
      ],
    ],
    node: [
      [{ who: "partner", text: { en: "Like this?", ru: "Так?" } }],
      [{ who: "player", text: { en: "Come closer.", ru: "Иди ближе." } }],
      [{ who: "narrator", text: { en: "Neither of you is in any hurry.", ru: "Вам обоим некуда спешить." } }],
      [{ who: "partner", text: { en: "You're warm.", ru: "От тебя так тепло." } }, { who: "player", text: { en: "You're the one who's warm.", ru: "Это от тебя тепло." } }],
      [{ who: "player", text: { en: "Is this all right?", ru: "Тебе так хорошо?" } }, { who: "partner", text: { en: "More than all right.", ru: "Больше, чем хорошо." } }],
    ],
    faster: [
      [{ who: "partner", text: { en: "Someone's eager.", ru: "Кто-то торопится." } }],
      [{ who: "narrator", text: { en: "The moment picks up its pace.", ru: "Мгновение набирает темп." } }],
    ],
    slower: [
      [{ who: "player", text: { en: "Slowly. We have time.", ru: "Медленнее. Время у нас есть." } }],
      [{ who: "partner", text: { en: "Mm. Better.", ru: "Мм. Так лучше." } }],
    ],
    auto: [
      [{ who: "narrator", text: { en: "You let the moment lead.", ru: "Ты позволяешь моменту вести." } }],
    ],
    climax: [],
    end: [
      [{ who: "partner", text: { en: "We should get going.", ru: "Нам пора идти." } }, { who: "player", text: { en: "In a minute.", ru: "Через минуту." } }],
      [{ who: "narrator", text: { en: "You step apart, still smiling.", ru: "Вы отстраняетесь друг от друга, всё ещё улыбаясь." } }],
    ],
  },
};
