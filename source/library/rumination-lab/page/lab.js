// The Rumination Lab panel parts. A plain script, so a page also works opened from disk:
//
//   <link rel="stylesheet" href="../../../library/rumination-lab/page/lab.css">
//   <script src="../../../library/rumination-lab/page/parts/strips.js"></script>
//   <script src="../../../library/rumination-lab/page/lab.js"></script>
//
// Each control shows and moves a `state`: getNormalisedValue(), setNormalisedValue(0 to 1) and
// valueChangedEvent.addListener(fn), which is also what plugin.link() takes. Lab.control makes one.
// Each part comes back as { el, ... } for the page to place. parts.html shows them all.
window.Lab = (() => {
  const here = new URL("parts/", document.currentScript.src).href;
  const pictures = window.RUMINATION_STRIPS;   // parts/strips.js, written with the pictures

  const make = (className, html = "", tag = "div") => {
    const el = document.createElement(tag);
    el.className = className;
    el.innerHTML = html;
    return el;
  };
  const unit01 = v => Math.max(0, Math.min(1, v));
  const unitOf = (v, min, max) => unit01((v - min) / (max - min));
  const badgeHtml = text => (text ? `<span class="cc-badge">${text}</span>` : "");
  const follow = (state, paint) => { paint(); state.valueChangedEvent.addListener(paint); };

  // A control's value: min to max, or a list of labels, or on and off (kind "toggle", or "trigger"
  // for one that is on while pressed). `def` is where it starts and resets to; skew below 1 gives
  // more of the travel to the low end, as JUCE's does. id, name, unit and cc are for showing it; help is a line on
  // what it is for, shown when the pointer rests on it.
  const made = new Set();   // every control there is, for check()
  function control({ id = "", name = "", min = 0, max = 1, def = min, unit = "", cc = null, skew = 1, labels = null, kind = null, help = "", places = null } = {}) {
    if (labels) [min, max] = [0, labels.length - 1];
    const toUnit = v => (max > min ? Math.pow(unitOf(v, min, max), skew) : 0);
    const home = toUnit(Number(def)), listeners = new Set();
    let at = home;
    const self = {
      id, name, cc, help, labels, places, unit, kind: kind ?? (labels ? "choice" : "continuous"), range: { min, max, skew },
      getNormalisedValue: () => at,
      setNormalisedValue(v) { if (unit01(v) !== at) { at = unit01(v); listeners.forEach(fn => fn(at)); } },
      getScaledValue() { const v = min + Math.pow(at, 1 / skew) * (max - min); return labels ? Math.round(v) : v; },
      setScaledValue(v) { self.setNormalisedValue(toUnit(v)); },
      isOn: () => at >= 0.5,
      reset() { self.setNormalisedValue(home); },
      text() {
        const v = self.getScaledValue();
        if (labels) return labels[v];
        if (unit === "%") return (max <= 1 ? v * 100 : v).toFixed(fine() ? 1 : 0) + "%";
        return v.toFixed(Math.abs(v) >= 100 ? 0 : Math.abs(v) >= 10 && !fine() ? 1 : 2) + (unit ? " " + unit : "");
      },
      valueChangedEvent: { addListener: fn => listeners.add(fn) }
    };
    made.add(self);
    return self;
  }
  // Several, from a list: { id: control }. A control with an attenuverter (<id>_mod, from withMods) gets it
  // as .mod, and its phase: modulated controls take the source k/n of a turn apart, in the list's order. Only withMods'
  // attenuverters are linked, so a page that draws its own (Sloth No More) is left as it is.
  function controls(list) {
    const all = Object.fromEntries(list.map(c => [c.id, control(c)]));
    const modded = list.filter(c => c.modOf && all[c.modOf]).map(c => all[c.modOf]);
    modded.forEach((c, k) => Object.assign(c, { mod: all[c.id + "_mod"], phase: k, phases: modded.length }));
    return all;
  }

  // The standard: an attenuverter, -1 to 1 and starting at 0, for every knob and fader in the list, except
  // switches, choices and the levels that set gain (input_level, mix, output, output_level, trim), and any
  // ids in except. Each is <id>_mod, after the controls, with no cc.
  const keepStill = ["input_level", "mix", "output", "output_level", "trim"];
  function withMods(list, { except = [] } = {}) {
    const ids = new Set(list.map(c => c.id)), still = [...keepStill, ...except];
    const moves = list.filter(c => !c.labels && !c.kind && !c.id.endsWith("_mod") && !still.includes(c.id) && !ids.has(c.id + "_mod"));
    return [...list, ...moves.map(c => ({ id: c.id + "_mod", name: c.name + " Mod", min: -1, max: 1, def: 0, unit: "%", modOf: c.id,
      help: `How far the modulation moves ${c.name}, and which way. At 0 it stays where it is set` }))];
  }
  const phaseTag = state => ({ tag: Math.round(360 * state.phase / state.phases) + "\u00b0", tagClass: "q" + (1 + Math.floor(4 * state.phase / state.phases)) });

  // What a part shows for a control, unless the page says otherwise.
  const said = (state, options) => ({
    label: state.name ?? "", badge: state.cc != null ? `CC ${state.cc}` : "", reset: state.reset ?? null, ...options
  });
  // Marks a part as its control's, and shows the value in place of the name while it moves.
  // A control's tooltip ends with its CC, so it can be found with the CC tags hidden (Lab.ccSwitch).
  const withCc = (text, state) => state.cc == null || /\bCC \d/.test(text ?? "") ? text : (text ? text + "\n" : "") + "CC " + state.cc;
  function belongs(el, state, label = null) {
    if (state.id) el.dataset.param = state.id;
    if (state.help && !el.title) el.title = state.help;
    el.title = withCc(el.title, state);
    if (!label || !state.text) return;
    let back = 0;
    state.valueChangedEvent.addListener(() => {
      label.textContent = state.text();
      label.classList.add("val");
      clearTimeout(back);
      back = setTimeout(() => { label.textContent = state.name; label.classList.remove("val"); }, 1200);
    });
  }

  // Puts a picture in `el` and returns show(0 to 1), which picks its frame. `height` is in pixels;
  // the width is too, or all of `el` when left out.
  // Which pictures stand for which parts: Lab.look({ knob: "knob_deck", knob_small: "knob_deck_small", fader_cap:
  // "fader_cap_deck" }) before the panel is made gives it the deck set, to go with the transport keys. It also takes
  // knobSize (the main knobs' size in pixels: 43 unless asked, 60 with readable "large"), ticks and track (the colours of the marks and the
  // line round a knob, and a fader's scale), amountSize (the attenuverters', 24 unless asked), amountLabel (a word
  // before each attenuverter's amount, such as "MOD", so it says what it is) and readable (true: the small print,
  // CC badges, attenuverter amounts and tags, a size up; "large": bigger again, for a panel shown at about half its
  // size) and headers ("inline": a section's name and its buttons on one line; a plate with the class float-label
  // floats that line over its controls, and a header with the class fixed-buttons keeps its buttons at the right).
  const look = {};
  function picture(el, kind, height, width) {
    if (look[kind] && pictures[look[kind]]) kind = look[kind];
    const { file, frames, part: [x, y, w, h], round } = pictures[kind];
    const box = make(round ? "strip round" : "strip"), canvas = document.createElement("canvas"), g = canvas.getContext("2d");
    box.style.height = height + "px";
    box.style.width = width ? width + "px" : "100%";
    box.appendChild(canvas);
    el.replaceChildren(box);
    let shown = 0, img = null;
    const draw = () => {
      if (!img) return;
      const seen = box.getBoundingClientRect(), dots = window.devicePixelRatio || 1, tile = img.naturalHeight / frames;
      if (!seen.width) return;
      const across = Math.max(1, Math.round(seen.width * dots)), down = Math.max(1, Math.round(seen.height * dots));
      if (canvas.width !== across || canvas.height !== down) { canvas.width = across; canvas.height = down; }
      else g.clearRect(0, 0, across, down);
      g.imageSmoothingQuality = "high";
      g.drawImage(img, x * img.naturalWidth, (shown + y) * tile, w * img.naturalWidth, h * tile, 0, 0, across, down);
    };
    drawn.add(draw);
    // Once it is on the page, and again when the panel has been scaled to its window.
    stripOf(file).then(it => {
      img = it;
      draw();
      requestAnimationFrame(() => requestAnimationFrame(draw));
      clearTimeout(settling);
      settling = setTimeout(() => stills.forEach(again => again()), 120);   // their shadows, once the last is in
    });
    return n => {
      const frame = Math.round(unit01(n) * (frames - 1));
      if (frame === shown) return false;
      shown = frame;
      draw();
    };
  }

  // What moves by itself (meters, lit slots, screens) is drawn through inTurn(el, draw). On Linux, JUCE's web view has no
  // graphics card behind it, and repaints everything between the first moving thing and the last: a panel with something
  // moving in every corner was painted whole, shadows and all, for each frame. So there it draws about 30 times a second,
  // the screen (a canvas in .display or .screen) one time and one section (.pane, .plate, .well, the header) the next, each in its
  // turn. draw() returns false when nothing had changed, and the next section has the turn. Elsewhere it is drawn straight away.
  // Such a page has the class lab-light, which also takes the widest shadows off (lab.css). scripts/weight.sh measures it.
  // turnMs is how often a turn comes round, there and in eachFrame. 28 has passed weight.sh on every plugin. A page that passes
  // with more, weighed while it is moving, says so: <html data-turn="14"> is every screen frame, as Sine of Our Times has it.
  // screenTurns is how many turns the screen has for each of the sections', so it can move faster than they do: <html data-turn="14"
  // data-screen-turns="3">, as Spectral Five has it. With nothing else waiting it has them all. Never both in one frame: Sloth
  // No More drew its screen and faders together, 60 times a second, and took a whole core (1 January 2027).
  const onLinux = /Linux/.test(navigator.userAgent), takesTurns = onLinux, waiting = new Map(), turnMs = Number(document.documentElement.dataset.turn) || 28;
  const screenTurns = Number(document.documentElement.dataset.screenTurns) || 1, screens = ".display canvas, .screen canvas";
  let turning = false, screenRun = 0, atTurn = 0;   // atTurn: a draw() that came through here is running, for check()
  const ours = draw => { atTurn++; try { return draw(); } finally { atTurn--; } };
  document.documentElement.classList.toggle("lab-light", takesTurns);
  let lastTurn = 0;
  function nextTurn(now) {
    if (now - lastTurn < turnMs) return requestAnimationFrame(nextTurn);
    lastTurn = now;
    const isScreen = el => el.matches(screens), take = el => { const draw = waiting.get(el); waiting.delete(el); return ours(draw) !== false; };
    const screen = [...waiting.keys()].find(isScreen);
    if (screen && (screenRun < screenTurns || waiting.size === 1)) { screenRun++; take(screen); }
    else {
      screenRun = 0;
      for (let drew = false; !drew;) {
        const rest = [...waiting.keys()].filter(el => !isScreen(el));
        if (!rest.length) break;
        const section = rest[0].closest(".pane, .plate, .well, .panel-header") ?? rest[0];
        drew = rest.filter(el => section.contains(el)).map(take).some(Boolean);
      }
    }
    turning = waiting.size > 0;
    if (turning) requestAnimationFrame(nextTurn);
  }
  // Calls draw() for every frame of the screen, for a page that draws all the time. On Linux about 30 times a second, and with
  // more than one such drawing, each in its turn. draw is told how many screen frames have gone since it last ran.
  const drawings = [];
  function eachFrame(draw) {
    let last = 0;
    const run = now => { const gone = last ? Math.max(1, Math.round((now - last) / 16.7)) : 1; last = now; ours(() => draw(gone)); };
    if (!takesTurns) { const go = now => { run(now); requestAnimationFrame(go); }; requestAnimationFrame(go); return; }
    drawings.push(run);
    if (drawings.length > 1) return;
    let drew = 0, at = 0;
    const go = now => { if (now - drew >= turnMs) { drew = now; drawings[at++ % drawings.length](now); writeNext(); } requestAnimationFrame(go); };
    requestAnimationFrame(go);
  }
  // Words and numbers that change by themselves: write(el, text) puts them in when they are new. On Linux it is one box of them
  // a turn (.cap-line, .lorenz-meters, or a page's own .own-box), so each a few times a second. Such a box has a
  // fixed size and is out of the page's flow. Change two in one frame, or a word anywhere else, and WebKitGTK measures the
  // whole page again and draws all of it: 55 ms on ForeHead Looper, for one number.
  const words = new Map(), wrote = new WeakMap(), boxOf = el => el.closest(".own-box, .cap-line, .lorenz-meters") ?? el;
  let writing = false;
  function writeNext() {
    const now = performance.now(), next = [...words.keys()].find(el => now - (wrote.get(boxOf(el)) ?? 0) >= 200);   // 5 a second is as fast as they read
    if (next) {
      const box = boxOf(next);
      wrote.set(box, now);
      for (const [el, text] of [...words]) if (box.contains(el)) { words.delete(el); el.textContent = text; }
    }
    return words.size > 0;
  }
  function write(el, text) {
    if (!takesTurns) { if (el.textContent !== text) el.textContent = text; return; }
    if (el.textContent === text) return words.delete(el);
    words.set(el, text);
    if (drawings.length || writing) return;   // eachFrame's turns take it with them
    writing = true;
    const go = () => { if (writeNext()) setTimeout(() => requestAnimationFrame(go), 14); else writing = false; };
    requestAnimationFrame(go);
  }
  function inTurn(el, draw) {
    if (!takesTurns) return ours(draw);
    waiting.set(el, draw);   // one already waiting keeps its place, with the newer drawing
    if (!turning) { turning = true; requestAnimationFrame(nextTurn); }
  }

  // For a mark that follows the sound: onlyNew(draw) gives a function that calls draw(...values) only when they are not what they
  // were last time, and says whether it did. So a section where nothing has changed gives up its turn:
  //   const show = Lab.onlyNew((on, at) => ...);   Lab.inTurn(box, () => shows.map(s => s(...)).some(Boolean));
  function onlyNew(draw) {
    let was = null;
    return (...now) => { if (was && now.length === was.length && now.every((v, i) => Object.is(v, was[i]))) return false; was = now; draw(...now); return true; };
  }

  // When all that was waiting for its turn is drawn.
  const settled = async () => { while (waiting.size) await new Promise(done => requestAnimationFrame(done)); };

  // On Linux, the pictures in an element's background (the panel's wood) at about the size they are seen at. They are kept
  // big enough for a big window, and a big one was shrunk again for every repaint of anything over it. `drawnAt` is the
  // width in the stylesheet's pixels that the widest of them is stretched to at least.
  function shrink(el, drawnAt = 1400) {
    const from = getComputedStyle(el).backgroundImage, files = [...new Set([...from.matchAll(/url\("([^"]+)"\)/g)].map(m => m[1]))];
    if (!takesTurns || !files.length) return;
    Promise.all(files.map(src => new Promise((done, no) => { const img = new Image(); if (src.startsWith("https:")) img.crossOrigin = "anonymous"; img.onload = () => done(img); img.onerror = no; img.src = src; }))).then(images => {
      let made = [], last = 0;
      const widest = Math.max(...images.map(img => img.naturalWidth));
      const draw = async () => {
        const seen = el.getBoundingClientRect().width * (window.devicePixelRatio || 1);
        const full = getComputedStyle(el).backgroundSize.startsWith("100%");   // stretched to the element itself, no wider
        const by = Math.min(1, (full ? el.offsetWidth : Math.max(drawnAt, el.offsetWidth)) * seen / el.offsetWidth / widest);
        if (!seen || Math.abs(by - last) < 0.01) return;
        last = by;
        const next = await Promise.all(images.map(img => new Promise(done => {
          const canvas = document.createElement("canvas"), g = canvas.getContext("2d");
          canvas.width = Math.ceil(img.naturalWidth * by);
          canvas.height = Math.ceil(img.naturalHeight * by);
          g.imageSmoothingQuality = "high";
          g.drawImage(img, 0, 0, canvas.width, canvas.height);
          canvas.toBlob(blob => done(URL.createObjectURL(blob)), "image/jpeg", 0.95);
        })));
        if (by !== last) return next.forEach(URL.revokeObjectURL);
        // Loaded before it is shown, so the bare colour never is.
        await Promise.all(next.map(src => { const img = new Image(); img.src = src; return img.decode(); }));
        el.style.backgroundImage = files.reduce((text, file, i) => text.replaceAll(`url("${file}")`, `url("${next[i]}")`), from);
        made.forEach(URL.revokeObjectURL);
        made = next;
      };
      drawn.add(draw);
      draw();
    }).catch(() => {});   // the stylesheet's own stay
  }

  // On Linux, a pane's background drawn once at the size it is seen at: its picture, which was stretched to fit again each
  // time anything over it moved, and the soft shadows of the parts on it, which were blurred again. From WebKitGTK 2.54 two
  // things moving repaint everything between them, so it is all of a pane's shadows that count, not only the moving parts'.
  function still(el) {
    if (!takesTurns) return;
    const style = getComputedStyle(el), file = style.backgroundImage.match(/^url\("([^"]+)"\)$/)?.[1], wide = parseFloat(style.backgroundSize);
    const [left, top] = style.backgroundPosition.split(" ").map(parseFloat), canvas = document.createElement("canvas");
    canvas.className = "still";
    const draw = img => {
      const seen = el.getBoundingClientRect(), dots = window.devicePixelRatio || 1;
      if (!seen.width) return;
      canvas.width = Math.round(seen.width * dots);
      canvas.height = Math.round(seen.height * dots);
      const g = canvas.getContext("2d"), by = canvas.width / el.offsetWidth;
      g.imageSmoothingQuality = "high";
      if (img) g.drawImage(img, left * by, top * by, wide * by, wide * by * img.naturalHeight / img.naturalWidth);
      // Each part's own outline throws its shadow, so it is drawn here from its picture, right under where it sits.
      for (const part of el.querySelectorAll(".v-face")) {
        const picture = part.querySelector(":scope > .strip > canvas");
        if (!picture?.width || !part.offsetParent) continue;
        const at = picture.getBoundingClientRect();
        for (const [x, y, blur, dark] of [[1, 2, 2, 0.55], [4, 7, 12, 0.4]]) {
          Object.assign(g, { shadowOffsetX: x * by, shadowOffsetY: y * by, shadowBlur: blur * by, shadowColor: `rgba(0,0,0,${dark})` });
          g.drawImage(picture, (at.left - seen.left) * dots, (at.top - seen.top) * dots, at.width * dots, at.height * dots);
        }
      }
    };
    const begin = img => {
      el.style.zIndex = 0;
      el.prepend(canvas);
      if (img) el.style.backgroundImage = "none";
      const again = () => draw(img);
      again();
      drawn.add(again);
      stills.push(again);
      requestAnimationFrame(() => requestAnimationFrame(again));
    };
    if (!file || !wide) return begin(null);
    const img = new Image();
    img.onload = () => begin(img);
    img.src = file;
  }

  // Each part's pictures are one tall strip of frames, up to 16,000 pixels. Only the frame showing is ever on the page, drawn
  // once at the size it is seen at: moving the whole strip behind a hole made every turn of a knob cost as much as drawing
  // all of it, which WebKitGTK (the Linux builds) can't keep up with.
  const strips = {}, drawn = new Set(), stills = [];
  let settling = 0;
  function stripOf(file) {
    return strips[file] ??= new Promise(done => {
      const at = new URL(file, here).href;   // the vintage set gives whole addresses, as it can be somewhere else
      let tries = 0;
      const img = new Image();
      img.onload = () => done(img);
      // From the web, one now and then doesn't arrive: it is asked for again, three times.
      img.onerror = () => { if (tries++ < 3) setTimeout(() => { img.src = at + "?again=" + tries; }, 400 * tries); };
      img.src = at;
    });
  }
  let resizing = 0;
  window.addEventListener("resize", () => { clearTimeout(resizing); resizing = setTimeout(() => drawn.forEach(draw => draw()), 120); });

  // Calls move(event, the event it began with) while the pointer is down, wherever it goes.
  function dragging(el, begin) {
    el.addEventListener("pointerdown", e => {
      if (e.button !== 0 || e.ctrlKey) return;   // the right button is for MIDI learn
      e.preventDefault();
      const move = begin(e);
      const up = () => {
        for (const [name, fn] of [["pointermove", move], ["pointerup", up], ["pointercancel", up]]) window.removeEventListener(name, fn);
        fineNow = false;
      };
      for (const [name, fn] of [["pointermove", move], ["pointerup", up], ["pointercancel", up]]) window.addEventListener(name, fn);
    });
  }

  // Shift makes every drag `fineBy` times finer. It can be pressed or let go at any point of the
  // drag: each movement counts for what Shift was then, so nothing jumps. fine() is whether a
  // control is being moved that way now, so a readout can show more of the number. A control can
  // be finer still: state.finer(travel) says how many times, for a knob with `travel` pixels end
  // to end (Hold Music's Position and Size: a millisecond a pixel, however long the recording).
  const fineBy = 12;
  let fineNow = false;
  const fine = () => fineNow;
  function nudges(e, state, along, travel = 0) {
    let last = along(e), at = state.getNormalisedValue();
    const finer = () => Math.max(fineBy, (travel && state.finer?.(travel)) || fineBy);
    return ev => {
      const now = along(ev);
      fineNow = ev.shiftKey;
      at = unit01(at + (now - last) / (fineNow ? finer() : 1));
      last = now;
      state.setNormalisedValue(at);
    };
  }

  // Drag up for more: `travel` pixels from end to end. Double-click resets.
  function turns(el, state, travel, reset) {
    dragging(el, e => nudges(e, state, ev => -ev.clientY / travel, travel));
    el.title = (state.help ? state.help + "\n" : "") + "Hold Shift while dragging for fine control";
    if (!reset) return;
    el.title += ". Double-click to reset";
    el.addEventListener("dblclick", reset);
  }

  // ---- controls ----

  const arc = "M 11 45 A 24 24 0 1 1 45 45";
  const ticks = colour => Array.from({ length: 11 }, (_, i) => {
    const a = (-225 + 27 * i) * Math.PI / 180, at = r => `${(28 + r * Math.cos(a)).toFixed(2)} ${(28 + r * Math.sin(a)).toFixed(2)}`;
    return `<path d="M ${at(25.5)} L ${at(28.6)}" stroke="${colour}" stroke-width="1"/>`;
  }).join("");

  // The big brass knob, with its ring. ghost(0 to 1) shows where modulation has taken it, and ghost(null) that nothing moves it; label is
  // its name's element; lamp, when asked for, is a small light beside it, lit by the class "on".
  function knob(state, options = {}) {
    if (state.mod && options.mod !== false) return moved(state, state.mod, { ...phaseTag(state), ...options });
    const { label, badge, reset, colour = "var(--amber)", lamp = false } = said(state, options);
    const size = look.knobSize ?? (look.readable === "large" ? 60 : 43), wrap = Math.round(size * 52 / 43);
    const el = make("ctrl", `${badgeHtml(badge)}<div class="ctrl-main" style="width:${Math.max(62, wrap + 12)}px"><div class="knob-wrap" style="width:${wrap}px;height:${wrap}px"><svg class="knob-arc" viewBox="0 0 56 56">${ticks(look.ticks ?? "#b08a4c")}<path d="${arc}" fill="none" stroke="${look.track ?? "#8a6c3c"}" stroke-width="1.6"/><path class="arc-mod" d="${arc}" pathLength="100" fill="none" stroke="var(--cyan)" stroke-width="1.5" opacity="0.55" stroke-dasharray="100" stroke-dashoffset="100"/><path class="arc-val" d="${arc}" pathLength="100" fill="none" stroke="${colour}" stroke-width="3" stroke-linecap="round" stroke-dasharray="100" stroke-dashoffset="100"/></svg><div class="knob-crown" style="width:${size}px;height:${size}px"></div>${lamp ? '<div class="loop-dot"></div>' : ""}</div><div class="ctrl-label" data-value>${label}</div></div>`);
    const turn = picture(el.querySelector(".knob-crown"), "knob", size, size);
    const ring = el.querySelector(".arc-val"), ghostRing = el.querySelector(".arc-mod"), dot = el.querySelector(".loop-dot");
    const draw = (path, n) => { path.style.strokeDashoffset = (100 * (1 - unit01(n))).toFixed(1); };
    if (dot) {
      picture(dot, "led", 13, 13);
      dot.addEventListener("dblclick", e => e.stopPropagation());
      dot.addEventListener("pointerdown", e => e.stopPropagation());
    }
    follow(state, () => { const n = state.getNormalisedValue(); turn(n); draw(ring, n); draw(ghostRing, n); });
    turns(el, state, 320, reset);
    belongs(el, state, options.steady ? null : el.querySelector(".ctrl-label"));   // steady: its value is always shown somewhere else
    return { el, label: el.querySelector(".ctrl-label"), lamp: dot, ghost: n => draw(ghostRing, n ?? state.getNormalisedValue()) };
  }

  // The small black knob for an amount either side of noon, with a tag for what it listens to. word puts another word
  // on its readout than the look's (MOD); rest is where it does nothing (0.5, noon; 0 for an amount from fully left).
  // Put it in a knob's el (Lab.moved does): dragging it doesn't move its parent. For a fader use
  // Lab.movedFader, which puts it to the right so the fader keeps its height.
  function amount(state, { tag = "", tagClass = "", text = n => Math.round(n * 200 - 100) + "%", reset = state.reset ?? null, word = look.amountLabel, rest = 0.5 } = {}) {
    const el = make("att-wrap", `<div class="att-top-row"><div class="att-dial"></div>${tag ? `<span class="src-badge ${tagClass}">${tag}</span>` : ""}</div><div class="att-val" data-value></div>`);
    const small = look.amountSize ?? 24;
    const dial = el.querySelector(".att-dial"), value = el.querySelector(".att-val"), turn = picture(dial, "knob_small", small, small);
    dial.style.width = dial.style.height = small + "px";
    follow(state, () => {
      const n = state.getNormalisedValue(), on = Math.abs(n - rest) > 1e-6;
      turn(n);
      dial.classList.toggle("active", on);
      value.classList.toggle("nz", on);
      // With a word on it, the amount is in a small readout of its own, right-aligned and always as wide, so neither
      // moves as it changes.
      if (word) value.innerHTML = `<span class="att-word">${word}</span><span class="att-num">${text(n)}</span>`;
      else value.textContent = text(n);
    });
    el.addEventListener("pointerdown", e => e.stopPropagation());
    el.addEventListener("dblclick", e => e.stopPropagation());
    turns(el, state, 220, reset);
    belongs(el, state);
    return { el };
  }

  // A plain knob of any size, on its own, for a header.
  function plainKnob(el, state, { size = 27, reset = null, grab = el } = {}) {
    const turn = picture(el, "knob", size, size);
    follow(state, () => turn(state.getNormalisedValue()));
    turns(grab, state, 320, reset);
  }

  function fader(state, options = {}) {
    if (state.mod && options.mod !== false) return movedFader(state, state.mod, { ...phaseTag(state), ...options });
    const { label, badge, reset } = said(state, options);
    const el = make("fader-ctrl", `${badgeHtml(badge)}<div class="fader-track"><div class="fader-slot"></div><div class="fader-cap mod-ghost"></div><div class="fader-cap"></div></div><div class="ctrl-label" data-value>${label}</div>`);
    const [ghostCap, cap] = el.querySelectorAll(".fader-cap");
    scale(el.querySelector(".fader-track"));
    // Moved without a new place in the page's layout: a ghost moves all the time.
    let tall = 0;
    const put = (c, n) => {
      const at = 8 + unit01(n) * 84;
      if (!(tall ||= el.querySelector(".fader-track").clientHeight)) { c.style.bottom = at + "%"; return; }
      const to = `translate(-50%, calc(50% - ${(at / 100 * tall).toFixed(1)}px))`;
      if (c.style.bottom !== "0px") c.style.bottom = "0px";
      if (c.dataset.to !== to) c.style.transform = c.dataset.to = to;
    };
    // Lab.look({ fader: { track, cap: [width, height] } }) makes them bigger.
    const [capWidth, capHeight] = look.fader?.cap ?? [28, 21];
    if (look.fader?.track) el.querySelector(".fader-track").style.width = look.fader.track + "px";
    for (const c of [ghostCap, cap]) {
      c.style.width = capWidth + "px";
      c.style.height = capHeight + "px";
      picture(c, "fader_cap", capHeight);
    }
    follow(state, () => { put(cap, state.getNormalisedValue()); put(ghostCap, state.getNormalisedValue()); });
    turns(el, state, 180, reset);
    belongs(el, state, el.querySelector(".ctrl-label"));
    return { el, label: el.querySelector(".ctrl-label"), ghost: n => put(ghostCap, n ?? state.getNormalisedValue()) };
  }

  // A fader's scale, both sides: a long mark at each quarter, a short one every twentieth. Each mark is put on a whole
  // pixel, so they are all as sharp and as bright as each other at any size.
  function scale(track) {
    const el = make("fader-scale"), marks = [];
    for (let i = 0; i <= 20; i++)
      for (const side of ["l", "r"]) {
        const mark = make(`${side}${i % 5 ? "" : " long"}`, "", "i");
        if (look.ticks) mark.style.background = look.ticks;
        el.appendChild(mark);
        marks.push([mark, i]);
      }
    track.classList.add("scaled");
    track.appendChild(el);
    const place = () => { const h = el.clientHeight - 1; marks.forEach(([mark, i]) => { mark.style.top = Math.round(i * h / 20) + "px"; }); };
    place();
    if (window.ResizeObserver) new ResizeObserver(place).observe(el);
  }

  // Drag along `track`, whose ends are `edge` pixels in. A press moves the control there, unless
  // Shift is down: then it stays, and moves finely.
  function slides(el, track, state, edge = 0) {
    dragging(el, e => {
      const box = track.getBoundingClientRect(), inset = edge * box.width / track.offsetWidth;
      const along = ev => (ev.clientX - box.left - inset) / (box.width - 2 * inset);
      if (!e.shiftKey) state.setNormalisedValue(unit01(along(e)));
      return nudges(e, state, along);
    });
  }

  // Across, in a wrapper the page has. The cap goes where it is pressed.
  function crossfader(el, state, options = {}) {
    const { badge, reset } = said(state, options);
    el.classList.add("xfader-ctrl");
    el.innerHTML = `<div class="xfader-track"><div class="xfader-cap"></div></div>${badgeHtml(badge)}`;
    const cap = el.querySelector(".xfader-cap"), track = el.querySelector(".xfader-track");
    picture(cap, "slider_cap", 26);
    follow(state, () => { cap.style.left = (state.getNormalisedValue() * 100) + "%"; });
    slides(el, track, state);
    if (reset) el.addEventListener("dblclick", reset);
    belongs(el, state);
  }

  // Fills the slot of an <input type="range"> up to its cap. The stylesheet does the rest. The
  // browser's own dragging has no fine control, so it is dragged like the others.
  function slider(input) {
    const span = input.max - input.min;
    input.step = "any";
    input.title ||= "Hold Shift while dragging for fine control";
    input.addEventListener("mousedown", e => e.preventDefault());
    slides(input, input, {
      getNormalisedValue: () => (input.value - input.min) / span,
      setNormalisedValue: v => { input.value = Number(input.min) + v * span; input.dispatchEvent(new Event("input", { bubbles: true })); }
    }, 5);
    const paint = () => input.style.setProperty("--fill", (input.value - input.min) / (input.max - input.min));
    input.addEventListener("input", paint);
    paint();
  }

  // A button that glows with the class "active". What it does is up to the page.
  function pill({ label = "", badge = "" } = {}) {
    const el = make("pill-ctrl", `${badgeHtml(badge)}<button type="button" class="pill-btn"><span>${label}</span></button>`);
    const button = el.querySelector("button"), text = button.querySelector("span");
    return { el, button, text: t => { text.textContent = t; }, lit: on => button.classList.toggle("active", on) };
  }

  // A pill that works a control: a toggle flips, a trigger is on while pressed, and one with
  // labels shows its choice and steps to the next.
  function button(state, options = {}) {
    const part = pill(said(state, options));
    follow(state, () => {
      part.lit(state.kind === "choice" ? state.getScaledValue() > 0 : state.isOn());
      if (state.kind === "choice") part.text(state.text());
    });
    part.button.addEventListener("pointerdown", () => {
      if (state.kind === "trigger") {
        state.setNormalisedValue(1);
        window.addEventListener("pointerup", () => setTimeout(() => state.setNormalisedValue(0), 60), { once: true });
      } else if (state.kind === "choice") state.setScaledValue((state.getScaledValue() + 1) % state.labels.length);
      else state.setNormalisedValue(state.isOn() ? 0 : 1);
    });
    belongs(part.el, state);
    if (part.button) part.button.title = part.el.title;   // on the button itself too, so hovering it always shows it
    return part;
  }

  // The CC switch: a pill (and the C key) that shows or hides every CC tag on the panel, hidden unless asked, so
  // they are there while a controller is set up and out of the way the rest of the time. Each control's tooltip
  // still ends with its CC. Remembered in this browser where it can be.
  function ccSwitch({ key: letter = "c" } = {}) {
    const part = pill({ label: "CC" });
    part.el.title = part.button.title = "CC: shows or hides the MIDI CC number on every control, for setting up a " +
      "controller. Hidden, each control's tooltip still ends with its CC. " + letter.toUpperCase() + " on the keyboard does the same";
    let shown = false;
    try { shown = localStorage.getItem("lab-cc-shown") === "1"; } catch {}
    const show = on => {
      shown = on;
      document.documentElement.classList.toggle("lab-hide-cc", !on);
      part.lit(on);
      try { localStorage.setItem("lab-cc-shown", on ? "1" : "0"); } catch {}
    };
    part.button.addEventListener("click", () => show(!shown));
    window.addEventListener("keydown", e => {
      if (e.key.toLowerCase() !== letter || e.metaKey || e.ctrlKey || e.altKey || e.target.closest?.("input, textarea, select")) return;
      show(!shown);
    });
    show(shown);
    return part;
  }

  // Presets for a control: a row of pills under it, each setting it to one value, lit while it is there.
  // list is [[label, value], ...] in the control's own units.
  function presets(state, list, { width = 190, near = 0.0005, help = [] } = {}) {
    const el = make("choice-row presets", "");
    el.style.width = width + "px";
    const pills = list.map(([label, value], i) => {
      const b = document.createElement("button");
      b.type = "button";
      b.className = "pill-btn";
      b.textContent = label;
      if (help[i]) b.title = help[i];
      b.addEventListener("click", () => state.setScaledValue(value));
      el.appendChild(b);
      return [b, value];
    });
    follow(state, () => pills.forEach(([b, value]) => b.classList.toggle("active", Math.abs(state.getScaledValue() - value) < near)));
    return { el, set: value => state.setScaledValue(value) };
  }

  // A transport key, as on a tape deck (parts/key_<symbol>_strip.png: up, then latched down and lit): rec,
  // stop, play, rev, rtz (back to the start) or eject, with its name under it. On its own it works its control as
  // button() does. A transport whose keys light by what is happening, not only by their own control (Stop lit
  // while stopped, say), gives lit: () => true or false, and calls the returned show() when that changes.
  // A slice key has four frames (up, lit, muted, lit while muted): give it frame: () => 0 to 3.
  function key(state, { symbol, lit = null, frame: which = null, width = 84, ...options } = {}) {
    const { label, badge } = said(state, options);
    const el = make("key-ctrl", `${badgeHtml(badge)}<div class="key-face" role="button" tabindex="0"></div><div class="key-label">${label}</div>`);
    const face = el.querySelector(".key-face");
    const [, , w, h] = pictures["key_" + symbol].part;
    const frame = picture(face, "key_" + symbol, Math.round(width * h / w), width);
    const frames = pictures["key_" + symbol].frames;
    const show = () => frame(which ? which() / (frames - 1) : (lit ? lit() : state.isOn()) ? 1 : 0);
    follow(state, show);
    face.addEventListener("pointerdown", e => {
      if (e.button !== 0) return;
      if (state.kind === "trigger") {
        state.setNormalisedValue(1);
        window.addEventListener("pointerup", () => setTimeout(() => state.setNormalisedValue(0), 120), { once: true });
      } else state.setNormalisedValue(state.isOn() ? 0 : 1);
    });
    face.title = withCc(state.help ?? "", state);
    belongs(el, state);
    return { el, show };
  }

  // Fine: on only while it, the computer's Shift or its MIDI button is held. Its control is the
  // capsule's midiFine parameter, which makes a MIDI controller's knobs move finely.
  function fineButton(state, options = {}) {
    const part = pill(said(state, options)), b = part.button;
    b.title = "While this is held, the knobs on your MIDI controller move 12 times less. Holding the computer's Shift does the same here";
    // Letting go of the last of these turns it off, unless it was on before them: that is the MIDI button.
    const held = new Set();
    let ours = false;
    const hold = (what, on) => {
      if (on === held.has(what)) return;
      if (on && !held.size) ours = state.getNormalisedValue() <= 0.5;
      if (on) held.add(what); else held.delete(what);
      if (ours && (on || !held.size)) state.setNormalisedValue(on ? 1 : 0);
    };
    b.addEventListener("pointerdown", e => { if (e.button === 0) { b.setPointerCapture(e.pointerId); hold("button", true); } });
    for (const type of ["pointerup", "pointercancel"]) b.addEventListener(type, () => hold("button", false));
    window.addEventListener("keydown", e => { if (e.key === "Shift") hold("shift", true); });
    window.addEventListener("keyup", e => { if (e.key === "Shift") hold("shift", false); });
    window.addEventListener("blur", () => hold("shift", false));
    follow(state, () => part.lit(state.isOn()));
    b.title = withCc(b.title, state);
    part.el.title = b.title;
    belongs(part.el, state);
    return part;
  }

  // One button for each of a control's choices, the chosen one lit. setLabels changes the list.
  function choice(state, labels = state.labels, options = {}) {
    const { badge } = said(state, options);
    const el = make("choice-row");
    let buttons = [];
    const paint = () => {
      const at = Math.round(state.getNormalisedValue() * (buttons.length - 1));
      buttons.forEach((b, i) => b.classList.toggle("active", i === at));
    };
    const setLabels = list => {
      el.innerHTML = badgeHtml(badge);
      buttons = list.map((name, i) => {
        const b = make("pill-btn", "", "button");
        b.type = "button";
        b.textContent = name;
        b.addEventListener("click", () => state.setNormalisedValue(list.length > 1 ? i / (list.length - 1) : 0));
        el.appendChild(b);
        return b;
      });
      paint();
    };
    setLabels(labels);
    state.valueChangedEvent.addListener(paint);
    belongs(el, state);
    return { el, setLabels };
  }

  // ---- displays ----

  // A capacitor: a valve that warms as it charges and flares when it fires, and its button.
  function capacitor({ name = "C1", colour = "var(--amber)" } = {}) {
    const el = make("cap-col", `<div class="cap-tube"></div><div class="cap-line"><div class="cap-readout"><span style="color:${colour};font-weight:bold;">${name}</span><span class="cap-pct">0%</span><span class="cap-state">CHG</span></div></div><button type="button" class="cap-trig-btn"><span>TRIG</span></button>`);
    el.style.setProperty("--ccol", colour);
    const tube = el.querySelector(".cap-tube"), percent = el.querySelector(".cap-pct"), word = el.querySelector(".cap-state");
    const heat = picture(tube, "valve", 58, 47);
    return {
      el,
      button: el.querySelector("button"),
      // charge and burst are 0 to 1; fired is true for a moment as it goes off.
      show(charge, burst, fired = false) {
        const hot = Math.max(0.6 * unit01(charge), unit01(burst));
        heat(hot);
        const glow = (Math.round(20 * (0.3 + 0.7 * hot)) / 20).toFixed(2);
        if (glow !== el.style.getPropertyValue("--heat")) el.style.setProperty("--heat", glow);
        tube.classList.toggle("burst", fired || burst > 0.25);
        const [at, state, look] = fired ? [1, "FSU", " fsu"] : burst > 0.01 ? [burst, "DEC", " dec"] : [charge, "CHG", ""];
        write(percent, Math.round(unit01(at) * 100) + "%");
        write(word, state);
        if (word.className !== "cap-state" + look) word.className = "cap-state" + look;
      }
    };
  }

  // The Lorenz butterfly. Returns draw(x, z, stir), once a screen frame: stir is how hard
  // something is kicking it, 0 for not at all.
  function lorenz(canvas) {
    const ctx = canvas.getContext("2d"), trail = [], longest = 900, piece = 12;
    return (x, z, stir = 0) => {
      const W = canvas.width, H = canvas.height;
      const px = W * 0.5 + (x / 28) * (W * 0.42), py = H * 0.5 - ((z - 25) / 24) * (H * 0.42);
      // A point for each couple of pixels it moves, so a very slow one still leaves a trail.
      const last = trail[trail.length - 1];
      if (!last || Math.hypot(px - last[0], py - last[1]) >= 2) trail.push([px, py]);
      if (trail.length > longest) trail.shift();

      ctx.fillStyle = "#11120e";
      ctx.fillRect(0, 0, W, H);
      ctx.lineWidth = 2;
      ctx.strokeStyle = stir > 0.05 ? `rgba(255,181,58,${Math.min(0.65, 0.06 + stir * 0.25).toFixed(2)})` : "rgba(255,255,255,0.06)";
      ctx.beginPath(); ctx.moveTo(W / 2, 0); ctx.lineTo(W / 2, H); ctx.moveTo(0, H / 2); ctx.lineTo(W, H / 2); ctx.stroke();
      ctx.strokeStyle = "rgba(220,140,60,0.75)";
      for (const [cx, cy, dx, dy] of [[14, 14, 1, 1], [W - 14, 14, -1, 1], [14, H - 14, 1, -1], [W - 14, H - 14, -1, -1]]) {
        ctx.beginPath(); ctx.moveTo(cx + dx * 22, cy); ctx.lineTo(cx, cy); ctx.lineTo(cx, cy + dy * 18); ctx.stroke();
      }
      // Amber on the left wing, cyan on the right, in fading stretches.
      const warm = Math.min(1, stir * 0.65);
      ctx.lineWidth = 2 + warm * 1.2;
      for (let i = 0; i + 1 < trail.length; i += piece) {
        const fade = (0.1 + 0.8 * Math.min(1, (i + piece) / trail.length)).toFixed(2);
        ctx.strokeStyle = trail[i][0] > W / 2 && warm < 0.5 ? `rgba(111,207,230,${fade})` : `rgba(255,172,69,${fade})`;
        ctx.beginPath(); ctx.moveTo(...trail[i]);
        for (let k = i + 1; k <= Math.min(i + piece, trail.length - 1); k++) ctx.lineTo(...trail[k]);
        ctx.stroke();
      }
      ctx.fillStyle = warm > 0.25 ? "#ff5a3c" : "#ffb53a";
      ctx.beginPath(); ctx.arc(px, py, 5 + warm * 4, 0, Math.PI * 2); ctx.fill();
    };
  }

  // A source's reading, -1 to 1, on a little brass slider.
  function reading(name, colour) {
    const el = make("q-meter", `<div class="q-line"><div class="q-meter-head"><span style="color:${colour};font-weight:bold;">${name}</span><span style="color:#d8e2dc;">0.00</span></div></div><div class="q-bar-bg"><div class="q-bar-fill" style="left:-2px;"></div></div>`);
    const cap = el.querySelector(".q-bar-fill"), value = el.querySelector(".q-meter-head span:last-child");
    let across = 0;
    return { el, show(v) { write(value, (v >= 0 ? "+" : "") + v.toFixed(2)); cap.style.transform = `translateX(${((v + 1) * 0.5 * (across ||= cap.parentElement.clientWidth)).toFixed(1)}px)`; } };
  }

  // A level meter in `el`, -60 to 0 dB. Give hit() each channel's peak as it comes; it falls by
  // itself, 30 dB a second. `clip` is lit for a moment at 0 dB.
  function meter(el, channels = 2, clip = null) {
    el.classList.add("meter");
    el.innerHTML = "<div><i></i></div>".repeat(channels);
    const bars = [...el.querySelectorAll("i")], level = bars.map(() => 0), shown = bars.map(() => "");
    let clipUntil = 0, last = 0, running = false;
    // Runs only while there is something to show, and touches the page only when that has changed.
    const draw = now => {
      const fall = Math.pow(10, -Math.max(0, now - last) / 1000 * 30 / 20);
      last = now;
      const next = level.map(v => v > 0.001 ? (Math.round(40 * unit01((20 * Math.log10(v) + 60) / 60)) / 40).toFixed(3) : "0.000");
      if (next.some((v, i) => v !== shown[i])) inTurn(el, () => bars.forEach((bar, i) => {
        shown[i] = next[i];
        bar.style.transform = `scaleX(${next[i]})`;
        bar.classList.toggle("hot", next[i] > 0.9);
      }));
      level.forEach((v, i) => { level[i] = v * fall; });
      if (clip) clip.classList.toggle("on", now < clipUntil);
      running = now < clipUntil || next.some(v => v !== "0.000");
      if (running) requestAnimationFrame(draw);
    };
    return peaks => {
      peaks.forEach((peak, i) => {
        level[i] = Math.max(level[i], peak);
        if (peak >= 1) clipUntil = performance.now() + 1500;
      });
      if (!running) { running = true; last = performance.now(); requestAnimationFrame(draw); }
    };
  }

  // Scales a panel to fill the window, less a margin across and down.
  function fit(stage, across = 0, down = 0) {
    shrink(stage);
    // On Linux zoom, not a transform: WebKitGTK with the graphics card draws a transformed panel at its unscaled size and
    // stretches it, so it comes out soft. zoom draws it at the size it is shown. Elsewhere the transform it was tested with.
    let w = stage.offsetWidth, h = stage.offsetHeight;
    const scale = () => {
      if (!onLinux) { w = stage.offsetWidth; h = stage.offsetHeight; }   // a late font can change it. zoom would change it too
      const s = Math.max(0.45, Math.min(2, Math.min((window.innerWidth - across) / w, (window.innerHeight - down) / h))).toFixed(3);
      if (onLinux) stage.style.zoom = s;
      else stage.style.transform = `scale(${s})`;
    };
    window.addEventListener("resize", scale);
    if (!onLinux) document.fonts.ready.then(scale);
    scale();
  }

  // The standard every panel is held to, checked on the page as it is shown (Lab.check(panel)): on screen, no
  // writing smaller than minText pixels (at the size the panel is shown, after Lab.fit), no writing cut off or
  // touching other writing, nothing moving when a control shows its value, nothing spilling out of its section, nothing greyed out that a grid could pick,
  // no filter over a big part of the panel (it slows all of it), no screen drawn outside inTurn and eachFrame (the same), and every button, key and knob with a tooltip. With ?check in the address it runs by itself, outlines
  // what fails in red and says how many; Lab.check() returns the list either way.
  // check.also (fn) is for a part with a check of its own: fn is run once the page is up, with ?check only, and gives (or promises) a list of
  // { el, why, what }.
  const alsoChecks = [];
  let alsoFound = [], alsoBusy = false;
  function check(panel = document.querySelector(".panel") ?? document.querySelector(".stage"), { minText = 10, show = /[?&]check\b/.test(location.search) } = {}) {
    if (!panel) return [];
    const scale = panel.getBoundingClientRect().width / (panel.offsetWidth || 1);
    const seen = el => el.offsetParent !== null && getComputedStyle(el).visibility !== "hidden";
    const found = [];
    const note = (el, why) => { found.push({ why, what: (el.textContent || el.title || el.className).trim().slice(0, 40), el }); };
    for (const el of panel.querySelectorAll("*")) {
      if (!seen(el)) continue;
      const own = [...el.childNodes].some(n => n.nodeType === 3 && n.textContent.trim());
      if (own) {
        const px = parseFloat(getComputedStyle(el).fontSize) * scale;
        if (px < minText) note(el, `writing ${px.toFixed(1)} px on screen, under ${minText}`);
      }
    }
    // Writing cut off: taller than its line, or clipped by a box that hides what spills.
    for (const el of panel.querySelectorAll("*")) {
      if (!seen(el) || !el.textContent.trim()) continue;
      const cs = getComputedStyle(el);
      const own = [...el.childNodes].some(n => n.nodeType === 3 && n.textContent.trim());
      const lh = parseFloat(cs.lineHeight);
      const clips = s => s.overflow !== "visible";
      if (own && lh && lh < parseFloat(cs.fontSize) * 0.95 && (clips(cs) || clips(getComputedStyle(el.parentElement))))
        note(el, "writing taller than its line, so its top or bottom is cut");
      else if (cs.overflow !== "visible" && (el.scrollHeight > el.clientHeight + 1 || el.scrollWidth > el.clientWidth + 1)) note(el, "writing cut off by its box");
    }
    // Heavy: a filter (a drop-shadow, a blur) is worked out over all of its element whenever anything on it changes, so one on
    // something big slows the whole panel. The corner screws' shadow did, on Linux. Use box-shadow, or put it on the small parts.
    const whole = panel.getBoundingClientRect(), all = whole.width * whole.height;
    for (const el of [panel, ...panel.querySelectorAll("*")]) {
      if (!seen(el) && el !== panel) continue;
      const box = el.getBoundingClientRect();
      if (box.width * box.height < 0.1 * all) continue;
      for (const part of [null, "::before", "::after"]) {
        const cs = getComputedStyle(el, part);
        if ((part && cs.content === "none") || (cs.filter === "none" && (cs.backdropFilter ?? "none") === "none")) continue;
        note(el, `a filter over a big part of the panel${part ? " (its " + part + ")" : ""}: it slows everything on it`);
      }
    }
    // Labels on top of each other: two control or key labels in a section that touch.
    for (const box of panel.querySelectorAll(".plate, .well")) {
      const inked = el => { const r = document.createRange(); r.selectNodeContents(el); return r.getBoundingClientRect(); };
      const labels = [...box.querySelectorAll(".ctrl-label, .key-label, .att-word")].filter(el => seen(el) && el.textContent.trim()).map(el => [el, inked(el)]);
      for (let i = 0; i < labels.length; i++) for (let j = i + 1; j < labels.length; j++) {
        const [a, ra] = labels[i], [b, rb] = labels[j];
        const gap = 3 * scale;
        if (ra.left < rb.right + gap && rb.left < ra.right + gap && ra.top < rb.bottom && rb.top < ra.bottom) note(b, `touches ${a.textContent.trim()}`);
      }
    }
    // Steady: a control showing its value in place of its name (as it does while it moves) moves nothing else.
    const parts = [...panel.querySelectorAll(".ctrl, .fader-ctrl, .key-ctrl, .pill-ctrl, .choice-row")].filter(seen);
    const where = () => parts.map(el => { const r = el.getBoundingClientRect(); return r.left + "," + r.top; });
    const still = where();
    for (const label of panel.querySelectorAll(".ctrl-label[data-value]")) {
      if (!seen(label)) continue;
      const was = label.textContent;
      label.textContent = "early 50%";
      const now = where();
      label.textContent = was;
      const owner = label.closest(".ctrl, .fader-ctrl");
      const pushed = parts.filter((el, i) => now[i] !== still[i] && el !== owner && !el.contains(label));
      if (pushed.length) note(label, `showing its value moves ${pushed.length} other control${pushed.length > 1 ? "s" : ""}`);
    }
    for (const box of panel.querySelectorAll(".plate, .well, .panel-header")) {
      const r = box.getBoundingClientRect();
      for (const el of box.querySelectorAll(".ctrl, .key-ctrl, .pill-ctrl, .att-wrap, .resets, .choice-row")) {
        if (!seen(el)) continue;
        const e = el.getBoundingClientRect();
        if (e.left < r.left - 1 || e.right > r.right + 1 || e.top < r.top - 1 || e.bottom > r.bottom + 1) note(el, "spills out of its section");
      }
    }
    // Everything a patchable grid can pick is bright, lights up and takes a click while it is being patched, whatever state it is in.
    for (const [picking, what] of [["v-patching", "[data-target]"], ["v-choosing", "[data-source]"]]) {
      const already = document.body.classList.contains(picking);
      const looks = el => [el, ...el.querySelectorAll("*")].map(one => { const cs = getComputedStyle(one); return cs.boxShadow + cs.outlineStyle + cs.outlineColor; }).join();
      document.body.classList.remove(picking);
      const unlit = new Map([...panel.querySelectorAll(what)].map(el => [el, looks(el)]));
      document.body.classList.add(picking);
      for (const el of panel.querySelectorAll(what)) {
        let bright = 1;
        for (let up = el; up && up !== panel; up = up.parentElement) bright *= parseFloat(getComputedStyle(up).opacity);
        if (bright < 0.95 || getComputedStyle(el).pointerEvents === "none") note(el, "can't be picked while patching: it is greyed out, or takes no click");
        else if (seen(el) && looks(el) === unlit.get(el)) note(el, "doesn't light while patching, so it can't be seen that it can be picked");
      }
      document.body.classList.toggle(picking, already);
    }
    for (const el of panel.querySelectorAll("button, .key-face, .knob-wrap, .att-dial")) {
      if (!seen(el)) continue;
      let up = el, told = false;
      while (up && up !== panel) { if (up.title && !/^CC \d+$/.test(up.title)) { told = true; break; } up = up.parentElement; }
      if (!told) note(el, "no tooltip");
    }
    found.push(...alsoFound);
    if (show) {
      document.querySelectorAll(".lab-check-fail").forEach(el => el.classList.remove("lab-check-fail"));
      found.forEach(f => f.el.classList.add("lab-check-fail"));
      let badge = document.getElementById("lab-check");
      if (!badge) { badge = make("lab-check-badge"); badge.id = "lab-check"; document.body.appendChild(badge); }
      const kinds = {};
      for (const f of found) { const k = f.why.replace(/[\d.]+ px/, "n px").replace(/^touches .*/, "touches other writing").replace(/moves \d+ other controls?/, "moves other controls"); kinds[k] = (kinds[k] || 0) + 1; }
      badge.textContent = alsoBusy ? "Panel check: turning the knobs" : found.length ? `Panel check: ${found.length} to fix (outlined red): ` + Object.entries(kinds).map(([k, n]) => `${n} ${k}`).join("; ") : "Panel check: all good";
      badge.classList.toggle("ok", !found.length && !alsoBusy);
      console.table(found.map(({ why, what }) => ({ why, what })));
    }
    return found;
  }
  if (/[?&]check\b/.test(location.search))
    window.addEventListener("load", () => setTimeout(async () => {
      alsoBusy = alsoChecks.length > 0;
      check();
      window.addEventListener("resize", () => check());
      if (!alsoBusy) return;
      for (const one of alsoChecks)
        try { alsoFound.push(...await one()); } catch (error) { alsoFound.push({ el: document.body, what: "", why: `a check stopped: ${error.message}` }); }
      alsoBusy = false;
      check();
    }, 300));
  check.also = fn => { alsoChecks.push(fn); };
  // With ?check: moves every knob a hair for 20 frames and puts it back, and looks for a screen drawn frame after frame by the page
  // itself. A page that only draws when sound arrives has to be weighed (scripts/weight.sh).
  if (/[?&]check\b/.test(location.search)) {
    const drawn = new Map();
    let frame = 0;
    for (const name of ["fillRect", "clearRect", "drawImage", "stroke", "fill", "putImageData"]) {
      const real = CanvasRenderingContext2D.prototype[name];
      CanvasRenderingContext2D.prototype[name] = function (...all) {
        if (!atTurn && frame && this.canvas.matches?.(screens)) drawn.set(this.canvas, (drawn.get(this.canvas) ?? new Set()).add(frame));
        return real.apply(this, all);
      };
    }
    check.also(async () => {
      const knobs = [...made].filter(c => c.kind === "continuous").map(c => [c, c.getNormalisedValue()]);
      for (frame = 1; frame <= 20; frame++) {
        knobs.forEach(([c, at]) => c.setNormalisedValue(at + (at > 0.5 ? -1 : 1) * 0.0005 * (frame % 2)));
        await new Promise(done => requestAnimationFrame(done));
      }
      frame = 0;
      knobs.forEach(([c, at]) => c.setNormalisedValue(at));
      return [...drawn].filter(([, frames]) => frames.size > 5).map(([el]) => ({ el, what: el.id, why: "a screen drawn outside Lab.inTurn and Lab.eachFrame: on Linux it can take a whole core" }));
    });
  }

  // A knob with its attenuverter beside it, tagged with what moves it (from Sloth No More). show(0 to 1)
  // puts a dot on the ring where modulation has taken it, and a line to it from where the knob is set.
  // live() says whether to show them: say false while the amount is 0 or modulation is off.
  function moved(state, by, { tag = "", tagClass = "", colour = "var(--amber)", mark = "#fff", live = () => true, reset, byReset, steady = false } = {}) {
    const knobPart = knob(state, { colour, mod: false, steady, ...(reset === undefined ? {} : { reset }) });
    knobPart.el.appendChild(amount(by, { tag, tagClass, ...(byReset === undefined ? {} : { reset: byReset }) }).el);
    const ring = knobPart.el.querySelector(".knob-arc");
    ring.insertAdjacentHTML("beforeend", `<path class="moved-line" d="${arc}" pathLength="100" fill="none" stroke="${mark}" stroke-width="3"/><circle class="moved-dot" r="3.8" fill="${mark}" stroke="#12120e" stroke-width="1"/>`);
    const line = ring.querySelector(".moved-line"), dot = ring.querySelector(".moved-dot");
    const show = value => {
      const on = Math.abs(by.getNormalisedValue() - 0.5) > 1e-6 && live();
      line.style.display = dot.style.display = on ? "" : "none";
      if (!on) return;
      const at = unit01(value), set = state.getNormalisedValue(), angle = (-225 + 270 * at) * Math.PI / 180;
      line.setAttribute("stroke-dasharray", `0 ${Math.min(at, set) * 100} ${Math.abs(at - set) * 100} 200`);
      dot.setAttribute("cx", 28 + 24 * Math.cos(angle));
      dot.setAttribute("cy", 28 + 24 * Math.sin(angle));
    };
    show(0);
    state.showMoved = show;
    return { ...knobPart, show };
  }

  // The same for a fader: the attenuverter to its right, and the dot and line along its slot. The
  // attenuverter sits in the gap and takes no room, so faders space evenly with or without one.
  function movedFader(state, by, { tag = "", tagClass = "", colour = "var(--amber)", live = () => true, reset, byReset } = {}) {
    const faderPart = fader(state, { mod: false, ...(reset === undefined ? {} : { reset }) }), el = faderPart.el;
    const att = amount(by, { tag, tagClass, ...(byReset === undefined ? {} : { reset: byReset }) }).el;
    att.style.cssText = "position:absolute;left:calc(50% + 30px);top:50%;transform:translateY(-50%);z-index:1;";
    el.append(att);
    const track = el.querySelector(".fader-track"), line = make("moved-line"), dot = make("moved-dot");
    line.style.cssText = `position:absolute;left:50%;width:4px;margin-left:-2px;background:${colour};pointer-events:none;`;
    dot.style.cssText = `position:absolute;left:50%;width:10px;height:10px;margin:0 0 -5px -5px;border-radius:50%;box-sizing:border-box;border:1px solid #12120e;background:${colour};pointer-events:none;`;
    track.append(line, dot);
    const show = value => {
      const on = Math.abs(by.getNormalisedValue() - 0.5) > 1e-6 && live(), set = state.getNormalisedValue(), at = on ? unit01(value) : set;
      faderPart.ghost(set);
      line.style.display = dot.style.display = on ? "" : "none";
      line.style.bottom = 8 + Math.min(at, set) * 84 + "%";
      line.style.height = Math.abs(at - set) * 84 + "%";
      dot.style.bottom = 8 + at * 84 + "%";
    };
    show(0);
    state.showMoved = show;
    return { el, label: faderPart.label, ghost: faderPart.ghost, fader: faderPart, show };
  }

  // A section's Reset buttons, standard on every pedal (from Sloth No More): Reset puts its knobs back
  // where they start, Reset Mod sends its attenuverters to 0. Switches stay. list is
  // [{ id: "delay_reset", knobs: ["time", "feedback"] }, { id: "delay_mod_reset", knobs: ["time_mod"], toZero: true }],
  // the same lists as the capsule's (params/Resets.h). A click works here as well, so it works while the
  // host isn't playing. Put el in the section's label: it sits on the right.
  function resets(controlsById, list) {
    const el = make("resets"), parts = [];
    for (const { id, knobs, toZero = false } of list) {
      const part = button(controlsById[id]);
      part.el.title ||= toZero ? "Turns this section's small modulation knobs back to 0, so nothing here moves"
        : "Puts this section's knobs back where they start";
      part.button.addEventListener("click", () => {
        for (const knob of knobs) toZero ? controlsById[knob].setScaledValue(0) : controlsById[knob].reset();
      });
      el.append(part.el);
      parts.push(part);
    }
    return { el, parts };
  }

  // The standard input stage, for the header: Input in dB (drag it, double-click for 0 dB), Mute and a meter.
  // c needs input_level (-24 to 12 dB) and input_mute (a toggle). A sketch feeds the meter by itself; a
  // plugin page calls c.input_level.showPeak([left, right]).
  // mute: false leaves the Mute button out, for a page that has it elsewhere (deck.js, the transport's IN MUTE). size is the
  // knob's. A double-click anywhere on it, its number too, is 0 dB.
  function input(c, { mute = true, size = 27 } = {}) {
    const el = make("input-strip", `<div class="input-knob" data-param="input_level"><span>INPUT</span><div class="input-dial" style="width: ${size}px; height: ${size}px"></div><span class="input-db"></span></div>`);
    const grab = el.querySelector(".input-knob"), db = el.querySelector(".input-db");
    plainKnob(el.querySelector(".input-dial"), c.input_level, { size, reset: c.input_level.reset, grab });
    // Rounded before the sign, so a hair off zero, as a plugin sends it, is "0.0" and not "+0.0" or "-0.0".
    const say = () => { const v = Math.round(c.input_level.getScaledValue() * 10) / 10 || 0; db.textContent = (v > 0 ? "+" : "") + v.toFixed(1) + " dB"; };
    c.input_level.valueChangedEvent.addListener(say);
    say();
    if (mute) el.append(button(c.input_mute).el);
    const meterEl = make("input-meter");
    meterEl.title = "What comes in, after Input, left and right";
    el.append(meterEl);
    c.input_level.showPeak = meter(meterEl, 2);
    return { el };
  }

  // The output meter for the header's right, labelled OUTPUT, as Lab.input is on its left. hit([left, right]).
  function output({ width = 90 } = {}) {
    const el = make("output-strip", `<span>OUTPUT</span>`), meterEl = make("output-meter");
    meterEl.style.width = width + "px";
    meterEl.title = "What goes out, left and right";
    el.append(meterEl);
    return { el, hit: meter(meterEl, 2) };
  }

  // Where modulation has taken each control, in phase order, 0 to 1: what a plugin's live() sends as
  // "moved" (rumination::Targets' normalised values). The sketch does this by itself.
  function showMoved(c, values) {
    Object.values(c).filter(control => control.mod).forEach((control, k) => control.showMoved?.(values[k]));
  }

  // A recorded buffer on a canvas, oldest on the left, and the box over the part that loops (from Sloth
  // No More). t: { wave (peaks 0 to 1), begin and size (parts of the buffer), head, on (frozen) }.
  // A waveform with a loop box over it. With several loops on one waveform: draw it once, then each box with
  // bars: false and a colour of its own ("r, g, b").
  function waveBox(ctx, { x, y, w, h }, { wave, begin = 0, size = 1, head = 0, on = false, colour = "244, 184, 72", bars = true }) {
    if (bars) {
      const bar = w / wave.length;
      for (let i = 0; i < wave.length; i++) {
        const tall = Math.max(2, Math.min(1, wave[i] * 1.3) * h), inside = i / wave.length >= begin && i / wave.length <= begin + size;
        ctx.fillStyle = inside ? (on ? "rgba(242, 235, 217, 0.9)" : "rgba(242, 235, 217, 0.5)") : "rgba(242, 235, 217, 0.2)";
        ctx.fillRect(x + i * bar, y + (h - tall) / 2, Math.max(1, bar - 2), tall);
      }
    }
    const boxAt = x + begin * w, boxWide = Math.max(4, Math.min(size, 1 - begin) * w);
    ctx.fillStyle = `rgba(${colour}, ${on ? 0.24 : 0.10})`;
    ctx.fillRect(boxAt, y - 6, boxWide, h + 12);
    ctx.strokeStyle = `rgba(${colour}, ${on ? 1 : 0.5})`;
    ctx.lineWidth = 3;
    ctx.strokeRect(boxAt, y - 6, boxWide, h + 12);
    if (on) {
      ctx.fillStyle = bars ? "#ff8f5a" : `rgb(${colour})`;
      ctx.fillRect(x + head * w - 2, y, 4, h);
    }
  }

  // ---- What works just now ----
  // The rule for every panel: a control always shows whether it is working, waiting or doing nothing, and why. Give, by
  // control id, functions that say it in words, or "" when there is nothing to say:
  //   idle: it changes nothing just now. It stays bright, as it can be set ready, and its tooltip starts with the reason.
  //         Grey is only for what can't be used: dim-key.
  //   waits: it has been told, and does it later. It blinks until then.
  //   notes: it works, but not as a turn of it would suggest. Nothing shows until it is moved.
  // say(text) shows a control's words when it is moved, on the page or from a controller. Parts dimmed with dim-key take no
  // clicks, so a click on one says its data-why. Call the show() it returns when what the functions go by has changed.
  function working(c, { idle = {}, waits = {}, notes = {}, say = () => {} }) {
    const ids = [...new Set([...Object.keys(idle), ...Object.keys(waits), ...Object.keys(notes)])].filter(id => c[id]);
    const words = (set, id) => set[id]?.() || "";
    const parts = Object.fromEntries(ids.map(id => [id, [...document.querySelectorAll(`[data-param="${id}"]`)]
      .filter(el => !el.parentElement.closest(`[data-param="${id}"]`)).map(el => ({ el, title: el.title }))]));
    const was = {};
    const show = () => {
      for (const id of ids) {
        const waiting = words(waits, id), why = waiting ? "" : words(idle, id), now = waiting + "|" + why;
        if (was[id] === now) continue;
        was[id] = now;
        for (const { el, title } of parts[id]) {
          el.classList.toggle("idle-ctrl", !!why);
          el.classList.toggle("waits", !!waiting);
          el.title = why ? why + "\n\n" + title : title;
        }
      }
    };
    // Said a moment after it moves, if it is still so: something else (a loop just marked, a project opening) may have moved it.
    const later = {}, opened = performance.now();
    for (const id of ids) c[id].valueChangedEvent.addListener(() => {
      if (performance.now() - opened < 1500) return;
      clearTimeout(later[id]);
      later[id] = setTimeout(() => { const text = words(waits, id) || words(idle, id) || words(notes, id); if (text) say(text); }, 120);
    });
    document.addEventListener("pointerdown", e => {
      for (const el of document.querySelectorAll(".dim-key[data-why]")) {
        const r = el.getBoundingClientRect();
        if (e.clientX >= r.left && e.clientX < r.right && e.clientY >= r.top && e.clientY < r.bottom) return say(el.dataset.why);
      }
    }, { capture: true });
    show();
    return { show };
  }

  // What Division.h can count in, in its order: a control's labels, whose number goes to the sound as it is.
  const DIVISIONS = ["8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4 dot", "1/4", "1/8 dot", "1/4 trip", "1/8", "1/8 trip", "1/16", "1/16 trip", "1/32", "1/64", "1/128"];

  // ---- Free or In time: the standard for anything that can keep time with the song ----
  // One knob, a switch under it, and always what it is set to in words. Free, the knob is smooth, in ms or Hz. In time, the same
  // knob steps through note lengths. Each remembers where it was, and only the one in use hears its CC.

  const barBeats = [32, 16, 8, 4, 2, 1.5, 1, 0.75, 2 / 3, 0.5, 1 / 3, 0.25, 1 / 6, 0.125, 0.0625, 0.03125];   // in 4/4, as DIVISIONS
  const usual = { time: [4, 5, 6, 7, 8, 9, 10, 11], turns: [1, 2, 3, 4, 6, 9, 10, 11] };   // an echo's; an LFO's or a sweep's

  // Every length an LFO is offered, down to 1/128: lengths for one that is played, where a sweep (a chorus) stops at 1/16.
  const LFO_LENGTHS = [...usual.turns, 12, 13, 14, 15];

  // Its controls, for the list given to Lab.controls: <id>, the free one; <id>_note, the length; and <id>_sync, the switch.
  // unit "Hz" turns up to go quicker, anything else to last longer, in both. lengths and length (where it starts) are places
  // in DIVISIONS. only: "time" is for a part that can't be free: no <id>, and no switch. In SOUND, lab.every(c, id) is the
  // part's `every`: a place in DIVISIONS, or -1 when free.
  function timedControls({ id, name = "Time", unit = "ms", cc = null, syncCc = null, lengths = null, length = 6, inTime = false, only = null, help = "", ...free }) {
    const quicker = unit === "Hz", places = [...(lengths ?? usual[quicker || only ? "turns" : "time"])].sort((a, b) => quicker || only ? a - b : b - a);
    const note = { id: id + "_note", name, labels: places.map(k => DIVISIONS[k]), places, def: places.indexOf(length), cc, help: (help ? help + ". " : "") + "In time with the song, as a note length" };
    if (only === "time") return [note];
    return [{ id, name, unit, cc, help: (help ? help + ". " : "") + "Free: it takes no notice of the song's tempo", ...free }, note,
      { id: id + "_sync", name: name + " is", labels: ["Free", "In time"], def: inTime ? 1 : 0, cc: syncCc, help: `Free, ${name} is in ${unit}. In time, it is a note length and goes with the song's tempo` }];
  }

  // The part. bpm() is the song's tempo; call show() when that changes. most is the longest it can be, in seconds: a longer
  // length is halved until it fits, as EchoTime.h does, and the words say so. by is a control for its attenuverter, the same one either
  // way. words(state) says a free value another way, and make(state) gives another kind of knob, as { el }. beside puts
  // the switch at the knob's right, for a panel with no height to spare. knobs is the box both knobs share: give it to a grid as the
  // target, so it can be picked either way. along(seconds) is where that is on the note knob, 0 to 1. The rest is as Lab.knob's.
  function timed(c, id, { bpm = () => 120, most = Infinity, bar = 4, by = null, words = state => state.text(), make: another = null, beside = false, ...options } = {}) {
    const free = c[id], note = c[id + "_note"], sync = c[id + "_sync"], cc = note.cc;
    const el = make("timed" + (beside ? " timed-beside" : ""), `<div class="timed-knobs"></div><div class="timed-says" data-value></div>`), box = el.firstChild, says = el.lastChild;
    const one = state => another ? another(state) : by ? moved(state, by, { ...options, steady: true }) : knob(state, { ...options, steady: true });
    const parts = { free: free && one(free), note: one(note) };
    for (const part of [parts.free, parts.note]) if (part) { part.el.classList.add("timed-knob"); box.append(part.el); }
    if (sync) el.append(choice(sync).el);
    else el.append(make("timed-only", "In time only"));
    const inTime = () => !sync || sync.getScaledValue() === 1;
    const playing = () => {
      const asked = note.places[note.getScaledValue()];
      let beats = barBeats[asked] * (asked < 4 ? bar / 4 : 1);
      while (beats * 60 / bpm() > most * (1 + 1e-9)) beats /= 2;
      const at = barBeats.findIndex((b, k) => Math.abs(b * (k < 4 ? bar / 4 : 1) - beats) < 1e-6);
      return { asked, place: at < 0 ? asked : at, seconds: beats * 60 / bpm() };
    };
    const inWords = s => s >= 10 ? s.toFixed(0) + " s" : s >= 1 ? s.toFixed(1) + " s" : (s * 1000).toFixed(0) + " ms";
    const show = () => {
      const on = inTime(), now = playing();
      if (free) {
        parts.free.el.classList.toggle("timed-away", on);
        free.cc = on ? null : cc;
      }
      parts.note.el.classList.toggle("timed-away", !on);
      note.cc = on ? cc : null;
      write(says, on ? `${DIVISIONS[now.place]} = ${inWords(now.seconds)}` : words(free));
      says.title = on && now.place !== now.asked ? `${DIVISIONS[now.asked]} is over ${most} seconds at this tempo, so ${DIVISIONS[now.place]} plays` : "";
      says.classList.toggle("halved", on && now.place !== now.asked);
    };
    for (const s of [free, note, sync]) s?.valueChangedEvent.addListener(show);
    show();
    const length = k => barBeats[note.places[k]] * (note.places[k] < 4 ? bar / 4 : 1);
    const along = seconds => {
      const beats = seconds * bpm() / 60, last = note.places.length - 1, up = length(last) > length(0);
      let k = 1;
      while (k < last && (up ? length(k) < beats : length(k) > beats)) k++;
      return unit01((k - 1 + (beats - length(k - 1)) / (length(k) - length(k - 1))) / last);
    };
    return { el, show, inTime, playing, parts, along, knobs: box };
  }

  // ---- in and out: a lamp each side of a box's name ----
  // As bright as what is going through: amber for sound, blue for movement. In lit and Out dark, the box is keeping it; both dark,
  // nothing reaches it. A side the box hasn't got has no lamp, so they also say what kind of thing it is.

  const lamps = {};
  const carried = { sound: ["sound", "amber"], movement: ["movement", "blue"] };
  // The heading: into and out are "sound", "movement" or null. It goes where a section-label does. In SOUND, call
  // lab.signal(id, "in", input) and lab.signal(id, "out", output), or give it a number for a movement, once a block.
  // inline puts the words beside the lamps, for a panel with no height to spare. size is a lamp's.
  function signals(id, name, { into = null, out = null, inline = false, size = look.readable === "large" ? 26 : 14 } = {}) {
    const el = make("section-label signals" + (inline ? " signals-line" : ""), `<div class="signal"></div><span>${name}</span><div class="signal"></div>`), [left, right] = el.querySelectorAll(".signal");
    for (const [box, way, carries] of [[left, "in", into], [right, "out", out]]) {
      if (!carries) continue;
      const word = way === "in" ? "In" : "Out", lamp = make("signal-lamp " + carried[carries][1]), light = make("signal-light", `<div class="signal-glow"></div><div class="signal-glass"></div>`), glass = light.lastChild, brass = make("signal-brass");
      lamp.append(brass, light);
      box.append(lamp, make("", word, "span"));
      box.title = way === "in" ? `Lit by the ${carried[carries][0]} going into ${name}. Dark, nothing reaches it` : `Lit by the ${carried[carries][0]} coming out of ${name}. Dark, nothing does`;
      lamp.style.width = lamp.style.height = size + "px";
      picture(brass, "led", size, size);
      picture(glass, "led", size, size)(1);
      let was = -1;
      (lamps[`${id}_${way}`] ??= []).push(level => {
        const step = Math.round(unit01(level) * 16);
        if (step === was) return;
        was = step;
        inTurn(lamp, () => { light.style.opacity = Math.pow(step / 16, 0.6).toFixed(2); });
      });
      light.style.opacity = 0;
    }
    return { el, into: into ? left : null, out: out ? right : null };   // each side's lamp and its word
  }
  // { <id>_in: 0 to 1, <id>_out: 0 to 1 }. A sketch does this by itself; a plugin's page gives it the levels it is sent.
  function showSignals(levels) { for (const id in levels) lamps[id]?.forEach(show => show(levels[id])); }

  return { DIVISIONS, LFO_LENGTHS, timedControls, timed, signals, showSignals, eachFrame, write, working, look: parts => {
    Object.assign(look, parts);
    const root = document.documentElement.classList;
    root.toggle("lab-readable", !!look.readable);
    root.toggle("lab-large", look.readable === "large");
    root.toggle("lab-inline-headers", look.headers === "inline");
  }, ccSwitch, presets, check, control, controls, picture, inTurn, onlyNew, settled, still, key, knob, amount, plainKnob, fader, crossfader, slides, slider, fine, pill, button, fineButton, choice, capacitor, lorenz, reading, meter, fit, moved, movedFader, waveBox, resets, withMods, input, output, showMoved };
})();
