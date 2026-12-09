(function (root) {
  "use strict";

  // Match i18n.js's fallback order. A plain string is always in the pack's source language.
  function select(text, lang, main) {
    if (typeof text === "string") return { text, language: main };
    const found = [lang, main, "en", ...Object.keys(text || {})]
      .find((code) => typeof text?.[code] === "string" && text[code].trim());
    return found ? { text: text[found], language: found } : { text: "", language: main };
  }

  function choiceKey(entries, index, main) {
    const signature = (entry) => JSON.stringify([entry?.who || "", select(entry?.text, main, main).text]);
    const value = signature(entries[index]);
    const occurrence = entries.slice(0, index).filter((entry) => signature(entry) === value).length;
    return JSON.stringify(["choice", value, occurrence]);
  }

  const validId = (id) => typeof id === "string" && /^[a-zA-Z0-9_-]{1,64}$/.test(id);
  const canonical = (value) => JSON.stringify(value, (_, v) => v && typeof v === "object" && !Array.isArray(v) ?
    Object.fromEntries(Object.keys(v).sort().map((k) => [k, v[k]])) : v);
  const words = (text, main) => typeof text === "string" ? { [main]: text } : text ?? null;
  const signature = (entry, main) => entry ? [
    entry.who || "", words(entry.text, main), entry.next || null,
    entry.requires || null, entry.emotion || null, entry.emotions || null, entry.expression || null, entry.sets || null,
  ] : null;

  function anchor(kind, entries, index, main) {
    if (kind === "line" && validId(entries[index]?.id)) return { id: entries[index].id };
    const text = signature(entries[index], main);
    return {
      version: 2, index, text, before: signature(entries[index - 1], main), after: signature(entries[index + 1], main),
      repeated: entries.filter((entry) => canonical(signature(entry, main)) === canonical(text)).length > 1,
    };
  }

  function locate(kind, entries, saved, main) {
    if (!saved) return -1;
    if (kind === "line" && validId(saved.id)) {
      const matches = entries.flatMap((entry, i) => entry?.id === saved.id ? [i] : []);
      return matches.length === 1 ? matches[0] : -1;
    }
    // Earlier anchors omit translations. Their positional evidence cannot distinguish translated variants.
    if (saved.version !== 2 || saved.repeated || !Number.isInteger(saved.index)) return -1;
    const i = saved.index, text = canonical(saved.text);
    const matches = entries.flatMap((entry, j) => canonical(signature(entry, main)) === text ? [j] : []);
    if (matches.length !== 1 || matches[0] !== i) return -1;
    return canonical(signature(entries[i - 1], main)) === canonical(saved.before) &&
      canonical(signature(entries[i + 1], main)) === canonical(saved.after) ? i : -1;
  }

  function assignId(line) {
    if (line && typeof line === "object" && !Array.isArray(line) && line.id === undefined) {
      line.id = globalThis.crypto?.randomUUID?.() ||
        Date.now().toString(36) + "-" + Math.random().toString(36).slice(2) + Math.random().toString(36).slice(2);
    }
    return line;
  }

  // A replacement of a whole list carries no edit intent for any individual row.
  function reconcileLines(lines, previous, main, warn) {
    if (!Array.isArray(lines)) return lines;
    const old = Array.isArray(previous) ? previous : [];
    const isLine = (line) => line && typeof line === "object" && !Array.isArray(line);
    const contentKey = (line) => {
      const { id, text, ...fields } = line;
      return canonical({ ...fields, text: words(text, main) });
    };
    const before = new Map();
    for (const line of old.filter(isLine)) {
      const key = contentKey(line);
      if (!before.has(key)) before.set(key, []);
      before.get(key).push(line);
    }
    const afterCounts = new Map();
    for (const line of lines.filter(isLine)) {
      const key = contentKey(line);
      afterCounts.set(key, (afterCounts.get(key) || 0) + 1);
    }
    const oldIds = old.map((l) => l?.id);
    const claimed = new Set(lines.map((l) => l?.id).filter(validId));
    const warnings = new Set();
    lines.forEach((line, i) => {
      if (!isLine(line) || line.id !== undefined) return;
      const key = contentKey(line), matches = before.get(key) || [];
      if (!matches.length) { assignId(line); return; }
      // Unchanged legacy rows stay ID-less, even when several have the same content.
      if (!matches.some((oldLine) => validId(oldLine.id))) return;
      const id = matches[0].id;
      if (matches.length === 1 && afterCounts.get(key) === 1 &&
          oldIds.indexOf(id) === oldIds.lastIndexOf(id) && !claimed.has(id)) {
        line.id = id;
        claimed.add(id);
      } else {
        assignId(line);
        if (matches.some((oldLine) => validId(oldLine.id) && !claimed.has(oldLine.id))) warnings.add(i);
      }
    });
    for (const [i, l] of old.entries()) {
      if (i < lines.length && validId(l?.id) && !claimed.has(l.id)) warnings.add(i);
    }
    for (const i of warnings) warn?.(i);
    return lines;
  }

  const api = { select, choiceKey, validId, anchor, locate, assignId, reconcileLines };
  if (typeof module === "object" && module.exports) module.exports = api;
  else root.ReviewKey = api;
})(typeof window === "object" ? window : null);
