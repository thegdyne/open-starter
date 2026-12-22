// The slice deck's page (Hold Music's, for any instrument built the same way): its controls, the transport with Tempo
// and SYNC, and the Slices section with its selection, per-slice knobs and Vary. Load after lab.js. The behaviour is
// written out in the library README (The slice deck); the sound is sound/Deck.h.
//
//   const c = Lab.controls(Lab.withMods([...own, ...Lab.deck.controls()], { except: [...ownUnmodded, ...Lab.deck.unmodded] }));
//   const transport = Lab.deck.transport(c, document.getElementById("transport"));   // the tape-deck keys
//
// Free time (no beat: Size in seconds, Speed smooth) is the start. Tempo and SYNC come with { clock: true } given to
// both controls() and transport(); Hold Music v1 has neither.
//   const slices = Lab.deck.slices(c, document.getElementById("slices"));            // the Slices plate's inside
//
// With the clock, transport.host({ playing, bpm }) tells it the host's clock (the plugin's; a sketch has none), and
// transport.grid() is whether a beat counts (Tempo not at FREE); without it, grid() is always false. slices.locks are each slice's own settings; slices.count() how many.
//
// In a plugin, give both { sound: true }: the sound (the capsule) then keeps Rec, Play and Rev one at a time, turns Rec
// on after Eject and cuts the window on a count key, so they work the same from a controller with the window closed,
// and the page only shows them. Without it (a sketch) the page does them.
(() => {
  const Lab = window.Lab;
  const SLICES = [0, 2, 4, 8, 16], RETRIGS = [1, 2, 3, 4, 8];

  // Every control the deck's page and sound use, in panel order, then each slice's own settings, hidden.
  // The clock's two controls, only with { clock: true }: free time (no beat) is the start, and all Hold Music v1 has.
  const clockControls = () => [
    // The clock: SYNC says whose clock (the host's or Tempo's), Tempo what tempo, or FREE for none (the README: The slice deck)
    { id: "tempo",       name: "Tempo",  min: 55, max: 180, def: 120, unit: "", cc: 47,
      help: "The tempo the loop keeps, from 60 to 180 bpm. Fully anticlockwise, FREE: no beat grid, Size in seconds and Speed smooth. Greyed while SYNC follows the host, showing the host's tempo" },
    { id: "sync",        name: "Sync",   kind: "toggle", def: 1, cc: 98,
      help: "Whose clock. On (the start): the host's while it plays, lit; with nothing to follow (Logic stopped, the standalone) it blinks slowly and Tempo keeps time. Off: always Tempo, the host ignored" },
  ];
  // The CCs are the fixed set (UC4 setup 15, one plugin's two groups) in panel order: the slices' knobs on the second
  // group's encoders 41 to 46, their VARs on its faders 71 to 76, Cut into, Rev, Mute and All on its green buttons 101 to
  // 107, Unselect, Invert, Reset and Reset All on its encoder pushes 91 to 94; the transport on the first group's green
  // buttons 81 to 86. { cc: { id: number } } moves any of them.
  const controls = ({ clock = false, cc = {} } = {}) => withCcs(cc, [
    // Transport: Rec on its own; Stop, Play and Rev one at a time (Stop is lit while neither plays)
    { id: "rec",         name: "Rec",       kind: "toggle", def: 1, cc: 81,
      help: "Records what comes in, always keeping the last 10 minutes. Press again, or Play, to stop recording and play what was recorded; Stop to stop recording and hold it" },
    { id: "stop",        name: "Stop",      kind: "trigger", cc: 82, help: "Stops recording or playing. What was recorded is kept" },
    { id: "play",        name: "Play",      kind: "toggle", def: 0, cc: 83,
      help: "Plays the window forwards, from its start. Pressed while recording, stops recording first" },
    { id: "rev",         name: "Rev",       kind: "toggle", def: 0, cc: 84,
      help: "Plays the window backwards, from its end, at the pitch it was recorded. Pressed while recording, stops recording first" },
    { id: "rtz",         name: "RTZ",       kind: "trigger", cc: 85, help: "Return to zero: back to the start of the window (its end, playing backwards)" },
    { id: "eject",       name: "Eject",     kind: "trigger", cc: 86, help: "Empties the buffer and starts recording again, from nothing" },

    // Slices: how many (the count keys), which is selected (the slice keys, or All), and which are muted (Mute, then
    // slice keys). slices_1 and off_1 are what the count keys and Mute set; they aren't on the panel.
    { id: "slices_1",    name: "Slices", labels: ["None", "2", "4", "8", "16"], def: 0, help: "How many equal slices the window is cut into. Set by the count keys" },
    { id: "off_1",       name: "Off slices", min: 0, max: 65535, def: 0, help: "Which slices are muted, one bit each. Set by Mute" },
    { id: "count_2",     name: "2",  kind: "trigger", cc: 101, help: "Cuts the window into 2 slices. Pressed again, no slices" },
    { id: "count_4",     name: "4",  kind: "trigger", cc: 102, help: "Cuts the window into 4 slices. Pressed again, no slices" },
    { id: "count_8",     name: "8",  kind: "trigger", cc: 103, help: "Cuts the window into 8 slices. Pressed again, no slices" },
    { id: "count_16",    name: "16", kind: "trigger", cc: 104, help: "Cuts the window into 16 slices. Pressed again, no slices" },
    { id: "mute",        name: "Mute", kind: "trigger", cc: 106,
      help: "Mutes or unmutes the selected slice (with All, every slice). Held, from a controller, slice keys pressed mute or unmute those" },
    { id: "all",         name: "All",  kind: "trigger", cc: 107, help: "Lit: the Slice knobs change every slice at once. Pressed again, back to the slice you had selected" },
    { id: "selected",    name: "Selected", min: -2, max: 15, def: -1 },

    // The selected slice's own settings (its parameter locks), or every slice's with All
    { id: "lock_chance", name: "Chance", min: 0, max: 1, def: 1, unit: "%", cc: 41,
      help: "How likely this slice is to play, each time round. 100% always" },
    { id: "lock_pitch",  name: "Pitch",  min: -24, max: 24, def: 0, unit: "st", cc: 42, help: "This slice higher or lower, on top of the window's Pitch" },
    { id: "lock_level",  name: "Level",  min: 0, max: 1, def: 1, unit: "%", cc: 45, help: "How loud this slice is" },
    { id: "lock_retrig", name: "Retrig", labels: ["1", "2", "3", "4", "8"], def: 0, cc: 43,
      help: "Repeats the start of this slice: 2 plays its first half twice, 4 its first quarter four times" },
    { id: "lock_rev",    name: "Rev",    kind: "toggle", def: 0, cc: 105, help: "Plays this slice backwards, inside the loop" },
    { id: "lock_send",   name: "FX Send",   min: 0, max: 1, def: 0, unit: "%", cc: 46,
      help: "How much more of this slice goes to the Space, on top of the window's FX Send" },
    // Vary: the small knob beside each Slice knob, a random amount rolled each time round (see VARY below).
    { id: "lock_vpitch",  name: "Pitch Vary",  min: 0, max: 12, def: 0, skew: 0.35, cc: 71,
      help: "Each time round, this slice's pitch moves by a random amount up to this, mostly small. Below 1, a detune in cents; from 1, whole semitones" },
    { id: "lock_vlevel",  name: "Level Vary",  min: 0, max: 1, def: 0, cc: 74, help: "Each time round, this slice plays up to this much quieter, mostly a little" },
    { id: "lock_vretrig", name: "Retrig Vary", min: 0, max: 1, def: 0, cc: 72, help: "How often, round to round, this slice repeats more than its Retrig" },
    { id: "lock_vnudge",  name: "Nudge Vary",  min: 0, max: 0.25, def: 0, skew: 0.5, cc: 73, help: "Each time round, this slice comes early or late by up to this much of a slice, mostly a little" },
    { id: "lock_vsend",   name: "Send Vary",   min: 0, max: 1, def: 0, cc: 75, help: "Each time round, up to this much more of this slice goes to the Space" },
    { id: "lock_vrev",    name: "Rev Vary",    min: 0, max: 1, def: 0, cc: 76, help: "How often, round to round, this slice plays the other way" },
    { id: "lock_nudge",  name: "Nudge",  min: -0.5, max: 0.5, def: 0, unit: "", cc: 44,
      help: "Micro-timing: this slice starts earlier or later, up to half a slice. Shift with the arrow keys nudges finely, Alt coarsely" },

    { id: "slice_clear", name: "Unselect", kind: "trigger", cc: 91, help: "Unselects every slice: the knobs change nothing until you pick one. Esc on the keyboard too" },
    { id: "slice_invert", name: "Invert", kind: "trigger", cc: 92, help: "Selects every slice that isn't selected, and unselects those that are. I on the keyboard too" },
    { id: "lock_reset",  name: "Reset Slice", kind: "trigger", cc: 93, help: "Puts the selected slices back to plain (with All, every slice), in this count only. Modulation and the window are left alone" },
    { id: "lock_reset_all", name: "Clear", kind: "trigger", cc: 94, help: "Clears this count's setup: every slice back to plain and unmuted. The other counts keep theirs; modulation and the window are left alone" },
    ...(clock ? clockControls() : []),
    // Each slice's own settings, for the sound (hidden; set from slices.locks)
    ...Array.from({ length: 16 }, (_, k) => [
      { id: `lock_${k}_chance`, name: "Chance", min: 0, max: 1, def: 1, kind: "hidden" },
      { id: `lock_${k}_pitch`, name: "Pitch", min: -24, max: 24, def: 0, kind: "hidden" },
      { id: `lock_${k}_level`, name: "Level", min: 0, max: 1, def: 1, kind: "hidden" },
      { id: `lock_${k}_rev`, name: "Rev", min: 0, max: 1, def: 0, kind: "hidden" },
      { id: `lock_${k}_retrig`, name: "Retrig", min: 1, max: 8, def: 1, kind: "hidden" },
      { id: `lock_${k}_nudge`, name: "Nudge", min: -0.5, max: 0.5, def: 0, kind: "hidden" },
      { id: `lock_${k}_send`, name: "Send", min: 0, max: 1, def: 0, kind: "hidden" },
      ...["vpitch", "vlevel", "vretrig", "vnudge", "vsend", "vrev"].map(v => ({ id: `lock_${k}_${v}`, name: v, min: 0, max: v === "vpitch" ? 12 : v === "vnudge" ? 0.25 : 1, def: 0, kind: "hidden" }))]).flat()
  ]);
  const withCcs = (cc, list) => list.map(d => (d.id in cc ? { ...d, cc: cc[d.id] } : d));
  // The deck's controls with no attenuverter (Lab.withMods except).
  const unmodded = ["edge", "off_1", "slices_1", "selected", "lock_chance", "lock_pitch", "lock_level", "lock_nudge", "lock_send", "tempo",
    "lock_vpitch", "lock_vlevel", "lock_vretrig", "lock_vnudge", "lock_vsend", "lock_vrev"];

  const put = (into, part) => { into.appendChild(part.el); return part; };
  const press = state => { state.setNormalisedValue(1); state.setNormalisedValue(0); };

  // ---- The transport, as a tape deck's, with Tempo and SYNC ----
  function transport(c, into, { width = 128, clock: withClock = false, sound = false } = {}) {
    // Rec, Play, Rev and Stop are one at a time, and Stop is lit while none of the others is. Rec pressed again stops
    // recording and plays (Play); Stop stops whatever is going on. Eject records again.
    const stopped = () => !c.rec.isOn() && !c.play.isOn() && !c.rev.isOn();
    const stopKey = Lab.key(c.stop, { symbol: "stop", lit: stopped, width });
    let moving = false;   // while one key turns the others off, so Rec going off that way doesn't start Play
    const only = keep => {
      moving = true;
      for (const id of ["rec", "play", "rev"]) if (id !== keep) c[id].setNormalisedValue(0);
      moving = false;
      stopKey.show();
    };
    if (sound) {
      for (const id of ["rec", "play", "rev"]) c[id].valueChangedEvent.addListener(() => stopKey.show());
    } else {
      c.stop.valueChangedEvent.addListener(() => { if (c.stop.isOn()) only(null); });
      c.rec.valueChangedEvent.addListener(() => {
        if (c.rec.isOn()) only("rec");
        else if (!moving) c.play.setNormalisedValue(1);
        stopKey.show();
      });
      c.play.valueChangedEvent.addListener(() => { if (c.play.isOn()) only("play"); stopKey.show(); });
      c.rev.valueChangedEvent.addListener(() => { if (c.rev.isOn()) only("rev"); stopKey.show(); });
      c.eject.valueChangedEvent.addListener(() => { if (c.eject.isOn()) c.rec.setNormalisedValue(1); });
    }
    put(into, Lab.key(c.rec, { symbol: "rec", width }));
    put(into, stopKey);
    put(into, Lab.key(c.play, { symbol: "play", width }));
    put(into, Lab.key(c.rev, { symbol: "rev", width }));
    put(into, Lab.key(c.rtz, { symbol: "rtz", width }));
    put(into, Lab.key(c.eject, { symbol: "eject", width }));

    // Tempo and SYNC, only with { clock: true }: SYNC says whose clock, Tempo what tempo, or FREE (fully anticlockwise)
    // for none. SYNC is lit while it follows the host, blinks slowly while it is on with nothing to follow, and is dark
    // when off; Tempo is greyed while the host's tempo counts, and shows it. Without them there is no beat: free time.
    const clock = { playing: false, bpm: 0 };
    let grid = () => false, following = () => false, tempoLive = () => {}, tempoKnob = null, syncKey = null;
    if (withClock) {
      tempoKnob = put(into, Lab.knob(c.tempo, { colour: "var(--cyan)" }));
      tempoKnob.el.style.cssText += "align-self: center; margin: 0 36px;";
      grid = () => c.tempo.getScaledValue() >= 59.5;
      following = () => c.sync.isOn() && clock.playing && grid();
      let blink = false;
      syncKey = put(into, Lab.key(c.sync, { symbol: "sync", width, lit: () => c.sync.isOn() && (following() || blink) }));
      setInterval(() => { blink = !blink; syncKey.show(); }, 600);
      c.tempo.text = () => following() ? Math.round(clock.bpm) + " host" : grid() ? Math.round(c.tempo.getScaledValue()) + " bpm" : "FREE";
      tempoLive = () => { tempoKnob.el.style.opacity = following() ? "0.35" : ""; syncKey.show(); };
      c.sync.valueChangedEvent.addListener(tempoLive);
      tempoLive();
    }

    // Space plays or stops; R records.
    window.addEventListener("keydown", e => {
      if (e.target.closest?.("input, textarea, select")) return;
      if (e.key === " ") {
        if (c.play.isOn() || c.rev.isOn()) c.stop.setNormalisedValue(1), setTimeout(() => c.stop.setNormalisedValue(0), 60);
        else c.play.setNormalisedValue(1);
      } else if (e.key === "r" || e.key === "R") {
        c.rec.setNormalisedValue(c.rec.isOn() ? 0 : 1);
      } else return;
      e.preventDefault();
    });

    return {
      grid, following, stopKey, syncKey, tempoKnob,
      host({ playing = false, bpm = 0 } = {}) { clock.playing = playing; clock.bpm = bpm; tempoLive(); }
    };
  }

  // ---- Slices, as an Octatrack's: count keys, sixteen slice keys, Mute and All, and the selected slices' own settings ----
  // Built inside `into` (the Slices plate). Each slice's settings live in `locks` and go to the sound as hidden controls
  // (lock_<k>_<what>), so the plugin keeps them with its parameters.
  function slices(c, into, { title = "Slices", sound = false } = {}) {
    into.insertAdjacentHTML("beforeend", `
      <div class="section-label fixed-buttons"><span>${title} <span class="deck-slice-title" style="color: #ffac45; margin-left: 10px;"></span></span></div>
      <div class="transport bare-key deck-slice-keys" style="padding-top: 14px;"></div>
      <div style="display: flex; align-items: center; justify-content: space-between; gap: 4px; padding: 18px 0 6px;">
        <div class="count-block" title="Cuts the window into this many slices; the slice controls work once it is cut. The lit one again: no slices">
          <div class="count-label">Cut into</div>
          <div class="count-grid bare-key deck-counts"></div>
        </div>
        <div class="controls deck-locks" style="flex: 1; flex-wrap: nowrap; gap: 10px; justify-content: space-between; min-width: 0;"></div>
        <div class="transport deck-modes"></div>
      </div>`);
    const $ = name => into.querySelector(".deck-" + name);
    const header = into.querySelector(".section-label"), titleEl = $("slice-title"), keysEl = $("slice-keys");
    const countsEl = $("counts"), lockRow = $("locks"), modes = $("modes");

    let clearPart = null;   // the Clear button, named for the count
    const sliceCount = () => SLICES[Math.round(c.slices_1.getScaledValue())] || 0;
    const offBits = () => Math.round(c.off_1.getScaledValue());
    const selected = () => Math.round(c.selected.getScaledValue());
    // More than one slice can be edited at once: Shift with a slice key, or, from a controller, a slice key held while
    // others are pressed, adds or takes away slices. The knobs then set the one you turn on every slice chosen.
    let chosen = 0, shiftHeld = false;
    window.addEventListener("keydown", e => { if (e.key === "Shift") shiftHeld = true; });
    window.addEventListener("keyup", e => { if (e.key === "Shift") shiftHeld = false; });
    window.addEventListener("blur", () => { shiftHeld = false; });
    const editing = () => {
      const n = sliceCount(), k = selected();
      if (k === -2 || sliceCount() === 0) return [];
      if (k < 0) return [...Array(16).keys()];
      return [...Array(n).keys()].filter(j => j === k || ((chosen >> j) & 1));
    };
    const isChosen = k => selected() >= 0 && editing().includes(k);
    function pick(k) { chosen = 0; c.selected.setScaledValue(k); showEditing(); }
    function addOrTake(k) {
      const k0 = selected();
      if (k0 < 0) return pick(k);
      const now = (chosen | (1 << k0)) ^ (1 << k);
      if (!now) return pick(k);
      chosen = now;
      if ((now >> k) & 1) c.selected.setScaledValue(k);
      else if (k === k0) c.selected.setScaledValue(Math.max(0, 31 - Math.clz32(now)));
      showEditing();
    }
    // Vary: which Slice knob each small knob sits by, what it is in a lock, and how it reads.
    const VARY = [
      { id: "lock_vpitch", by: "lock_pitch", what: "pitchVary", hidden: "vpitch", text: v => v < 0.995 ? "±" + Math.round(v * 100) + "c" : "±" + Math.round(v) + "st" },
      { id: "lock_vlevel", by: "lock_level", what: "levelVary", hidden: "vlevel", text: v => "-" + Math.round(v * 100) + "%" },
      { id: "lock_vretrig", by: "lock_retrig", what: "retrigVary", hidden: "vretrig", text: v => Math.round(v * 100) + "%" },
      { id: "lock_vnudge", by: "lock_nudge", what: "nudgeVary", hidden: "vnudge", text: v => "±" + Math.round(v * 100) + "%" },
      { id: "lock_vsend", by: "lock_send", what: "sendVary", hidden: "vsend", text: v => "+" + Math.round(v * 100) + "%" },
      { id: "lock_vrev", by: "lock_rev", what: "reverseVary", hidden: "vrev", text: v => Math.round(v * 100) + "%" }];
    const plain = () => ({ chance: 1, semitones: 0, level: 1, reverse: false, retrig: 1, nudge: 0, send: 0,
      pitchVary: 0, levelVary: 0, retrigVary: 0, nudgeVary: 0, sendVary: 0, reverseVary: 0 });
    // Each slice's settings, from the hidden controls, so a plugin's saved project comes back as it was.
    const fromHidden = k => {
      const s = { chance: c[`lock_${k}_chance`].getScaledValue(), semitones: c[`lock_${k}_pitch`].getScaledValue(),
        level: c[`lock_${k}_level`].getScaledValue(), reverse: c[`lock_${k}_rev`].getScaledValue() >= 0.5,
        retrig: Math.round(c[`lock_${k}_retrig`].getScaledValue()), nudge: c[`lock_${k}_nudge`].getScaledValue(),
        send: c[`lock_${k}_send`].getScaledValue() };
      for (const v of VARY) s[v.what] = c[`lock_${k}_${v.hidden}`].getScaledValue();
      return s;
    };
    const locks = Array.from({ length: 16 }, (_, k) => fromHidden(k));
    // Each follows its hidden controls when something else moves them: a saved project arriving, or the sound.
    let sending = false;
    const LOCK_PARTS = ["chance", "pitch", "level", "rev", "retrig", "nudge", "send", ...VARY.map(v => v.hidden)];
    for (let k = 0; k < 16; k++)
      for (const part of LOCK_PARTS)
        c[`lock_${k}_${part}`].valueChangedEvent.addListener(() => { if (!sending) Object.assign(locks[k], fromHidden(k)); });
    const sendLock = k => {
      sending = true;
      const s = locks[k];
      c[`lock_${k}_chance`].setScaledValue(s.chance); c[`lock_${k}_pitch`].setScaledValue(s.semitones);
      c[`lock_${k}_level`].setScaledValue(s.level); c[`lock_${k}_rev`].setScaledValue(s.reverse ? 1 : 0);
      c[`lock_${k}_retrig`].setScaledValue(s.retrig); c[`lock_${k}_nudge`].setScaledValue(s.nudge);
      c[`lock_${k}_send`].setScaledValue(s.send);
      for (const v of VARY) c[`lock_${k}_${v.hidden}`].setScaledValue(s[v.what]);
      sending = false;
    };
    // The count keys: the one in use lit. A new count starts with every slice plain, unmuted, and none selected.
    const countKeys = [2, 4, 8, 16].map((n, i) => {
      const key = Lab.key(c["count_" + n], { symbol: "n" + n, width: 70, frame: () => (sliceCount() === n ? 1 : 0) });
      c["count_" + n].valueChangedEvent.addListener(() => {
        if (!c["count_" + n].isOn() || sound) return;
        c.slices_1.setScaledValue(sliceCount() === n ? 0 : i + 1);
      });
      return put(countsEl, key);
    });
    c.slices_1.valueChangedEvent.addListener(() => {
      if (!sound) {
        c.off_1.setScaledValue(0);
        locks.forEach((s, k) => { Object.assign(s, plain()); sendLock(k); });
      }
      chosen = 0;
      c.selected.setScaledValue(sliceCount() > 0 ? -2 : -1);
      countKeys.forEach(key => key.show());
      showSlices();
    });
    // The slice keys: selected lit amber, muted with a red lamp. Past the count, dim.
    const sliceControls = Array.from({ length: 16 }, (_, k) => Lab.control({ id: "slice_" + k, name: String(k + 1), kind: "trigger",
      help: "Selects this slice, so the Slice knobs change it. With Shift, or another slice key held, adds it or takes it away, so the knobs change all of them. With Mute held, mutes or unmutes it" }));
    let mutedWhileHeld = false;
    function pressSlice(k) {
      if (k >= sliceCount()) return;
      if (c.mute.isOn()) { mutedWhileHeld = true; c.off_1.setScaledValue(offBits() ^ (1 << k)); return; }
      const held = sliceControls.some((s, j) => j !== k && j < sliceCount() && s.isOn());
      if (shiftHeld || held) addOrTake(k);
      else pick(k);
    }
    const sliceKeys = sliceControls.map((state, k) => {
      const key = Lab.key(state, { symbol: "n" + (k + 1), width: 86,
        frame: () => (isChosen(k) ? 1 : 0) + ((offBits() >> k) & 1 ? 2 : 0) });
      state.valueChangedEvent.addListener(() => { if (state.isOn()) pressSlice(k); });
      return put(keysEl, key);
    });
    // Mute: the selected slices' mute, lit while they are muted. Pressed, it mutes or unmutes them (with All, mutes every
    // slice, or unmutes them all if any is muted). Held, slice keys pressed mute or unmute those instead, Octatrack style.
    const muteLit = () => { const k = selected(); if (k === -2) return false; return k >= 0 ? editing().every(j => (offBits() >> j) & 1) : offBits() !== 0; };
    c.mute.valueChangedEvent.addListener(() => {
      if (c.mute.isOn()) { mutedWhileHeld = false; return; }
      if (mutedWhileHeld) return;
      const k = selected(), n = sliceCount();
      if (n === 0 || k === -2) return;
      if (k >= 0) {
        const mask = editing().reduce((m, j) => m | (1 << j), 0);
        c.off_1.setScaledValue(muteLit() ? offBits() & ~mask : offBits() | mask);
      } else c.off_1.setScaledValue(offBits() ? 0 : (1 << n) - 1);
    });
    // All: lit while the Slice knobs change every slice. Pressed again, back to the slice that was selected.
    const allKey = Lab.key(c.all, { symbol: "all", width: 72, lit: () => selected() === -1 && sliceCount() > 0 });
    let lastSlice = 0;
    c.selected.valueChangedEvent.addListener(() => { if (selected() >= 0) lastSlice = selected(); });
    c.all.valueChangedEvent.addListener(() => {
      if (!c.all.isOn() || sliceCount() === 0) return;
      chosen = 0;
      c.selected.setScaledValue(selected() === -1 ? Math.min(lastSlice, sliceCount() - 1) : -1);
      showEditing();
    });
    const muteKey = put(modes, Lab.key(c.mute, { symbol: "mute", width: 72, lit: muteLit }));
    put(modes, allKey);
    function showSlices() {
      const n = sliceCount();
      clearPart?.text(n ? "Clear " + n : "Clear");
      sliceKeys.forEach((key, k) => { key.show(); key.el.classList.toggle("dim-key", k >= n); });
      // Until the window is cut into slices, the slice controls have nothing to work on: dim, with a hint.
      for (const el of [lockRow, modes]) el.classList.toggle("dim-key", n === 0);
      allKey.show();
      muteKey.show();
    }
    c.off_1.valueChangedEvent.addListener(showSlices);

    // The Slice knobs, in the order the sound goes through them: whether it plays, what it plays, how and when, then
    // how loud and where. Each with its Vary (VAR) beside it; Rev's beside its key.
    const lockParts = {};
    for (const id of ["lock_chance", "lock_pitch", "lock_retrig", "lock_nudge", "lock_level", "lock_send"])
      lockParts[id] = put(lockRow, Lab.knob(c[id], { colour: "var(--amber)" }));
    c.lock_nudge.text = () => { const n = Math.round(c.lock_nudge.getScaledValue() * 100); return n === 0 ? "on time" : (n > 0 ? "late " : "early ") + Math.abs(n) + "%"; };
    c.lock_pitch.text = () => { const n = Math.round(c.lock_pitch.getScaledValue()); return (n > 0 ? "+" : "") + n + " st"; };
    c.lock_send.text = () => Math.round(c.lock_send.getScaledValue() * 100) + "%";
    const revKey = put(lockRow, Lab.key(c.lock_rev, { symbol: "rev", width: 72 }));
    for (const v of VARY) {
      const small = Lab.amount(c[v.id], { word: "VAR", rest: 0, text: () => v.text(c[v.id].getScaledValue()) });
      if (v.by === "lock_rev") { small.el.style.alignSelf = "center"; revKey.el.after(small.el); }
      else lockParts[v.by].el.appendChild(small.el);
    }
    const headerButtons = Lab.resets(c, [{ id: "slice_clear", knobs: [] }, { id: "slice_invert", knobs: [] }, { id: "lock_reset", knobs: [] }, { id: "lock_reset_all", knobs: [] }]);
    header.appendChild(headerButtons.el);
    // Clear says which count it clears.
    clearPart = headerButtons.parts[3];
    // Unselect: nothing selected, so the knobs change nothing until a slice is picked.
    const unselect = () => { if (sliceCount() > 0) { chosen = 0; c.selected.setScaledValue(-2); showEditing(); } };
    // Invert: the slices not selected become the selection (from All, nothing; from nothing, all of them, one by one).
    const invert = () => {
      const n = sliceCount();
      if (n === 0) return;
      const full = (1 << n) - 1, now = editing().reduce((m, j) => m | (1 << j), 0) & full, next = full & ~now;
      if (!next) return unselect();
      chosen = next;
      c.selected.setScaledValue(31 - Math.clz32(next & -next));
      showEditing();
    };
    c.slice_clear.valueChangedEvent.addListener(() => { if (c.slice_clear.isOn()) unselect(); });
    c.slice_invert.valueChangedEvent.addListener(() => { if (c.slice_invert.isOn()) invert(); });
    let loading = false;
    const fromKnobs = () => ({ chance: c.lock_chance.getScaledValue(), semitones: Math.round(c.lock_pitch.getScaledValue()),
      level: c.lock_level.getScaledValue(), reverse: c.lock_rev.isOn(), retrig: RETRIGS[Math.round(c.lock_retrig.getScaledValue())],
      nudge: Math.round(c.lock_nudge.getScaledValue() * 64) / 64, send: c.lock_send.getScaledValue() });
    const toKnobs = s => {
      loading = true;
      c.lock_chance.setScaledValue(s.chance); c.lock_pitch.setScaledValue(s.semitones); c.lock_level.setScaledValue(s.level);
      c.lock_rev.setNormalisedValue(s.reverse ? 1 : 0); c.lock_retrig.setScaledValue(Math.max(0, RETRIGS.indexOf(s.retrig)));
      c.lock_nudge.setScaledValue(s.nudge); c.lock_send.setScaledValue(s.send);
      for (const v of VARY) c[v.id].setScaledValue(s[v.what]);
      loading = false;
    };
    for (const v of VARY)
      c[v.id].valueChangedEvent.addListener(() => {
        if (loading) return;
        const value = c[v.id].getScaledValue();
        for (const j of editing()) { locks[j][v.what] = value; sendLock(j); }
      });
    for (const [id, what] of [["lock_chance", "chance"], ["lock_pitch", "semitones"], ["lock_level", "level"], ["lock_rev", "reverse"], ["lock_retrig", "retrig"], ["lock_nudge", "nudge"], ["lock_send", "send"]])
      c[id].valueChangedEvent.addListener(() => {
        if (loading) return;
        const value = fromKnobs()[what];
        for (const j of editing()) { locks[j][what] = value; sendLock(j); }
      });
    function showEditing() {
      const k = selected(), set = editing();
      titleEl.textContent = sliceCount() === 0 ? "Press 2, 4, 8 or 16 to cut the window into slices" : k === -2 ? "Nothing selected: pick a slice" : k < 0 ? "Editing: All"
        : set.length > 1 ? "Editing: Slices " + set.map(j => j + 1).join(", ") : "Editing: Slice " + (k + 1);
      if (k >= 0) toKnobs(locks[k]);
      showSlices();
    }
    c.selected.valueChangedEvent.addListener(showEditing);
    showEditing();
    c.lock_reset.valueChangedEvent.addListener(() => {
      if (!c.lock_reset.isOn()) return;
      for (const j of editing()) { Object.assign(locks[j], plain()); sendLock(j); }
      toKnobs(plain());
    });
    c.lock_reset_all.valueChangedEvent.addListener(() => {
      if (!c.lock_reset_all.isOn()) return;
      locks.forEach((s, j) => { Object.assign(s, plain()); sendLock(j); });
      c.off_1.setScaledValue(0);
      toKnobs(plain());
    });
    showSlices();

    // The keyboard, as the panel's hardware: arrows pick slices; Shift (fine) or Alt (coarse) with them nudges the
    // selected slice; M mutes it; 0 puts its Nudge back; Esc unselects; I inverts.
    window.addEventListener("keydown", e => {
      if (e.target.closest?.("input, textarea, select")) return;
      const n = sliceCount(), k = selected();
      const nudgeBy = by => {
        if (k < 0) return;
        const now = Math.max(-0.5, Math.min(0.5, Math.round((locks[k].nudge + by) * 64) / 64));
        c.lock_nudge.setScaledValue(now);
      };
      if (e.key === "ArrowLeft" || e.key === "ArrowRight") {
        const way = e.key === "ArrowRight" ? 1 : -1;
        if (e.shiftKey) nudgeBy(way / 64);
        else if (e.altKey) nudgeBy(way / 16);
        else if (n > 0) pick(k < 0 ? (way > 0 ? 0 : n - 1) : (k + way + n) % n);
      } else if (e.key === "m" || e.key === "M") {
        if (k >= 0) press(c.mute);
      } else if (e.key === "Escape") {
        unselect();
      } else if (e.key === "i" || e.key === "I") {
        invert();
      } else if (e.key === "0") {
        if (k >= 0) c.lock_nudge.setScaledValue(0);
      } else return;
      e.preventDefault();
    });

    return { locks, sliceControls, sliceKeys, count: sliceCount, offBits, selected, editing, pick, addOrTake, unselect, invert, plain };
  }

  Lab.deck = { controls, unmodded, transport, slices, SLICES, RETRIGS };
})();
