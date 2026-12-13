/* UI scenarios for working on the page without the game (dev/harness.html, tools/ui-shot.ps1).
   index.html?scenario=<name> runs the browser mock frozen in that state: no timers move it, so a screenshot is stable.

   A scenario:
     state     merged into the mock's scene state (see js/bridge.js makeMock)
     lines     the dialogue history; `pos` is the line on screen (default: the last)
     beat      with `script`: start the Director at this beat; a choice beat opens on its last line (atEnd: false: first)
     test      text for the panel's test row (the panel is then locked, as during a dev test)
     hidden    true: OStim's own interface is shown instead of the overlay (the "OStim VN" key shows)
     note      a panel note
     replaying true: show a story already replaying
     lang      the dialogue language for this scenario (the Settings pick is not changed)
     settings  true: the Settings dropdown is open; an object also applies those settings
     scripts   mock installed script catalog instead of /api/scripts
     endArmed  true: End has been clicked once (it asks before it ends the scene)
     page      the page of the line on screen (a long line split into pages)
     labels    true: the button labels under the top icons show (the first scenes show them); default off
     menu      a quest start's story menu opens (js/menu.js): { token, title, who, scene, items: [{ story, title }] }
     script    instead of a frozen state: start in that script's first scene, live, so the Director plays it */
(function () {
  "use strict";
  const actors = [
    { formId: 20, id: "player", name: "Prisoner", female: false, excitement: 18, climaxes: 0, player: true },
    { formId: 99, id: "Skyrim.esm|0A2C8E", name: "Lydia", female: true, excitement: 24, climaxes: 0, player: false },
  ];
  const holdingOptions = [
    { sceneId: "OStim2PStandingHoldingToApartMF", label: "separate", transition: true },
    { sceneId: "OStim2PStandingHoldingToHoldingFromBehindMF", label: "turn around (Lydia)", transition: true },
    { sceneId: "OStim2PStandingHoldingChinMF", label: "hold Lydia's chin" },
    { sceneId: "OStim2PStandingHugMF", label: "hug Lydia" },
    { sceneId: "OStim2PStandingKissMF", label: "kiss Lydia" },
  ];
  const talk = [
    { who: "narrator", text: "The road is quiet. Lydia sets down the pack and looks over." },
    { who: "partner", text: "You wanted a word, my Thane?" },
    { who: "player", text: "Not a word. Just a moment, away from all of it." },
    { who: "player", text: "Come here." },
    { who: "partner", text: "Is something wrong?" },
  ];

  const reviewStory = {
    title: "On the road", start: "meet", pack: "scenario-review", language: "en",
    beats: {
      meet: {
        scene: "OStim2PStandingApartMF",
        say: [{ who: "partner", text: { en: "Let's talk when we get there.", ru: "Поговорим, когда доберёмся." } }],
        prompt: { en: "Where do you go?", ru: "Куда вы идёте?" },
        choices: [
          { text: { en: "Go back to town.", ru: "Вернуться в город." }, next: "square" },
          { text: { en: "Stay here.", ru: "Остаться здесь." }, next: "square" },
        ],
      },
      square: { end: true },
    },
  };

  const finale = {
    title: "Story ending with Finish and Replay",
    script: "scenario-finale",
    beat: "farewell",
    story: {
      title: { en: "A Quiet Road", ru: "Тихая дорога" }, start: "meet",
      beats: {
        meet: { scene: "OStim2PStandingApartMF", say: [{ who: "partner", text: { en: "You wanted a word, my Thane?", ru: "Ты хотел поговорить, мой тан?" } }], next: "farewell" },
        farewell: { say: [{ who: "partner", text: { en: "Thank you for walking with me.", ru: "Спасибо, что прошёлся со мной." } }], end: true },
      },
    },
  };

  window.OSV_SCENARIOS = {
    "review-notes-en": {
      title: "Review notes on a line and its choices", script: "scenario-review", story: reviewStory, lang: "en", review: true,
    },
    "review-notes-ru": {
      title: "Заметки к репликам и вариантам ответа", script: "scenario-review", story: reviewStory, lang: "ru", review: true,
    },
    "story-ending": { ...finale },
    "story-ending-ru": { ...finale, lang: "ru" },
    "replay-playing": { ...finale, title: "Replay in progress", beat: "meet", replaying: true },
    "replay-playing-ru": { ...finale, title: "Replay in progress in Russian", beat: "meet", replaying: true, lang: "ru" },
    "story-ending-no-replay": { ...finale, title: "Story ending with replay turned off", settings: { offerReplay: false } },
    "story-ending-continue": {
      ...finale, title: "Story ending with Continue and Replay",
      story: { ...finale.story, beats: { ...finale.story.beats,
        farewell: { ...finale.story.beats.farewell, then: { story: "osvdev-basic" } },
      } },
    },
    "story-menu": {
      title: "A quest start's story menu (several stories can play: the player picks one)",
      state: { active: false, actors: [] },
      menu: { token: 1, title: "Which story do you want to play?", who: "Ember", scene: false,
        items: [{ story: "ember-warm", title: "Warm hands" }, { story: "ember-sparks", title: "Watching the sparks" }] },
    },
    "play": {
      title: "Play the scripted scene (click Next to go on)",
      script: "osvdev-basic",
    },
    "player-line": {
      title: "Lydia asks, you answer",
      state: { sceneId: "OStim2PStandingHoldingMF", name: "Standing Holding [MF]", options: holdingOptions },
      lines: talk, pos: 2,
    },
    "partner-line": {
      title: "Lydia speaks, more lines waiting",
      state: { sceneId: "OStim2PStandingHoldingMF", name: "Standing Holding [MF]", options: holdingOptions },
      lines: talk, pos: 1,
    },
    "choices": {
      title: "A choice in the scripted scene",
      script: "osvdev-basic", beat: "apart",
    },
    "story-conditions": {
      title: "A remembered line and a choice that depends on the last meeting",
      script: "scenario-memory",
      story: {
        title: "She remembers", start: "meet",
        beats: {
          meet: {
            scene: "OStim2PStandingApartMF", sets: { "mock.visits": 2 },
            say: [
              { who: "partner", text: "I don't think we've met.", requires: { flags: { "mock.visits": 0 } } },
              { who: "partner", text: "You made it back. I saved you a seat.", requires: { flags: { "mock.visits": ">=2" } } },
            ],
            choices: [
              { text: "Introduce yourself", next: "end", requires: { flags: { "mock.visits": 0 } } },
              { text: "Ask about last time", next: "end", requires: { flags: { "mock.visits": ">=2" } } },
              { text: "Take the seat", next: "end" },
            ],
          },
          end: { say: [{ who: "player", text: "Thanks." }], end: true },
        },
      },
    },
    "portrait-story": {
      title: "A story's portrait takes priority while it plays",
      script: "scenario-portrait",
      beat: "meet",
      story: {
        title: "A Walk with Lydia", start: "meet",
        portraitPacks: ["mock-lydia-alt"], portraitStory: "A Walk with Lydia",
        beats: { meet: { scene: "OStim2PStandingApartMF", say: [talk[1]], end: true } },
      },
    },
    "narrator-line": {
      title: "Narration",
      state: { sceneId: "OStim2PStandingApartMF", name: "Standing Apart [MF]", options: holdingOptions.slice(2) },
      lines: talk, pos: 0,
    },
    "portrait-emotions": {
      title: "Narration changes both actors' portrait emotions",
      script: "scenario-portrait-emotions", beat: "meet",
      story: {
        title: "A quiet moment", start: "meet", cast: { lydia: { id: "Skyrim.esm|0A2C8E" } },
        portraitPacks: ["mock-player-male"],
        beats: { meet: { scene: "OStim2PStandingApartMF", end: true,
          say: [{ who: "narrator", text: "They exchange a smile.", emotions: { player: "happy", lydia: "shy" } }] } },
      },
    },
    "test-running": {
      title: "Dev test running (controls locked)",
      state: { sceneId: "OStim2PStandingHoldingMF", name: "Standing Holding [MF]", options: holdingOptions },
      lines: talk.concat([{ who: "partner", text: "Thank you. I needed that more than I thought." }]),
      test: "osvdev-basic · 6/16 · end hug",
    },
    "director": {
      title: "Director: Next past the last line moves the scene",
      state: { sceneId: "OStim2PStandingHeadPattingMF", name: "Standing Head Patting [MF]", speed: 2, maxSpeed: 3,
        options: [{ sceneId: "OStim2PStandingApartMF", label: "return" }, { sceneId: "OStim2PStandingHandHoldingLowMF", label: "hold hands" }] },
      lines: talk, pos: 1, mode: "director",
    },
    "long": {
      title: "Long line, many choices",
      state: { sceneId: "OStim2PStandingHandHoldingHighMF", name: "Standing Hand Holding High, A Rather Long Scene Name [MF]",
        actors: [{ ...actors[0], name: "Ysgramor the Very Long-Named Dragonborn" }, actors[1]],
        options: holdingOptions.concat(holdingOptions).concat(holdingOptions).map((o, i) => ({ ...o, label: o.label + (i > 4 ? " " + i : "") })) },
      lines: [{ who: "partner", text: "We should get back on the road before the light goes. The innkeeper in Riverwood will not hold the room past dusk, and I would rather not sleep under the pines again, my Thane." }],
    },
    "lang-ru": {
      title: "Russian lines (Settings > Language)",
      script: "osvdev-basic", beat: "pat", lang: "ru",
    },
    "lang-zh": {
      title: "Chinese: a long line without spaces splits into pages",
      lang: "zh",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      lines: [{ who: "partner", text: { en: "(no English)", zh: "我们应该在天黑之前回到路上。河木镇的旅店老板不会把房间留到黄昏之后，我可不想再在松树底下睡一晚了，领主大人。明天一早我们还要赶去雪漫城，路上可能还会遇到强盗和野狼，所以今晚一定要好好休息。我会先去看看马匹，再去买些干粮和药水，您不用担心这些小事情，只管好好睡一觉就行了。" } }],
    },
    "settings-lang": {
      title: "Settings: installed story languages first",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      scripts: { raven: { language: "de", title: { de: "Der Rabe", ru: "Ворон" } } },
      lines: talk, pos: 1, settings: true,
    },
    "settings-lang-empty": {
      title: "Settings: no installed story languages",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      scripts: {},
      lines: talk, pos: 1, settings: true,
    },
    "settings-lang-removed": {
      title: "Settings: the saved language's story was removed",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      scripts: { walk: { title: "An evening walk" } },
      lines: talk, pos: 1, settings: { lang: "nl" },
    },
    "end-armed": {
      title: "End clicked once: asks before it ends the scene",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      lines: talk, pos: 1, endArmed: true,
    },
    "long-page2": {
      title: "A long line, on its second page",
      state: { sceneId: "OStim2PStandingHandHoldingHighMF", name: "Standing Hand Holding High [MF]", options: holdingOptions },
      lines: [{ who: "partner", text: "We should get back on the road before the light goes. The innkeeper in Riverwood will not hold the room past dusk, and I would rather not sleep under the pines again, my Thane. Tomorrow we still have to reach Whiterun, and there may be bandits and wolves on the way, so tonight we rest properly." }],
      page: 1,
    },
    "hidden": {
      title: "OStim's own interface instead",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      lines: talk, hidden: true,
    },
    "watch-ff": {
      title: "A watch story: two NPCs, watcher thoughts, Leave, and no Prism switch",
      state: { watch: true, sceneId: "OStim2PStandingKissFF", name: "Standing Kiss [FF]",
        actors: [{ formId: 77, id: "Skyrim.esm|01A696", name: "Aela the Huntress", female: true, excitement: 34, climaxes: 0, player: false },
          { formId: 99, id: "Skyrim.esm|0A2C8E", name: "Lydia", female: true, excitement: 22, climaxes: 0, player: false }],
        options: [{ sceneId: "OStim2PStandingApartFF", label: "step back" }] },
      lines: [{ who: "narrator", text: "The bedroom door isn't quite shut. Through the gap you see two shadows by the bed." },
        { who: "partner", text: "You've wanted this since the Bannered Mare, shield-maiden." },
        { who: "player", text: "Lydia? And Aela?" }], pos: 2,
    },
    "watch-seated": {
      title: "A watch story from a seat: the player's own meter and the Look at button (the camera on the scene)",
      state: { watch: true, sceneId: "OStim2PStandingKissFF", name: "Standing Kiss [FF]",
        seat: { phase: "seated", bound: true, focus: "main", sex: "M", furniture: "chair", scene: "OStimChair1PSittingM", excitement: 30, climaxes: 0 },
        actors: [{ formId: 77, id: "Skyrim.esm|01A696", name: "Aela the Huntress", female: true, excitement: 34, climaxes: 0, player: false },
          { formId: 99, id: "Skyrim.esm|0A2C8E", name: "Lydia", female: true, excitement: 22, climaxes: 0, player: false }],
        options: [{ sceneId: "OStim2PStandingApartFF", label: "step back" }] },
      lines: [{ who: "narrator", text: "From the chair by the hearth you have a clear view of them." }], pos: 0, labels: true,
    },
    "watch-finale-reading": {
      title: "Reading a watch finale after the NPC thread closes",
      state: { watch: true, finaleReading: true, maxSpeed: 0, speed: 0, options: [],
        actors: [{ formId: 77, id: "Skyrim.esm|01A696", name: "Aela the Huntress", female: true, player: false },
          { formId: 99, id: "Skyrim.esm|0A2C8E", name: "Lydia", female: true, player: false }] },
      lines: [{ who: "narrator", text: "The voices fall quiet." }], pos: 0,
    },
    "three-actors": {
      title: "Three actors",
      state: { sceneId: "OStim3PStandingHugFFM", name: "Standing Group Hug [FFM]",
        actors: actors.concat([{ formId: 77, id: "Skyrim.esm|01A696", name: "Aela the Huntress", female: true, excitement: 40, climaxes: 1, player: false }]),
        options: [{ sceneId: "OStim3PStandingApartFFM", label: "step back" }, { sceneId: "OStim3PHoldHandsFFM", label: "hold hands with Lydia and Aela" }] },
      lines: [{ who: "partner2", text: "Room for one more, {player}?" }, { who: "partner", text: "Always, {partner2}." }], pos: 0,
    },
    "three-portraits": {
      title: "Three actors, all with portraits: the two on the right must not overlap",
      state: { sceneId: "OStim3PStandingHugFFM", name: "Standing Group Hug [FFM]",
        actors: actors.concat([{ formId: 77, id: "Skyrim.esm|0A2C8E", name: "Lydia's sister", female: true, excitement: 40, climaxes: 1, player: false }]),
        options: [] },
      lines: [{ who: "partner2", text: "Room for one more, {player}?" }, { who: "partner", text: "Always, {partner2}." }], pos: 0,
    },
    "solo": {
      title: "The player alone (a solo story): one actor, one portrait",
      state: { sceneId: "OStim1PStandingM", name: "Standing [M]", actors: [actors[0]],
        options: [{ sceneId: "OStim1PSittingM", label: "sit down" }] },
      lines: [{ who: "narrator", text: "A quiet moment on the road. Nobody else is around." }, { who: "player", text: "Time to check the map, {player}." }], pos: 1,
    },
    "solo-female-portrait": {
      title: "The female player uses her matching portrait pack",
      state: { sceneId: "OStim1PStandingF", name: "Standing [F]", actors: [{ ...actors[0], female: true }], options: [] },
      lines: [{ who: "player", text: "Time to check the map, {player}." }],
    },
    "transition": {
      title: "Between two scenes",
      state: { sceneId: "OStim2PStandingApartToHoldingMF", name: "Standing Apart To Holding [MF]", transition: true, options: [] },
      lines: talk, pos: 3,
    },
    "story-choice": {
      title: "A story playing: the Story hint, a choice with its prompt",
      script: "lydia-rest", beat: "settle",
    },
    "offers": {
      title: "No story yet: stories the player can play in this scene",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions,
        offers: [{ id: "lydia-whiterun", title: { en: "Lydia: Whiterun memories" } }, { id: "lydia-burdens", title: { en: "Lydia: carrying burdens" } }] },
      lines: talk, pos: 1,
    },
    "stand-ins": {
      title: "A story on an animation pack that is not installed: stand-in scenes and the warning",
      script: "oare-evening-walk", beat: "both", standIns: true,
    },
    "missing-without-stand-in": {
      title: "A missing scene without an available stand-in keeps the current scene",
      script: "oare-evening-walk", beat: "both",
      standIns: ["OARE_", "OStim2PStandingHandHoldingHighMF"],
    },
    "labels": {
      title: "Button labels under the top icons (the first scenes)",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: holdingOptions },
      lines: talk, pos: 1, labels: true,
    },
    "scripts-failed": {
      title: "The story list failed to load",
      scripts: {}, state: { script: "unavailable" }, scriptsFailed: true,
    },
    "locked-note": {
      title: "OStim locked the controls",
      state: { sceneId: "OStim2PStandingHugMF", name: "Standing Hug [MF]", options: [], locked: true },
      lines: talk, pos: 4,
    },
  };

  /** apply a scenario's page state (the mock state is set by bridge.js before the page asks for it) */
  window.OSV_APPLY_SCENARIO = function (sc) {
    if (sc && sc.lang) { I18n.set(sc.lang); VN.refresh(); }   // a language for this scenario only (not saved)
    document.getElementById("top").classList.toggle("labels", !!(sc && sc.labels));   // stable shots: no first-scene labels
    // a choice beat opens on its last line, so its choices show (set atEnd: false to start at its first line)
    if (sc && sc.script && sc.beat) {
      const b = ((window.OSV_SCRIPTS[sc.script] || {}).beats || {})[sc.beat];
      Director.goTo(sc.beat, sc.atEnd != null ? sc.atEnd : !!(b && b.choices));
    }
    if (sc?.review) {
      Panel.takeSettings({ reviewNotes: true, lang: sc.lang });
      ReviewNotes.open();
    }
    if (!sc || sc.script) return;   // a script scenario is live: the Director plays it
    if (sc.scriptsFailed) { Bridge.scriptsFailed = true; Bridge.emit("scriptsFailed"); }
    if (sc.test) Panel.lock(true, sc.test);
    if (sc.hidden) Panel.setHidden(true);
    VN.reset();
    if (new URLSearchParams(location.search).get("freeze") === "1") VN.setAuto(false);   // screenshots: no paging
    VN.say(sc.lines || []);
    VN.show(sc.pos == null ? (sc.lines || []).length - 1 : sc.pos);
    for (let i = 0; i < (sc.page | 0); i++) document.getElementById("vnNext").click();
    if (sc.settings) {
      if (typeof sc.settings === "object") Panel.takeSettings(sc.settings);
      document.getElementById("pSettings").click();
    }
    if (sc.endArmed) document.getElementById("pStop").click();
    if (sc.note) { const n = document.getElementById("pNote"); n.textContent = sc.note; n.hidden = false; }
  };

  window.OSV_SCENARIO_ACTORS = actors;
})();
