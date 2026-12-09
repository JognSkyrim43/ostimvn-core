/* What a scene step does to the actors in it, beside clothes (view/js/clothes.js): faces, climax, excitement, objects
   and moans (docs/reference.md section 9d). Shared by the overlay's Director (it sends the DLL's "actors" op), the
   checker (ostimvn-studio's web/js/check-core.js), the Studio and the MCP tools.

   Beat fields, each a bare value (everyone) or per person { "lydia": value, "player": value, "everyone": value }
   (player, partner, partner2..., a cast role, or everyone):
     expression  an OStim expression event: "kiss", "moan", "spank", "climax" (mods add more), or "none" (back to
                 OStim's own face)                         OActor.PlayExpression / ClearExpression
     excitement  0-100                                     OActor.SetExcitement
     climax      "hold" (not yet), "allow" (again), "now"  OActor.StallClimax / PermitClimax / Climax
     equip       an equip object type, or a list: "strapon", "book", "light", "tongue", "tail" (mods add more)
                                                           OActor.EquipObject
     unequip     the same                                  OActor.UnequipObject
     mute        true (no moans or talk) / false (back on) OActor.Mute / Unmute
   A line's `expression` (a string) plays on the line's speaker when the line shows.
   onClimax (a beat's, then the story's): { "<who>": "<beat>" }: when that person climaxes, the story goes to that beat
   ("everyone": anyone). The story's `mute` applies when the story starts.
   OStim takes equip objects off and unmutes everyone when the scene ends. */
(function (root, factory) {
  if (typeof module === "object" && module.exports) module.exports = factory();
  else root.OsvActions = factory();
})(typeof self !== "undefined" ? self : this, function () {
  "use strict";
  const EVERYONE = "everyone";
  const NAME = /^[A-Za-z0-9_][\w.-]*$/;
  // what base OStim ships (SKSE/Plugins/OStim/facial expressions "events", equip objects "type"); mods add more
  const EXPRESSIONS = ["kiss", "moan", "spank", "climax", "none"];
  const EQUIP_TYPES = ["strapon", "book", "light", "tongue", "tail"];
  const CLIMAX = ["hold", "allow", "now"];
  const FIELDS = ["expression", "excitement", "climax", "equip", "unequip", "mute"];

  // one person's value per field -> { value } or { error }
  const CHECK = {
    expression: (v) => typeof v === "string" && NAME.test(v) ? { value: v.toLowerCase() } :
      { error: `use an OStim expression event (${EXPRESSIONS.join(", ")}, or one a mod adds)` },
    excitement: (v) => typeof v === "number" && isFinite(v) && v >= 0 && v <= 100 ? { value: v } : { error: "use a number from 0 to 100" },
    climax: (v) => CLIMAX.includes(v) ? { value: v } : { error: 'use "hold" (not yet), "allow" (again) or "now"' },
    equip: (v) => types(v),
    unequip: (v) => types(v),
    mute: (v) => typeof v === "boolean" ? { value: v } : { error: "use true (muted) or false (moans back on)" },
  };
  function types(v) {
    const list = Array.isArray(v) ? v : [v];
    if (!list.length || !list.every((x) => typeof x === "string" && NAME.test(x)))
      return { error: `use an equip object type or a list of them (${EQUIP_TYPES.join(", ")}, or one a mod adds)` };
    return { value: list.map((x) => x.toLowerCase()) };
  }

  const isMap = (v) => !!v && typeof v === "object" && !Array.isArray(v);

  /** a beat's field -> { entries: [{ who, value }], errors: [text] }; who is "everyone" or a speaker */
  function parse(field, v) {
    const out = { entries: [], errors: [] }, check = CHECK[field];
    if (v == null || !check) return out;
    if (isMap(v)) {
      const keys = Object.keys(v);
      if (!keys.length) out.errors.push("names nobody");
      keys.forEach((who) => { const w = check(v[who]); if (w.error) out.errors.push(`${who}: ${w.error}`); else out.entries.push({ who, value: w.value }); });
      return out;
    }
    const w = check(v);
    if (w.error) out.errors.push(w.error); else out.entries.push({ who: EVERYONE, value: w.value });
    return out;
  }

  function equipTypes(v) {
    return parse("equip", v).entries.flatMap((entry) => entry.value);
  }

  /** onClimax -> { entries: [{ who, beat }], errors } */
  function parseOnClimax(v) {
    const out = { entries: [], errors: [] };
    if (v == null) return out;
    if (!isMap(v) || !Object.keys(v).length) { out.errors.push('use { "<who>": "<beat>" }, e.g. { "lydia": "after" } (who: player, partner, a cast role, or everyone)'); return out; }
    Object.keys(v).forEach((who) => {
      if (typeof v[who] !== "string" || !v[who]) out.errors.push(`${who}: use a beat id`); else out.entries.push({ who, beat: v[who] });
    });
    return out;
  }

  /** the actors a who names: actors [{ formId, player }] in OStim's order, slotOf(who) -> "player" / "partner"... */
  function actorsOf(who, actors, slotOf) {
    actors = actors || [];
    if (who === EVERYONE) return actors;
    const key = slotOf ? slotOf(who) || "" : who, others = actors.filter((a) => !a.player);
    const a = key === "player" ? actors.find((x) => x.player) : /^partner(\d*)$/.test(key) ? others[(+(key.slice(7)) || 1) - 1] : null;
    return a ? [a] : [];
  }

  /** the DLL's "actors" list for a beat: [{ formId, act, value }] in the order they run: mute, objects off, objects on,
      excitement, climax hold / allow, faces, then a climax "now" (last, so a set excitement comes first) */
  function ops(beat, actors, slotOf) {
    const list = [], late = [];
    if (!beat) return list;
    const each = (field, fn) => parse(field, beat[field]).entries.forEach((e) => actorsOf(e.who, actors, slotOf).forEach((a) => { if (a && a.formId != null) fn(a, e.value); }));
    const put = (a, act, value) => list.push(value === undefined ? { formId: a.formId, act } : { formId: a.formId, act, value });
    each("mute", (a, v) => put(a, v ? "mute" : "unmute"));
    each("unequip", (a, v) => v.forEach((t) => put(a, "unequip", t)));
    each("equip", (a, v) => v.forEach((t) => put(a, "equip", t)));
    each("excitement", (a, v) => put(a, "excitement", v));
    each("climax", (a, v) => { if (v === "now") late.push({ formId: a.formId, act: "climax" }); else put(a, v === "hold" ? "stall" : "permit"); });
    each("expression", (a, v) => put(a, "expression", v));
    return list.concat(late);
  }

  /** a line's expression: on its speaker */
  function lineOps(line, actors, slotOf) {
    if (!line || typeof line.expression !== "string" || !line.expression || !line.who || line.who === "narrator") return [];
    return actorsOf(line.who, actors, slotOf).map((a) => ({ formId: a.formId, act: "expression", value: line.expression.toLowerCase() }));
  }

  /** the beat an onClimax map sends a climax of the actor formId to, or "" */
  function climaxTarget(map, formId, actors, slotOf) {
    const p = parseOnClimax(map);
    const hit = p.entries.find((e) => e.who !== EVERYONE && actorsOf(e.who, actors, slotOf).some((a) => a.formId === formId)) ||
      p.entries.find((e) => e.who === EVERYONE);
    return hit ? hit.beat : "";
  }

  /** does a story use a field on any beat? */
  function uses(script, field) {
    return !!script && !!script.beats && Object.values(script.beats).some((b) => b && b[field] != null);
  }

  const WORDS = {
    expression: (v) => (v === "none" ? "OStim's own face" : "face " + v),
    excitement: (v) => "excitement " + v,
    climax: (v) => ({ hold: "climax held off", allow: "climax allowed", now: "climaxes now" })[v] || v,
    equip: (v) => "wears " + v.join(", "),
    unequip: (v) => "takes off " + v.join(", "),
    mute: (v) => (v ? "muted" : "moans back on"),
  };
  /** plain words: "Lydia: excitement 60; everyone: muted" */
  function describe(field, v, nameOf) {
    const p = parse(field, v);
    if (p.errors.length) return "(" + p.errors[0] + ")";
    return p.entries.map((e) => (e.who === EVERYONE ? "everyone" : nameOf ? nameOf(e.who) : e.who) + ": " + WORDS[field](e.value)).join("; ");
  }

  return { EVERYONE, EXPRESSIONS, EQUIP_TYPES, CLIMAX, FIELDS, NAME, parse, equipTypes, parseOnClimax, actorsOf, ops, lineOps, climaxTarget, uses, describe };
});
