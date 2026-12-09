/* The local web server's API (OStimVN.dll, dll/src/Web.cpp; in the preview, the Studio's server serves a mock of it).
   Base address: the DLL's (state.web, set by Api.setBase) in game; the page's own origin when the page is served
   over http (a browser, the preview); else http://127.0.0.1:8790. Image URLs from the API are made absolute with it. */
(function () {
  "use strict";
  let base = "";
  function origin() {
    if (base) return base;
    if (location.protocol === "http:" || location.protocol === "https:") return location.origin;
    return "http://127.0.0.1:8790";
  }
  async function req(method, path, body, type) {
    const r = await fetch(origin() + path, { method, body, headers: type ? { "Content-Type": type } : undefined, cache: "no-store" });
    const text = await r.text();
    let j = null; try { j = text ? JSON.parse(text) : null; } catch (e) { j = null; }
    if (!r.ok) throw new Error((j && j.error) || r.status + " " + r.statusText);
    return j;
  }
  const q = (o) => Object.entries(o).map(([k, v]) => encodeURIComponent(k) + "=" + encodeURIComponent(v)).join("&");
  window.Api = {
    setBase(b) { if (b) base = b.replace(/\/$/, ""); },
    base: origin,
    url(p) { return !p ? "" : /^(https?:|data:|file:)/.test(p) ? p : p.startsWith("/") ? origin() + p : p; },
    characters: (query, limit) => req("GET", "/api/characters?" + q({ q: query || "", limit: limit || 300 })),
    nearby: (radius) => req("GET", "/api/nearby?" + q({ radius: radius || 3000 })),
    portraits: (id) => req("GET", "/api/portraits?" + q({ id })),
    settings: (playing) => req("GET", "/api/portrait-settings" + (playing ? "?playing=1" : "")),
    saveSettings: (id, s) => req("POST", "/api/portrait-settings?" + q({ id }), JSON.stringify(s || {}), "application/json"),
    packs: () => req("GET", "/api/packs"),
    createPack: (name) => req("POST", "/api/packs", JSON.stringify({ name }), "application/json"),
    savePacks: (s) => req("POST", "/api/pack-settings", JSON.stringify(s || {}), "application/json"),
    upload: (pack, id, emotion, file) => req("PUT", "/api/portrait?" + q({ pack: pack || "user", id, emotion }), file, file.type || "image/png"),
    apply: () => req("POST", "/api/apply"),
    remove: (pack, id, emotion) => req("DELETE", "/api/portrait?" + q({ pack: pack || "user", id, emotion })),
  };
})();
