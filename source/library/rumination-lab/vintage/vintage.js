// The vintage set's controls. After page/parts/strips.js, vintage/strips.js and page/lab.js, with vintage.css:
//
//   Vintage.dial(state, { kind })              a knob on its 0 to 10 dial: the burgundy one, or kind "bar", black. With
//                                              moves: true it has a slot round it that lights from where it is set to
//                                              where modulation has taken it: call its moved(0 to 1),
//                                              or moved(null) when nothing moves it, and there is no mark
//   Vintage.knob(state, { kind, size })        a knob on its own: "spun", "scallop", "split", "mini", "pointer" (the
//                                              easiest to read when small), "amp" (its numbers
//                                              turn, and are read against the mark above it) or "" for the burgundy one
//   Vintage.toggle(state)                      a toggle switch, for two or three labels
//   Vintage.matrix(sends, { ins, outs })       a grid of sends: sends[in][out] are states, 0 to 1. Inputs come up from
//                                              the bottom, outputs leave on the right. A socket is lit when
//                                              something is sent from it or to it. sources: [elements] stand at the foot
//                                              of the columns instead (neon bars, say), and there are no sockets.
//                                              kind: which knob, "mini" unless you say
//   Vintage.pins(sends, { ins, outs, cell })   the same sends as a matrix, set with pins: a click steps none, a third,
//                                              two thirds, full, and the next takes the pin out. A
//                                              value in between shows the nearest pin and is left as it is
//   Vintage.button(state, { symbol: "rec" })   rec, play or stop: a toggle, or a trigger
//   Vintage.slide(state)                       a slide switch, one position for each of the state's labels: 2, 3, 4, 5 or 7
//   Vintage.rocker(state)                      the same as a rocker, for three labels
//   Vintage.meter({ size, name, help })       a needle on a scale from - to +, still at 0 in the middle. It isn't a
//                                              control: call its show(-1 to 1), about 30 times a second
//   Vintage.neon({ height, name, help })       a neon bar tube that glows from empty at -1, through half at 0, to full
//                                              at 1. Not a control either: call its show(-1 to 1) the same way
//   Vintage.eye({ size, name, help })          a green magic eye whose shadow closes as a level rises: show(0 to 1)
//   Vintage.valve({ height, name, help })      a clear valve whose heater warms from cold to orange: show(0 to 1)
//   Vintage.screws(pane)                       its four corner screws
//
// A state is Lab.control's. Each comes back as { el }.
window.Vintage = (() => {
  const strips = window.RUMINATION_STRIPS;
  const make = (className, text = "") => Object.assign(document.createElement("div"), { className, textContent: text });
  const follow = (state, paint) => { paint(); state.valueChangedEvent.addListener(paint); };

  // A part's picture, `width` pixels wide and as tall as the part is.
  function face(id, width) {
    const el = make("v-face"), [, , w, h] = strips[id].part;
    el.style.width = width + "px";
    return { el, show: Lab.picture(el, id, Math.round(width * h / w), width) };
  }
  function named(state, ...faces) {
    const el = make("v-ctrl");
    el.append(...faces, make("v-name", state.name));
    if (state.help) el.title = state.help;
    return el;
  }

  // The picture for a kind of knob, in `el`, turned by the state.
  function turning(el, state, kind, size) {
    Lab.look({ knob: "vintage_knob" + (kind && "_" + kind) });
    Lab.plainKnob(el, state, { size, reset: () => state.reset() });
    Lab.look({ knob: null });
    if (state.help) el.title = state.help;
  }

  function dial(state, { size = 132, kind = "", moves = false } = {}) {
    const bar = kind === "bar", back = face(bar ? "vintage_dial_black" : "vintage_dial", size), front = make("v-turn"), part = bar ? 0.66 : 0.56;
    Object.assign(front.style, { width: 100 * part + "%", height: 100 * part + "%", left: 50 * (1 - part) + "%", top: 50 * (1 - part) + "%" });
    back.el.append(front);
    turning(front, state, kind, size * part);
    const el = named(state, back.el);
    if (!moves) return { el };
    back.el.classList.add("v-lively");
    // Round the dial, 270 degrees with the gap at the bottom. On a canvas: as SVG, each move took WebKitGTK longer than the
    // whole of the rest of a panel.
    const slot = document.createElement("canvas"), g = slot.getContext("2d");
    slot.className = "v-moves";
    back.el.append(slot);
    const turn = v => (-225 + 270 * v) * Math.PI / 180;
    let now = null, was = "";
    const show = () => {
      const set = state.getNormalisedValue(), to = Math.max(0, Math.min(1, now ?? set)), far = Math.abs(to - set) > 0.004;
      const across = Math.round(slot.getBoundingClientRect().width * (window.devicePixelRatio || 1));
      if (!across) return false;
      const at = across + (far ? " " + set.toFixed(3) + " " + Math.round(to * 250) : "");
      if (at === was) return false;
      was = at;
      if (slot.width !== across) slot.width = slot.height = across;
      g.setTransform(across / 2.4, 0, 0, across / 2.4, across / 2, across / 2);
      g.clearRect(-1.2, -1.2, 2.4, 2.4);
      g.lineCap = "round";
      const arc = (from, till, colour, wide) => { g.strokeStyle = colour; g.lineWidth = wide; g.beginPath(); g.arc(0, 0, 1.075, turn(from), turn(till)); g.stroke(); };
      arc(0, 1, "rgba(20,12,6,0.78)", 0.085);
      if (far) { arc(Math.min(set, to), Math.max(set, to), "rgba(255,90,24,0.38)", 0.15); arc(Math.min(set, to), Math.max(set, to), "#ff7a2e", 0.05); }
    };
    window.addEventListener("resize", () => requestAnimationFrame(show));
    new ResizeObserver(show).observe(slot);   // it has no size until it is on the page, or while it is hidden
    state.valueChangedEvent.addListener(show);
    show();
    return { el, moved(v) { now = v; Lab.inTurn(slot, show); } };
  }

  function knob(state, { size = 80, kind = "" } = {}) {
    const el = make("v-knob" + (kind === "amp" ? " v-marked" : "")), front = make("v-face");
    el.style.width = front.style.width = front.style.height = size + "px";
    front.style.cursor = "ns-resize";
    turning(front, state, kind, size);
    el.append(front);
    return { el: named(state, el) };
  }

  function matrix(sends, { ins, outs, cell = 74, size = 40, sources = null, kind = "mini" }) {
    const el = make("v-matrix");
    el.style.gridTemplateColumns = `repeat(${ins.length + (sources ? 0 : 1)}, ${cell}px) auto`;
    if (sources) el.style.gridTemplateRows = `repeat(${outs.length}, ${cell}px)`;
    else el.style.gridAutoRows = cell + "px";
    const lamp = () => { const part = face("vintage_socket", Math.round(size * 0.85)); part.el.style.cursor = "default"; return part; };
    const place = (child, row, column, className) => {
      const box = make("v-cell " + className);
      box.style.gridArea = `${row} / ${column}`;
      box.append(child);
      el.append(box);
    };
    const right = ins.length + 1, bottom = outs.length + 1;
    if (sources) {
      sources.forEach((source, i) => { place(source, bottom, i + 1, "v-foot"); place(make("v-name", ins[i]), bottom + 1, i + 1, "v-in"); });
      outs.forEach((name, o) => place(make("v-name", name), o + 1, right, "v-out"));
    }
    const from = sources ? [] : ins.map((name, i) => { const part = lamp(); place(part.el, bottom, i + 1, "v-start"); place(make("v-name", name), bottom + 1, i + 1, "v-in"); return part; });
    const to = sources ? [] : outs.map((name, o) => { const part = lamp(); place(part.el, o + 1, right, "v-end"); place(make("v-name", name), o + 1, right + 1, "v-out"); return part; });
    const show = () => {
      from.forEach((part, i) => part.show(sends[i].some(s => s.getNormalisedValue() > 0) ? 1 : 0));
      to.forEach((part, o) => part.show(sends.some(row => row[o].getNormalisedValue() > 0) ? 1 : 0));
    };
    sends.forEach((row, i) => row.forEach((state, o) => {
      const front = make("v-face");
      front.style.width = front.style.height = size + "px";
      front.style.cursor = "ns-resize";
      turning(front, state, kind, size);
      place(front, o + 1, i + 1, "v-cross" + (i === 0 ? " v-left" : "") + (o === 0 ? " v-top" : ""));
      state.valueChangedEvent.addListener(show);
    }));
    show();
    return { el };
  }

  // Inputs along the bottom, outputs on the right, as in matrix().
  function pins(sends, { ins, outs, cell = 44 }) {
    const el = make("v-pins");
    el.style.gridTemplateColumns = `repeat(${ins.length}, ${cell}px) auto`;
    el.style.gridAutoRows = cell + "px";
    const place = (child, row, column, className) => {
      child.classList.add(className);
      child.style.gridArea = `${row} / ${column}`;
      el.append(child);
    };
    sends.forEach((row, i) => row.forEach((state, o) => {
      const part = face("vintage_pin", Math.round(cell * 0.7));
      const step = () => Math.round(state.getNormalisedValue() * 3);
      follow(state, () => {
        part.show(step() / 3);
        part.el.title = `${ins[i]} to ${outs[o]}: ${Math.round(state.getNormalisedValue() * 100)}%\nClick to step: a red pin comes out`;
      });
      part.el.addEventListener("click", () => state.setNormalisedValue((step() + 1) % 4 / 3));
      place(part.el, o + 1, i + 1, "v-hole");
    }));
    ins.forEach((name, i) => place(make("v-name", name), outs.length + 1, i + 1, "v-in"));
    outs.forEach((name, o) => place(make("v-name", name), o + 1, ins.length + 1, "v-out"));
    return { el };
  }

  function button(state, { symbol, width = 56 }) {
    const part = face("key_vintage_" + symbol, width);
    follow(state, () => part.show(state.isOn() ? 1 : 0));
    part.el.addEventListener("pointerdown", e => {
      if (e.button !== 0) return;
      if (state.kind !== "trigger") return state.setNormalisedValue(state.isOn() ? 0 : 1);
      state.setNormalisedValue(1);
      window.addEventListener("pointerup", () => setTimeout(() => state.setNormalisedValue(0), 120), { once: true });
    });
    return { el: named(state, part.el) };
  }

  // reach is how far the first and last positions are from the middle, as a part of the picture's height.
  function positions(id, state, width, reach) {
    const part = face(id, width), last = state.labels.length - 1, marks = make("v-marks");
    const at = i => 0.5 + reach * (2 * i / last - 1);
    marks.style.setProperty("--marks", 16 + 8 * Math.max(...state.labels.map(l => l.length)) + "px");
    const names = state.labels.map((label, i) => {
      const name = document.createElement("span");
      name.textContent = label;
      name.style.top = 100 * at(i) + "%";
      name.addEventListener("click", () => state.setScaledValue(i));
      marks.append(name);
      return name;
    });
    const move = e => {
      const box = part.el.getBoundingClientRect(), y = (e.clientY - box.top) / box.height;
      state.setScaledValue(Math.max(0, Math.min(last, Math.round(((y - 0.5) / reach + 1) / 2 * last))));
    };
    part.el.addEventListener("pointerdown", e => { if (e.button === 0) { part.el.setPointerCapture(e.pointerId); move(e); } });
    part.el.addEventListener("pointermove", e => { if (part.el.hasPointerCapture(e.pointerId)) move(e); });
    follow(state, () => {
      part.show(state.getNormalisedValue());
      names.forEach((name, i) => name.classList.toggle("on", i === state.getScaledValue()));
    });
    const both = make("v-switch");
    both.append(part.el, marks);
    return { el: named(state, both) };
  }
  // More positions make a longer switch, so their names stay apart.
  const slide = (state, { width = [42, 42, 42, 50, 62][Math.min(state.labels.length, 5) - 1] } = {}) => positions("vintage_slide", state, width, 0.272);
  const rocker = (state, { width = 56 } = {}) => positions("vintage_rocker", state, width, 0.27);
  const toggle = (state, { width = 58 } = {}) => positions("vintage_toggle", state, width, 0.30);

  // The needle takes a moment to get there, as a real one does.
  function meter({ size = 96, name = "", help = "" } = {}) {
    const part = face("vintage_meter", size);
    part.el.classList.add("v-lively", "v-square");
    part.el.style.cursor = "default";
    let at = 0;
    const show = v => { at += (Math.max(-1, Math.min(1, v)) - at) * 0.45; Lab.inTurn(part.el, () => part.show(at / 2 + 0.5)); };
    part.show(0.5);
    const el = name ? named({ name, help }, part.el) : part.el;
    if (help) el.title = help;
    return { el, show };
  }

  // The glow takes a moment to climb, as the needle does.
  function neon({ height = 150, name = "", help = "" } = {}) {
    const [, , w, h] = strips.vintage_neon_bar.part, part = face("vintage_neon_bar", height * w / h);
    part.el.classList.add("v-lively", "v-square");
    part.el.style.cursor = "default";
    let at = 0;
    const show = v => { at += (Math.max(-1, Math.min(1, v)) - at) * 0.45; Lab.inTurn(part.el, () => part.show(at / 2 + 0.5)); };
    part.show(0.5);
    const el = name ? named({ name, help }, part.el) : part.el;
    if (help) el.title = help;
    return { el, show };
  }

  function eye({ size = 96, name = "", help = "" } = {}) {
    const part = face("vintage_eye", size);
    part.el.style.cursor = "default";
    let at = 0;
    const show = v => { at += (Math.max(0, Math.min(1, v)) - at) * 0.45; Lab.inTurn(part.el, () => part.show(at)); };
    part.show(0);
    const el = name ? named({ name, help }, part.el) : part.el;
    if (help) el.title = help;
    return { el, show };
  }

  function valve({ height = 150, name = "", help = "" } = {}) {
    const [, , w, h] = strips.vintage_valve.part, part = face("vintage_valve", height * w / h);
    part.el.style.cursor = "default";
    let at = 0;
    const show = v => { at += (Math.max(0, Math.min(1, v)) - at) * 0.45; Lab.inTurn(part.el, () => part.show(at)); };
    part.show(0);
    const el = name ? named({ name, help }, part.el) : part.el;
    if (help) el.title = help;
    return { el, show };
  }

  function screws(pane, { size = 17 } = {}) {
    const made = [0, 1, 2, 3].map(i => {
      const part = face("vintage_screw", size);
      part.show(i / 3);
      part.el.className = "v-face pane-screw";
      return part.el;
    });
    pane.prepend(...made);
    Lab.still(pane);
  }

  return { face, dial, knob, button, slide, rocker, toggle, matrix, pins, meter, neon, eye, valve, screws };
})();
