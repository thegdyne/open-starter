// The patchable modulation grid's page, from Sine of Our Times: any column follows any source, any row moves any control.
// Press a row's name, then click the control it should move. Press a column's name, then click the display it should
// follow. The same button, Escape or a click elsewhere backs out. From a controller: push the row's encoder, then move the
// control (the move that picks it doesn't also move it); a column's encoder steps through the sources.
// Load after vintage.js, with patch-grid.css. The sound is sound/PatchGrid.h.
//
//   const spec = {
//     // Both lists in the order of the sound's Source and Target.
//     sources: [{ id: "drift", section: "Drift", what: "wander", help: "Slow chaos: it never repeats" },
//               { id: "loud", section: "Input", what: "level", help: "How loud the input is", input: true }],
//     targets: [{ id: "pitch", section: "Tones" }, { id: "strike", section: "Tube", hits: true }],
//     columns: ["drift", "loud"], rows: ["pitch", "strike"],                        // what each starts on
//     example: [[0.5, 0], [0, 0.4]],                                                // a row of knobs for each column
//     coupling: "coupling"                                                          // its control's id, or leave it out
//   };
//   const c = Lab.controls([...own, ...Vintage.patchGrid.controls(spec)]);
//   const grid = Vintage.patchGrid(c, document.getElementById("web"), { ...spec, surface: { Tones: "#d0ae6c" }, pick, say });
//   grid.target("pitch", dial.el, dial.moved);      // once for every target: a Vintage.dial made with moves: true, a
//                                                   // Lab.fader (its ghost), or your own: v => ..., and what is to glow
//                                                   // moved (null) is "nothing moves this": draw no mark. A number is where it has been moved to
//   document.getElementById("webHead").append(grid.resets.el);
//   grid.ready();                                   // when every target has been given
//   grid.show({ turned, places, silent });          // about 30 times a second: from the sound's sending() and place()
//
// A source with input: true needs something coming in: its column says so while silent. loop: true is a pattern, read from a
// different place by each column on it. A target with hits: true is hit, not turned.
//
// To send sound through it as well (sound/MatrixMixer.h), put carries: "sound" on the sources that are sounds and on the
// targets that are a sound's way in. Where two of those cross, the knob passes sound; everywhere else it moves the control.
// Orange lines carry sound and blue ones movement. A knob that changes from one to the other goes back to 0. Give each
// source's own pane data-source with its id, and let pick find that, so a column is patched by clicking the pane.
//
// surface: a colour for each section, the one its pane has. pick (event): the id of the source whose display was clicked,
// or null. display: the element the displays are on, so a click there while patching doesn't also work it. say (text): puts
// a line on the screen. changed(): called when the patching changes, for a screen drawn only when needed.
// also: more controls for Reset to put back, such as Vintage.smallKnobs.ids. direct (id): whether something else moves a target as well (a
// small knob), so it shows where it has got to; call grid.refresh() when that changes. grid.reaches (source id) is the elements that source
// is patched to: its columns' names, and the controls they move.
//
// A small knob on each of the grid's own knobs, so a mover opens and closes a send (PatchGrid.h, Settings::sendDirect): give
// Vintage.smallKnobs moved: [...targets, ...Vintage.patchGrid.sends(spec)], name them with grid.joins (id), put them on with
// small.onGrid (grid.el, { cell }). To light a knob's ring to where its send is now, grid.send (id, moved) for each, as target() has it, and
// give show() the sound's sends as well, in the order of patchGrid.sends. A knob whose job changes lets go of it here.
//
// grid.asking() is what it is waiting for, to show on the screen, and grid.idle is for Lab.working's idle.
//
// In a plugin, give { sound: true }: the capsule then steps the columns' sources (params/PatchButtons.h), as well as doing
// Reset and Example, so all three work with the window closed. The page does Reset and Example too, so a click works while
// the host isn't playing. A row's patch button needs the window: it waits for a control to be moved.
(() => {
  const Vintage = window.Vintage;
  const send = (col, row) => `col${col + 1}_row${row + 1}`, sourceOf = col => `col${col + 1}_source`, targetOf = row => `row${row + 1}_target`;
  const nextOf = col => `col${col + 1}_patch`, patchOf = row => `row${row + 1}_patch`;
  // Every knob in the grid, a column at a time, as the sound has them.
  const sendsOf = ({ columns, rows }) => columns.flatMap((_, col) => rows.map((_, row) => send(col, row)));
  const indexIn = (list, id) => {
    const at = list.findIndex(one => one.id === id);
    if (at < 0) throw new Error(`patchGrid: ${id} isn't in its list`);
    return at;
  };

  // Its controls: the knobs, what each column follows and each row moves, the buttons that patch them, Reset and Example.
  // The CCs are the fixed set's: encoder pushes 91 on for the rows and 111 on for the columns, and green 104 and 105.
  // { cc: { id: number } } moves any of them, and gives the knobs theirs, as they have none otherwise.
  // { starts: { id: 0 to 1 } } is for a knob that doesn't start at 0.
  const controls = ({ sources, targets, columns, rows, example, cc = {}, starts = {} }) => [
    ...columns.flatMap((_, col) => rows.map((_, row) => ({ id: send(col, row), name: `Column ${col + 1} to row ${row + 1}`, min: 0, max: 1, def: 0, unit: "%" }))),
    ...columns.map((id, col) => ({ id: sourceOf(col), name: `Column ${col + 1}`, labels: sources.map(s => s.id), def: indexIn(sources, id) })),
    ...columns.map((_, col) => ({ id: nextOf(col), name: `Column ${col + 1}`, kind: "trigger", cc: 111 + col })),
    ...rows.map((id, row) => ({ id: targetOf(row), name: `Row ${row + 1}`, labels: targets.map(t => t.id), def: indexIn(targets, id) })),
    ...rows.map((_, row) => ({ id: patchOf(row), name: `Row ${row + 1}`, kind: "trigger", cc: 91 + row })),
    { id: "web_reset", name: "Reset", kind: "trigger", cc: 104, help: `${Object.keys(starts).length ? "Puts every knob in the grid, and" : "Takes every knob in the grid to 0, and puts"} its rows and columns, back where they start` },
    ...(example ? [{ id: "web_example", name: "Example", kind: "trigger", cc: 105, help: "Sets the grid, its rows and its columns to a pattern to start from, replacing what is there. Reset takes it all back" }] : [])
  ].map(one => ({ ...one, ...(one.id in cc && { cc: cc[one.id] }), ...(one.id in starts && { def: starts[one.id] }) }));

  function patchGrid(c, el, { sources, targets, columns, rows, example, coupling, surface = {}, pick = () => null, display = null, say = () => {}, changed = () => {}, also = [], direct = () => false, sound = false, cell = 54, size = 42, neon = 100 }) {
    const sends = columns.map((_, col) => rows.map((_, row) => c[send(col, row)]));
    // The sources are neon bars at the foot of their columns: half lit is 0, where they move nothing.
    const bars = columns.map(() => Vintage.neon({ height: neon, help: "What this column's source is sending now. For a movement, half lit moves nothing, falling it pulls down, climbing it pushes up. For a sound, it is how loud it is" }));
    const matrix = Vintage.matrix(sends, { ins: columns, outs: rows, cell, size, sources: bars.map(bar => bar.el) });
    el.classList.add("v-grid");
    el.prepend(matrix.el);
    const all = selector => [...matrix.el.querySelectorAll(selector)];
    all(".v-cross").forEach((cross, k) => { cross.dataset.param = send(Math.floor(k / rows.length), k % rows.length); });
    const rowNames = all(".v-out .v-name"), columnNames = all(".v-in .v-name");
    const choices = [...rows.map((_, row) => targetOf(row)), ...columns.map((_, col) => sourceOf(col))];

    const moving = {};      // each target's element, and what shows where it has been moved to. The grid's own knobs too, given to send()
    const settled = {};     // each target as it was, so the move that picks it doesn't also move it
    const held = {};        // one just picked by moving it: kept still until the hand stops
    let patching = -1, choosing = -1;   // the row waiting for a target, the column waiting for a source
    let silent = true;      // nothing is coming in

    const patchedTo = row => targets[c[targetOf(row)].getScaledValue()];
    const follows = col => sources[c[sourceOf(col)].getScaledValue()];
    // A source and a target marked carries: "sound" pass sound where they cross. Everything else is movement.
    const carries = [...sources, ...targets].some(one => one.carries === "sound");
    const passes = (source, target) => source.carries === "sound" && target.carries === "sound";
    const deaf = col => silent && !!follows(col).input;
    // Columns on the same source share out the circle, from the left. Alone, a column has no angle. The sound does the same.
    const angle = col => {
      if (follows(col).carries === "sound") return null;
      const same = columns.map((_, k) => k).filter(k => follows(k) === follows(col));
      return same.length > 1 ? Math.round(360 * same.indexOf(col) / same.length) : null;
    };

    // A name: a mark in its section's colour, the section, then which control or what of it.
    function call(name, section, what) {
      const mark = document.createElement("i"), small = document.createElement("small");
      mark.style.background = surface[section] ?? "transparent";
      small.textContent = what;
      name.replaceChildren(mark, section, small);
      name.removeAttribute("title");
    }

    // Everything's name and help say what it is patched to now.
    function patched() {
      rowNames.forEach((name, row) => {
        const target = patchedTo(row), what = c[target.id].name, state = c[patchOf(row)];
        call(name, target.section, what);
        name.dataset.param = state.id;
        state.name = `Row ${row + 1} > ${target.section} ${what}`;
        state.help = `${target.carries === "sound" ? `This row goes into ${target.section}: sound goes in, and movement works its ${what} dial` : `This row moves ${what} in ${target.section}`}. To patch it to something else, press here, then click the control you want`;
        columns.forEach((_, col) => {
          const source = follows(col), from = `${source.section} ${source.what}`, knob = sends[col][row];
          if (carries) {
            const cross = all(".v-cross")[col * rows.length + row];
            cross.classList.toggle("v-sound", passes(source, target));
            cross.classList.toggle("v-move", !passes(source, target));
          }
          knob.name = `${from} > ${target.section} ${what}`;
          if (passes(source, target)) {
            knob.help = `How much of ${source.section}'s sound goes into ${target.section}${source.section === target.section ? ". This is a loop: it feeds itself, and near the top it howls" : ""}. ${source.help}`;
            return;
          }
          knob.help = `${target.hits ? `How hard ${from.toLowerCase()} hits ${what}, each time it rises` : `How far ${from.toLowerCase()} moves ${what} in ${target.section}`}. It moves the control, no sound goes through here${source.carries === "sound" ? ": it goes by how loud it is" : ""}. ${source.help}`;
        });
      });
      columnNames.forEach((name, col) => {
        const source = follows(col), state = c[nextOf(col)], turned = angle(col);
        call(name, source.section, deaf(col) ? "no input" : turned === null ? source.what : turned + "°");
        name.dataset.param = state.id;
        const spread = turned === null ? "" : ` Another column follows this too, so they are spread round the circle: ${source.loop ? "each reads the pattern from a different place, like a canon" : "at 180° one goes up as the other goes down, and in between they take turns"}.`;
        state.name = `Column ${col + 1} > ${source.section} ${source.what}${turned === null ? "" : ` at ${turned}°`}`;
        state.help = `${source.help}.${spread} To follow something else, press here, then click ${carries ? "its panel, or its line on the screen" : "one of the displays on the screen"}`;
      });
      const used = new Set([...rows.map((_, row) => patchedTo(row).id), ...targets.map(t => t.id).filter(direct)]);
      for (const { id } of targets) moving[id].el.classList.toggle("patched", used.has(id));
      marks();
    }

    // Which of them something moves now: a send or a small knob is turned up into it. The others are told null, and draw no mark.
    function marks() {
      const works = !coupling || c[coupling].getScaledValue() > 0, moved = new Set(works ? Object.keys(moving).filter(direct) : []);
      if (works) rows.forEach((_, row) => {
        const target = patchedTo(row);
        if (columns.some((_, col) => !passes(follows(col), target) && (sends[col][row].getScaledValue() !== 0 || c[send(col, row) + "_amt"]?.getScaledValue()))) moved.add(target.id);
      });
      for (const [id, part] of Object.entries(moving)) {
        if (part.moves === moved.has(id)) continue;
        part.moves = moved.has(id);
        part.stale = false;
        part.el.classList.toggle("v-moved", part.moves);
        if (!part.moves) part.moved(null);
      }
    }
    // Where the sound says one has got to. Not every frame has a new place: a plugin sends only what changed.
    function placed(id, place) {
      const part = moving[id];
      if (place !== part.place) { part.place = place; part.placedAt = performance.now(); part.stale = false; }
      if (part.moves && !part.stale) part.moved(place);
    }
    // Its knob is turned, and the place it was moved to doesn't follow: the sound is off, so that place is an old one. One held at an
    // end of its travel stays there however its knob is turned.
    function turnedBy(part) {
      part.turnedAt = performance.now();
      if (!part.moves || part.stale || part.waiting) return;
      part.waiting = setTimeout(() => {
        part.waiting = 0;
        if (!part.moves || !(part.place > 0 && part.place < 1) || part.placedAt > part.turnedAt - 300) return;
        part.stale = true;
        part.moved(null);
      }, 300);
    }
    function register(id, part, moved) {
      const one = moving[id] = { el: part, moves: null, stale: false, last: null, moved(v) { one.last = v; moved(v); } };
      c[id].valueChangedEvent.addListener(() => turnedBy(one));
    }

    // A knob that now does another job, passing sound where it moved a control or the other way round, starts again from 0:
    // left where it was, an echo's level would become a push on the volume.
    const jobs = () => sends.map((column, col) => column.map((_, row) => passes(follows(col), patchedTo(row))));
    function startAgain(was) {
      if (carries) jobs().forEach((column, col) => column.forEach((now, row) => { if (now === was[col][row]) return; sends[col][row].setScaledValue(0); c[sends[col][row].id + "_amt"]?.setScaledValue(0); }));
    }
    // The rest of a click that patched something would work the control under it as well.
    const swallow = () => {
      document.addEventListener("click", stop, true);
      window.addEventListener("pointerup", () => setTimeout(() => document.removeEventListener("click", stop, true), 50), { once: true });
    };

    function choose(col) {
      if (patching >= 0) patch(-1);
      choosing = col;
      document.body.classList.toggle("v-choosing", col >= 0);
      columnNames.forEach((name, i) => name.classList.toggle("on", i === col));
      changed();
    }
    function patch(row) {
      if (row >= 0 && choosing >= 0) choose(-1);
      patching = row;
      document.body.classList.toggle("v-patching", row >= 0);
      rowNames.forEach((name, i) => name.classList.toggle("on", i === row));
      for (const { id } of targets) settled[id] = c[id].getNormalisedValue();
      changed();
    }
    function connect(id) {
      const row = patching;
      patch(-1);
      const was = jobs();
      c[targetOf(row)].setScaledValue(indexIn(targets, id));
      startAgain(was);
      say(`Row ${row + 1} now moves ${c[id].name}`);
    }
    function follow(col, source) {
      choose(-1);
      const was = jobs();
      c[sourceOf(col)].setScaledValue(source);
      startAgain(was);
      say(`Column ${col + 1} now follows ${sources[source].section} ${sources[source].what}`);
    }

    rows.forEach((_, row) => {
      const state = c[patchOf(row)];
      state.valueChangedEvent.addListener(() => { if (state.isOn()) patch(patching === row ? -1 : row); });
      rowNames[row].addEventListener("click", () => { state.setNormalisedValue(1); state.setNormalisedValue(0); });
    });
    columns.forEach((_, col) => {
      const state = c[nextOf(col)];
      state.valueChangedEvent.addListener(() => { if (state.isOn() && !sound) follow(col, (c[sourceOf(col)].getScaledValue() + 1) % sources.length); });
      columnNames[col].addEventListener("click", () => choose(choosing === col ? -1 : col));
    });

    // Picking a target by moving it. It is put back after the change being heard has been dealt with: while the plugin moves
    // a control, the page's own move of the same one isn't sent back to it.
    const putBack = (id, value) => queueMicrotask(() => c[id].setNormalisedValue(value));
    for (const { id } of targets) c[id].valueChangedEvent.addListener(value => {
      const still = held[id];
      if (still && performance.now() < still.until) {
        if (value === still.value) return;
        still.until = performance.now() + 500;
        putBack(id, still.value);
      } else if (patching >= 0) {
        held[id] = { value: settled[id], until: performance.now() + 500 };
        connect(id);
        putBack(id, settled[id]);
      }
    });

    const onDisplay = e => !!display && display.contains(e.target);
    const stop = e => { e.preventDefault(); e.stopImmediatePropagation(); };
    document.addEventListener("pointerdown", e => {
      if (choosing >= 0) {
        if (columnNames.some(name => name.contains(e.target))) return;
        const id = pick(e);
        if (id) { follow(choosing, indexIn(sources, id)); swallow(); }
        else if (!rowNames.some(name => name.contains(e.target))) { choose(-1); say("Nothing was picked, so that column is as it was"); }
        if (id || onDisplay(e)) stop(e);
      } else if (patching >= 0) {
        if (rowNames.some(name => name.contains(e.target))) return;
        const on = e.target.closest?.("[data-target]");
        if (on) {
          connect(on.dataset.target);
          swallow();
        } else { patch(-1); say("That isn't a control a row can move, so the row is as it was"); }
        if (on || onDisplay(e)) stop(e);
      }
    }, true);
    document.addEventListener("keydown", e => {
      if (e.key !== "Escape") return;
      if (patching >= 0) patch(-1);
      if (choosing >= 0) choose(-1);
    });

    // Reset and Example.
    const knobs = [...sends.flat().map(state => state.id), ...choices, ...(coupling ? [coupling] : []), ...also];
    const resets = Lab.resets(c, [{ id: "web_reset", knobs }, ...(example ? [{ id: "web_example", knobs: [] }] : [])]);
    if (example) c.web_example.valueChangedEvent.addListener(() => {
      if (!c.web_example.isOn()) return;
      choices.forEach(id => c[id].reset());
      sends.forEach((column, col) => column.forEach((state, row) => state.setScaledValue(example[col][row])));
      if (coupling && c[coupling].getScaledValue() < 0.05) c[coupling].reset();
    });

    // Why a knob changes nothing just now, for Lab.working.
    const why = col => coupling && c[coupling].getScaledValue() < 0.005 ? `${c[coupling].name} is at 0, so the grid moves nothing yet. Turn it up`
      : deaf(col) ? "Nothing is coming in, so this column moves nothing" : "";
    const idle = Object.fromEntries(sends.flatMap((column, col) => column.map(state => [state.id, () => why(col)])));


    // For ?check (Lab.check.also): turns every control, and each of the grid's own knobs given to send(), with nothing moving it, and looks for
    // a mark. Then moves each one, and looks that its mark does show. A picture with no mark is one of the part told it is moved to
    // exactly where it is set. Everything goes back where it was.
    async function checkMarks() {
      const found = new Map(), ids = targets.map(t => t.id), was = Object.values(c).map(state => [state, state.getNormalisedValue()]);
      const at = id => c[id].getNormalisedValue(), turnTo = (list, v) => list.forEach(id => c[id].setNormalisedValue(v));
      const rest = ms => new Promise(done => setTimeout(done, ms)), sendIds = sends.flat().map(state => state.id), own = sendIds.filter(id => moving[id]);
      const amounts = [...ids, ...sendIds].filter(id => c[id + "_amt"]);
      const letGo = () => { sendIds.forEach(id => c[id].setNormalisedValue(0)); amounts.forEach(id => c[id + "_amt"].setScaledValue(0)); };
      const drawn = one => { try { return one.toDataURL(); } catch { return ""; } };   // one with a photo on it, off the disk: a browser won't let it be read
      const picture = async list => { await Lab.settled(); return list.map(id => moving[id].el.outerHTML + [...moving[id].el.querySelectorAll("canvas")].map(drawn).join()); };
      const report = (far, sent = far) => grid.show({ turned: columns.map(() => 0.5), places: ids.map(far), sends: sendIds.map(sent) });
      const away = id => at(id) > 0.5 ? at(id) - 0.4 : at(id) + 0.4;
      const look = async (list, marked, when) => {
        const now = await picture(list), last = list.map(id => moving[id].last);
        list.forEach(id => moving[id].moved(at(id)));
        const bare = await picture(list);
        list.forEach((id, k) => {
          moving[id].moved(last[k]);
          if ((now[k] !== bare[k]) !== marked) found.set(id + when, { el: moving[id].el, what: c[id].name, why: marked ? `doesn't show that it is moved ${when}` : `shows movement with nothing moving it ${when}` });
        });
      };
      // With nothing moving them. The grid's own knobs are turned after, as a send turned up moves something.
      const nothing = async (when, reports) => {
        letGo();
        for (const list of [ids, own]) {
          turnTo(list, 0.8);
          if (reports) report(at);
          turnTo(list, 0.35);
          await look(list, false, when);
        }
        letGo();
      };
      ids.forEach(id => c[id + "_sync"]?.setScaledValue(0));   // in time, a rate can't be moved
      if (coupling) c[coupling].setNormalisedValue(1);
      await nothing("before the sound is on", false);
      await nothing("with the sound on", true);
      c[sourceOf(0)].setScaledValue(sources.findIndex(one => one.carries !== "sound"));
      for (let from = 0; from < ids.length; from += rows.length) {
        const some = ids.slice(from, from + rows.length).filter(id => id !== coupling), up = () => some.forEach((id, row) => { c[targetOf(row)].setScaledValue(ids.indexOf(id)); sends[0][row].setScaledValue(0.5); });
        up(); turnTo(some, 0.35); report(away);
        await look(some, true, "by the grid");
        sends[0].forEach(state => state.setScaledValue(0)); turnTo(some, 0.6);
        await look(some, false, "after its send is turned down");
        up(); report(away); await rest(320);
        turnTo(some, 0.35); await rest(340);
        await look(some, false, "with the sound off");
        up(); report(away); resets.parts[0].button.click(); turnTo(some, 0.6);
        await look(some, false, "after Reset");
      }
      letGo();
      const small = own.filter(id => c[id + "_amt"]);
      small.forEach(id => { c[id + "_by"].setScaledValue(1); c[id + "_amt"].setScaledValue(0.5); });
      if (small.length) { report(at, away); await look(small, true, "by its small knob"); }
      letGo(); turnTo(small, 0.6);
      await look(small, false, "after its small knob is let go");
      was.forEach(([state, v]) => state.setNormalisedValue(v));
      was.forEach(([state, v]) => state.setNormalisedValue(v));   // twice: a knob whose job changed was put to 0 on the way
      report(at);
      return [...found.values()];
    }

    const grid = {
      el: matrix.el, resets, idle, choices, why,
      target(id, part, moved, glows = null) {
        indexIn(targets, id);
        part.dataset.target = id;
        glows?.classList.add("glows");
        register(id, part, moved);
      },
      // One of the grid's own knobs, where a small knob moves its send: the element it is drawn on, and what shows where it is.
      send: (id, part, moved) => register(id, part, moved),
      ready() {
        const missing = targets.filter(({ id }) => !moving[id]).map(({ id }) => id);
        if (missing.length) throw new Error(`patchGrid: no target() for ${missing.join(", ")}`);
        choices.forEach(id => c[id].valueChangedEvent.addListener(patched));
        for (const state of [...sends.flat(), ...sends.flat().map(state => c[state.id + "_amt"]), coupling && c[coupling]]) state?.valueChangedEvent.addListener(marks);
        patched();
        Lab.check.also(checkMarks);
      },
      // True when silent has changed, so the page can call its own Lab.working's show.
      show({ turned, places, sends: sent = null, silent: quiet = silent }) {
        bars.forEach((bar, col) => bar.show(follows(col).carries === "sound" ? 2 * turned[col] - 1 : turned[col]));
        const turnedQuiet = quiet !== silent;
        if (turnedQuiet) { silent = quiet; patched(); }
        targets.forEach(({ id }, k) => placed(id, places[k]));
        if (sent) sends.flat().forEach(({ id }, k) => { if (moving[id]) placed(id, sent[k]); });
        return turnedQuiet;
      },
      refresh: patched,
      // What one of the grid's knobs joins now, in words: "Input into Echo", or with the control where it moves one.
      joins(id) { const [, col, row] = id.match(/^col(\d+)_row(\d+)$/), from = follows(col - 1), to = patchedTo(row - 1); return `${from.section} into ${to.section}${passes(from, to) ? "" : " " + c[to.id].name}`; },
      reaches: source => columns.flatMap((_, col) => follows(col).id !== source ? [] : [columnNames[col], ...rows.flatMap((_, row) => (sends[col][row].getScaledValue() > 0.005 || c[send(col, row) + "_amt"]?.getScaledValue()) && !passes(follows(col), patchedTo(row)) ? [moving[patchedTo(row).id].el] : [])]),
      asking: () => patching >= 0 ? `Row ${patching + 1}: now click what it should move` : choosing >= 0 ? `Column ${choosing + 1}: now click ${carries ? "the panel" : "the display"} it should follow` : ""
    };
    return grid;
  }

  patchGrid.controls = controls;
  patchGrid.sends = sendsOf;
  Vintage.patchGrid = patchGrid;
})();
