/* Languages for the dialogue (docs/schema.md, "Languages").
   Any text in a script pack and data/lines.js (a line's `text`, a choice's `text`, a script's `title`) is either a
   plain string or a map of language code -> text: { en: "Come here.", ru: "Иди сюда." }. A pack has one main language
   (pack.json "language", default English; the DLL puts it on each of the pack's scripts as `language`): a plain string
   is in it, and every text has it. data/lines.js has English and Russian.
   Which language shows: the player's pick in Settings, or "auto": the game's language (the DLL reports Skyrim's
   sLanguage), else the browser's, else English. A text without that language falls back to its pack's main language,
   then English, then the first language it has; each miss is logged once, so a translator can find the gaps in
   OStimVN.log.
   The few words the page itself puts into lines ({partners} joins names with "and"; a missing name reads "you",
   "them") and the story ending controls come from WORDS below. */
(function () {
  "use strict";
  /** a language's own name, for the picker (unknown codes show as the code) */
  const NAMES = { en: "English", ru: "Русский", uk: "Українська", de: "Deutsch", fr: "Français", es: "Español",
    it: "Italiano", pl: "Polski", pt: "Português", cs: "Čeština", tr: "Türkçe", ja: "日本語", zh: "中文", ko: "한국어" };
  /** Skyrim's sLanguage:General -> code */
  const GAME = { ENGLISH: "en", RUSSIAN: "ru", GERMAN: "de", FRENCH: "fr", SPANISH: "es", ITALIAN: "it", POLISH: "pl",
    JAPANESE: "ja", CHINESE: "zh", CZECH: "cs", PORTUGUESE: "pt", TURKISH: "tr", KOREAN: "ko", UKRAINIAN: "uk" };
  /** the Settings panel texts: every UI language has all of them (tools/test-i18n.js) */
  const SETTINGS_KEYS = ["setPortraits", "setPortraitSize", "setTextBg", "setButtonLabels", "setTextSize", "sizeS", "sizeM", "sizeL", "setLanguage", "setCharacters", "langAuto", "offerReplay", "whatDo", "youSeated"];
  const WORDS = {
    en: { whatDo: "What do you do?", youSeated: "You, seated", storyPrefix: "Story:", and: "and", you: "you", You: "You", them: "them",
      setPortraits: "Portraits",
      setPortraitSize: "Portrait size",
      setTextBg: "Text background",
      setButtonLabels: "Button labels",
      setTextSize: "Text size",
      sizeS: "Small",
      sizeM: "Medium",
      sizeL: "Large",
      setLanguage: "Language",
      setCharacters: "Characters and emotions",
      langAuto: "Auto",
      offerReplay: "Offer replay at story end",
      storyEnd: "The End", finish: "Finish", continueStory: "Continue", replay: "Replay", replayTag: "Replay",
      replayRefused: "The opening no longer fits the current scene.",
      replayRefusedCast: "The original cast is no longer available.",
      replayUnavailable: "Replay is unavailable in this scene right now.",
      replayRefusedPlace: "This story can't replay from the current position or furniture." },
    ru: { whatDo: "Что будешь делать?", youSeated: "Ты (сидя)", storyPrefix: "История:", and: "и", you: "ты", You: "Ты", them: "они",
      setPortraits: "Портреты",
      setPortraitSize: "Размер портретов",
      setTextBg: "Фон текста",
      setButtonLabels: "Подписи кнопок",
      setTextSize: "Размер текста",
      sizeS: "Мелкий",
      sizeM: "Средний",
      sizeL: "Крупный",
      setLanguage: "Язык",
      setCharacters: "Персонажи и эмоции",
      langAuto: "Авто",
      offerReplay: "Предлагать повтор в конце истории",
      storyEnd: "Конец", finish: "Завершить", continueStory: "Продолжить", replay: "Повторить", replayTag: "Повтор",
      replayRefused: "Начало истории не подходит для текущей сцены.",
      replayRefusedCast: "Прежний состав участников больше недоступен.",
      replayUnavailable: "Сейчас повтор сцены недоступен.",
      replayRefusedPlace: "Историю нельзя повторить из текущей позиции или на этой мебели." },
    de: { whatDo: "Was tust du?", youSeated: "Du, sitzend", storyPrefix: "Geschichte:", and: "und", you: "du", You: "Du", them: "sie",
      setPortraits: "Porträts",
      setPortraitSize: "Porträtgröße",
      setTextBg: "Texthintergrund",
      setButtonLabels: "Tastenbeschriftungen",
      setTextSize: "Textgröße",
      sizeS: "Klein",
      sizeM: "Mittel",
      sizeL: "Groß",
      setLanguage: "Sprache",
      setCharacters: "Figuren und Emotionen",
      langAuto: "Auto",
      offerReplay: "Wiederholung am Ende der Geschichte anbieten" },
    fr: { whatDo: "Que fais-tu ?", youSeated: "Toi, assis", storyPrefix: "Histoire :", and: "et", you: "toi", You: "Toi", them: "eux",
      setPortraits: "Portraits",
      setPortraitSize: "Taille des portraits",
      setTextBg: "Fond du texte",
      setButtonLabels: "Légendes des boutons",
      setTextSize: "Taille du texte",
      sizeS: "Petite",
      sizeM: "Moyenne",
      sizeL: "Grande",
      setLanguage: "Langue",
      setCharacters: "Personnages et émotions",
      langAuto: "Auto",
      offerReplay: "Proposer de rejouer à la fin de l'histoire" },
    es: { whatDo: "¿Qué haces?", youSeated: "Tú, sentado", storyPrefix: "Historia:", and: "y", you: "tú", You: "Tú", them: "ellos",
      setPortraits: "Retratos",
      setPortraitSize: "Tamaño de los retratos",
      setTextBg: "Fondo del texto",
      setButtonLabels: "Etiquetas de los botones",
      setTextSize: "Tamaño del texto",
      sizeS: "Pequeño",
      sizeM: "Mediano",
      sizeL: "Grande",
      setLanguage: "Idioma",
      setCharacters: "Personajes y emociones",
      langAuto: "Auto",
      offerReplay: "Ofrecer repetir al final de la historia" },
    pl: { whatDo: "Co robisz?", youSeated: "Ty, siedząc", storyPrefix: "Historia:", and: "i", you: "ty", You: "Ty", them: "oni",
      setPortraits: "Portrety",
      setPortraitSize: "Rozmiar portretów",
      setTextBg: "Tło tekstu",
      setButtonLabels: "Podpisy przycisków",
      setTextSize: "Rozmiar tekstu",
      sizeS: "Mały",
      sizeM: "Średni",
      sizeL: "Duży",
      setLanguage: "Język",
      setCharacters: "Postacie i emocje",
      langAuto: "Auto",
      offerReplay: "Proponuj powtórkę na końcu historii" },
    zh: { whatDo: "你要做什么？", youSeated: "你（坐着）", and: "和", you: "你", You: "你", them: "他们", sep: "、", space: "",
      setPortraits: "肖像",
      setPortraitSize: "肖像大小",
      setTextBg: "文字背景",
      setButtonLabels: "按钮标签",
      setTextSize: "文字大小",
      sizeS: "小",
      sizeM: "中",
      sizeL: "大",
      setLanguage: "语言",
      setCharacters: "角色与情绪",
      langAuto: "自动",
      offerReplay: "故事结束时提供重播" },
    uk: { whatDo: "Що робитимеш?", youSeated: "Ти (сидячи)", storyPrefix: "Історія:", setPortraits: "Портрети", setPortraitSize: "Розмір портретів", setTextBg: "Тло тексту", setButtonLabels: "Підписи кнопок", setTextSize: "Розмір тексту", sizeS: "Малий", sizeM: "Середній", sizeL: "Великий", setLanguage: "Мова", setCharacters: "Персонажі та емоції", langAuto: "Авто", offerReplay: "Пропонувати повтор наприкінці історії" },
    it: { whatDo: "Che cosa fai?", youSeated: "Tu, seduto", setPortraits: "Ritratti", setPortraitSize: "Dimensione dei ritratti", setTextBg: "Sfondo del testo", setButtonLabels: "Etichette dei pulsanti", setTextSize: "Dimensione del testo", sizeS: "Piccolo", sizeM: "Medio", sizeL: "Grande", setLanguage: "Lingua", setCharacters: "Personaggi ed emozioni", langAuto: "Auto", offerReplay: "Proponi la ripetizione alla fine della storia" },
    pt: { whatDo: "O que você faz?", youSeated: "Você, sentado", setPortraits: "Retratos", setPortraitSize: "Tamanho dos retratos", setTextBg: "Fundo do texto", setButtonLabels: "Rótulos dos botões", setTextSize: "Tamanho do texto", sizeS: "Pequeno", sizeM: "Médio", sizeL: "Grande", setLanguage: "Idioma", setCharacters: "Personagens e emoções", langAuto: "Auto", offerReplay: "Oferecer repetição no fim da história" },
    cs: { whatDo: "Co uděláš?", youSeated: "Ty, vsedě", setPortraits: "Portréty", setPortraitSize: "Velikost portrétů", setTextBg: "Pozadí textu", setButtonLabels: "Popisky tlačítek", setTextSize: "Velikost textu", sizeS: "Malé", sizeM: "Střední", sizeL: "Velké", setLanguage: "Jazyk", setCharacters: "Postavy a emoce", langAuto: "Auto", offerReplay: "Nabízet opakování na konci příběhu" },
    tr: { whatDo: "Ne yapıyorsun?", youSeated: "Sen, oturarak", setPortraits: "Portreler", setPortraitSize: "Portre boyutu", setTextBg: "Metin arka planı", setButtonLabels: "Düğme etiketleri", setTextSize: "Metin boyutu", sizeS: "Küçük", sizeM: "Orta", sizeL: "Büyük", setLanguage: "Dil", setCharacters: "Karakterler ve duygular", langAuto: "Otomatik", offerReplay: "Hikâye sonunda tekrar oynatmayı öner" },
    ja: { whatDo: "どうする？", youSeated: "あなた（着席）", setPortraits: "ポートレート", setPortraitSize: "ポートレートのサイズ", setTextBg: "テキストの背景", setButtonLabels: "ボタンのラベル", setTextSize: "テキストサイズ", sizeS: "小", sizeM: "中", sizeL: "大", setLanguage: "言語", setCharacters: "キャラクターと感情", langAuto: "自動", offerReplay: "ストーリー終了時にリプレイを提案する" },
    ko: { whatDo: "어떻게 할까?", youSeated: "나, 앉은 채", setPortraits: "초상화", setPortraitSize: "초상화 크기", setTextBg: "텍스트 배경", setButtonLabels: "버튼 라벨", setTextSize: "텍스트 크기", sizeS: "작게", sizeM: "보통", sizeL: "크게", setLanguage: "언어", setCharacters: "캐릭터와 감정", langAuto: "자동", offerReplay: "이야기 끝에서 다시 보기 제안" },
  };

  let picked = "auto", game = "", available = null;
  // dev: index.html?lang=<code> forces a language (the Settings pick is not changed)
  // (the studio's Play mode changes it with I18n.force)
  let forced = (() => { try { return new URLSearchParams(location.search).get("lang") || ""; } catch (e) { return ""; } })();
  const missed = new Set();

  const hasText = (v) => typeof v === "string" && !!v.trim();
  const isCode = (v) => typeof v === "string" && /^[a-z]{2}$/.test(v);

  /** Languages with at least one authored text in one script (a plain string counts for its main language). */
  function scriptLanguages(script) {
    const codes = new Set();
    if (!script || typeof script !== "object") return codes;
    const main = isCode(script.language) ? script.language : "en";
    const add = (v) => {
      if (hasText(v)) codes.add(main);
      if (v && typeof v === "object" && !Array.isArray(v))
        for (const [code, value] of Object.entries(v))
          if (isCode(code) && hasText(value)) codes.add(code);
    };
    add(script.title);
    for (const beat of Object.values(script.beats || {})) {
      if (!beat || typeof beat !== "object") continue;
      add(beat.prompt);
      for (const field of ["say", "choices"])
        if (Array.isArray(beat[field]))
          for (const line of beat[field]) add(line?.text);
    }
    return codes;
  }

  /** Languages with at least one authored text in the loaded stories. */
  function storyLanguages() {
    if (available) return available;
    const codes = new Set();
    for (const script of Object.values(window.OSV_SCRIPTS || {}))
      for (const c of scriptLanguages(script)) codes.add(c);
    available = codes;
    return available;
  }

  /** The Settings language list. With a script (the story playing or played last) `available` means that story has the
      language (the rest show English); without one it means any loaded story has it. Auto counts as the language it
      resolves to for that story. */
  function languages(script) {
    const storyCodes = script ? scriptLanguages(script) : storyLanguages();
    const codes = new Set([...Object.keys(NAMES), ...storyCodes]);
    if (picked !== "auto" && isCode(picked)) codes.add(picked);
    const options = Array.from(codes, (code) => ({ code, name: NAMES[code] || code, available: storyCodes.has(code) }));
    return options.filter((l) => l.available).concat(options.filter((l) => !l.available));
  }
  /** does Auto (the game's language, else the browser's) land on a language the script has? */
  function autoAvailable(script) {
    const have = scriptLanguages(script);
    const nav = String((navigator && navigator.language) || "").slice(0, 2).toLowerCase();
    return have.has(game || nav || "en");
  }
  /** the settings texts a UI language lacks of its own (uiWord would show English) */
  function missingUi(code) { return SETTINGS_KEYS.filter((k) => !(WORDS[code] && WORDS[code][k])); }
  // The built-in trigger lines are English even when no installed story is.
  const has = (c) => c === "en" || storyLanguages().has(c);

  /** the language in use */
  function lang() {
    if (forced) return forced;
    if (picked !== "auto" && picked) return picked;
    if (game && has(game)) return game;
    const nav = String((navigator && navigator.language) || "").slice(0, 2).toLowerCase();
    return has(nav) ? nav : "en";
  }

  /** the main language of the script that plays (its pack's), else English */
  function playing() {
    const D = window.Director, s = D && D.active && D.script;
    return (s && typeof s.language === "string" && s.language) || "en";
  }
  /** a text in the language in use (see the top of this file). main: the main language of the text's pack (default:
      the playing script's) */
  function text(t, main) {
    if (t == null) return "";
    if (typeof t !== "object") return String(t);
    const L = lang(), M = main || playing();
    if (hasText(t[L])) return t[L];
    const fallback = hasText(t[M]) ? t[M] : hasText(t.en) ? t.en : Object.values(t).find(hasText);
    const key = L + ":" + fallback;
    if (!missed.has(key) && window.Bridge) { missed.add(key); Bridge.log("i18n: no '" + L + "' text for: " + String(fallback).slice(0, 80)); }
    return fallback == null ? "" : String(fallback);
  }
  function word(k) { const w = WORDS[lang()] || WORDS.en; return w[k] != null ? w[k] : WORDS.en[k]; }
  /** Overlay labels follow the UI language even when a story has no dialogue in it. */
  function uiWord(k) {
    const code = forced || (picked === "auto" ? game || String(navigator.language || "").slice(0, 2).toLowerCase() : picked);
    return WORDS[code]?.[k] || WORDS.en[k];
  }
  /** "A, B and C" in the language in use */
  function list(names) {
    const n = names.filter(Boolean), sp = word("space") == null ? " " : word("space");
    return n.length <= 1 ? (n[0] || "") : n.slice(0, -1).join(word("sep") || ", ") + sp + word("and") + sp + n[n.length - 1];
  }

  /** "auto" or a code (Settings) */
  function set(code) { picked = code || "auto"; }
  /** the game's sLanguage (state.lang from the DLL) */
  function setGame(s) { game = GAME[String(s || "").toUpperCase()] || ""; }

  /** the scripts changed (loaded from the DLL): list the languages again */
  function reset() { available = null; }

  /** dev: force a language over the Settings pick ("" lets the pick apply again) */
  function force(code) { forced = code || ""; }

  window.I18n = { text, word, uiWord, list, lang, reset, languages, autoAvailable, missingUi, SETTINGS_KEYS, set, setGame, force, get picked() { return picked; } };
})();
