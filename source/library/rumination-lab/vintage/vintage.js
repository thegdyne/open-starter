// The vintage set's controls. After page/parts/strips.js, vintage/strips.js and page/lab.js, with vintage.css:
//
//   Vintage.dial(state)                        the knob on its 0 to 10 dial
//   Vintage.button(state, { symbol: "rec" })   rec, play or stop: a toggle, or a trigger
//   Vintage.slide(state)                       a slide switch, one position for each of the state's labels: 2, 3, 4, 5 or 7
//   Vintage.rocker(state)                      the same as a rocker, for three labels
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

  function dial(state, { size = 132 } = {}) {
    const back = face("vintage_dial", size), front = make("v-turn");
    back.el.append(front);
    Lab.look({ knob: "vintage_knob" });
    Lab.plainKnob(front, state, { size: size * 0.56, reset: () => state.reset() });
    Lab.look({ knob: null });
    return { el: named(state, back.el) };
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

  function screws(pane, { size = 17 } = {}) {
    const made = [0, 1, 2, 3].map(i => {
      const part = face("vintage_screw", size);
      part.show(i / 3);
      part.el.className = "v-face pane-screw";
      return part.el;
    });
    pane.prepend(...made);
  }

  return { face, dial, button, slide, rocker, screws };
})();
