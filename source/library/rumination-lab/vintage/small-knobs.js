// The small knob beside every dial, from Times of Our Sines: press a mover's Out, then turn the small knob beside a dial. Left pulls
// it down, right pushes it up, and the middle is off. One mover to a small knob. It adds to what the patchable grid does to that dial.
// Load after vintage.js, with small-knobs.css. The sound is PatchGrid.h's Settings::direct (MatrixMixer.h has it as well).
//
//   const spec = {
//     // What can move a dial, in any order. colour: one of Vintage.smallKnobs.colours, or your own.
//     movers: [{ id: "from_lfo1", name: "LFO 1", colour: "lfo" }, { id: "from_gate", name: "Gate", colour: "gate", rests: true }],
//     moved: ["cutoff", "drive"]                    // the dials that have one
//   };
//   const c = Lab.controls([...own, ...Vintage.smallKnobs.controls(spec)]);      // <id>_amt, -1 to 1, and <id>_by, 0 for nothing
//   const small = Vintage.smallKnobs(c, { ...spec, name, say, through, held, changed });
//   small.beside(face, "cutoff", size);             // on a dial's face, `size` across: puts it at the lower right, clear of the dial
//                                                   // where another panel wants it elsewhere: beside(face, id, size, box, { x, y, half }), its
//                                                   // middle and half its width, on the face. Then the room is yours to see to.
//   small.onGrid(grid.el, { cell: 100 });           // on every knob of a patchGrid that is in moved, in the corner between four of them
//   small.out(lamps.out, "from_lfo1");              // what is pressed to pick a mover. small.sound(el) is for an Out that is a sound
//   small.ready();
//   small.show(levels);                             // about 30 times a second: what each mover sends now, -1 to 1, in movers' order
//
// rests: true is a mover that is 0 when it does nothing (an envelope, a gate), so its ring is dark then; the others are half lit at 0.
// name (id): what a dial is called in words. say (text): puts a line on the screen. through (mover id): the elements that mover
// reaches by the grid as well, to mark with it (patchGrid's reaches). held (id): why a dial can't be moved just now, or "".
// changed (): a small knob was given a mover, or let go of one.
//
// How it plays, all from Gareth:
//   - Turned to 0 it lets go of its mover. Turned with no Out pressed and no mover yet, it goes back to 0 and says so.
//   - Clicked without turning, it shows what moves it, and where else that goes.
//   - With another Out pressed, that one stays pressed, and turning gives the small knob to it.
(() => {
  const Vintage = window.Vintage;
  // None is near the green and amber of patching, or sound's orange. The first six are Times of Our Sines'.
  const colours = { lfo: "#4c8dff", envelope: "#b06cff", drift: "#ff5cb8", memory: "#ffffff", follower: "#22d6ea", gate: "#ff4438",
    lfo2: "#fff07a", adjustA: "#e1a6ff", adjustB: "#d08a9c" };

  const controls = ({ movers, moved }) => moved.flatMap(id => [
    { id: id + "_amt", name: "Amount", min: -1, max: 1, def: 0, unit: "%" },
    { id: id + "_by", name: "Moved by", labels: ["Nothing", ...movers.map(m => m.name)], def: 0 }]);
  // What a Reset puts back, for patchGrid's `also` or Lab.resets.
  const ids = ({ moved }) => moved.flatMap(id => [id + "_amt", id + "_by"]);
  // Where it goes: far enough out that its lit ring is clear of the dial's own. spare is the room it takes at the dial's right.
  const half = 17;
  const place = (box, size) => { const out = 0.62 * size + half + 9, x = box / 2 + 0.93 * out, y = box / 2 + 0.36 * out; return { x, y, spare: Math.max(0, Math.round(x + half + 4 - box)) }; };

  function smallKnobs(c, { movers, moved, name = id => c[id].name, say = () => {}, through = () => [], held = () => "", changed = () => {} }) {
    const knobs = {}, outs = {};
    const amountOf = id => c[id + "_amt"].getScaledValue(), by = id => c[id + "_by"].getScaledValue(), whose = k => movers[k - 1];
    let aim = 0;                 // the mover whose Out is pressed, from 1; 0 is none
    let marked = [];
    const first = `Press an Out first, such as ${(movers.find(m => m.colour === "lfo") ?? movers[0]).name}'s, then turn this small knob`;
    let hand = null;             // the small knob being turned, and what moved it as the hand took it

    const numberOf = mover => { const at = movers.findIndex(m => m.id === mover); if (at < 0) throw new Error(`smallKnobs: ${mover} isn't in movers`); return at + 1; };
    const goes = k => moved.filter(id => by(id) === k && amountOf(id) !== 0);

    function light() {
      document.body.classList.toggle("small-aiming", aim > 0);
      for (const id in knobs) {
        const el = knobs[id], k = by(id), on = k > 0 && amountOf(id) !== 0, why = on ? held(id) : "";
        el.classList.toggle("small-used", on);
        el.classList.toggle("small-mine", on && k === aim);
        el.classList.toggle("small-held", !!why);
        el.style.setProperty("--small-whose", on ? colours[whose(k).colour] ?? whose(k).colour : "transparent");
        el.title = !on ? `A small knob for ${name(id)}. Press an Out, then turn this: right pushes it up, left pulls it down`
          : why || `${whose(k).name} moves ${name(id)} ${amountOf(id) > 0 ? "up" : "down"}, ${Math.round(Math.abs(amountOf(id)) * 100)}%. In the middle it lets go. Click it to see where else ${whose(k).name} goes`;
      }
      for (const id in outs) for (const el of outs[id]) el.classList.toggle("small-pressed", aim > 0 && whose(aim).id === id);
      const now = aim ? through(whose(aim).id) : [];
      marked.filter(el => !now.includes(el)).forEach(el => el.classList.remove("small-goes"));
      now.forEach(el => el.classList.add("small-goes"));
      marked = now;
    }
    function aimAt(k) {
      if (aim === k) return;
      aim = k;
      light();
    }
    const tell = id => { const k = by(id), far = amountOf(id), why = held(id); return why || `${whose(k).name} moves ${name(id)} ${far > 0 ? "up" : "down"}, ${Math.round(Math.abs(far) * 100)}%`; };

    for (const id of moved) {
      const amount = c[id + "_amt"], mover = c[id + "_by"];
      let had = 0, wasSet = false;
      amount.valueChangedEvent.addListener(() => {
        const far = amount.getScaledValue();
        const same = hand?.id === id ? hand.by : 0;   // turned through the middle in one go, it is still the same mover's
        if (!far) mover.setScaledValue(0);
        else if (aim) mover.setScaledValue(aim);
        else if (!by(id) && same) mover.setScaledValue(same);
        else if (!by(id)) { amount.reset(); say(first); return; }
        const k = by(id);
        amount.name = k ? `${whose(k).name} > ${name(id)}` : `Small knob for ${name(id)}`;
        say(k ? tell(id) : `Nothing moves ${name(id)} by its small knob`);
        light();
        if (k !== had || !!k !== wasSet) { had = k; wasSet = !!k; changed(); }
      });
    }

    return {
      light, by,
      // A small knob on a dial's face, a box `box` wide with a dial `size` across in its middle. Gives the room it takes at the right.
      beside(face, id, size, box = face.offsetWidth, at = null) {
        const usual = place(box, size), { x, y } = at ?? usual, spare = at ? 0 : usual.spare, wide = at?.half ?? half, el = Vintage.knob(c[id + "_amt"], { size: 2 * wide, kind: "pointer" }).el.querySelector(".v-face");
        el.classList.add("v-lively", "small-knob");
        Object.assign(el.style, { left: x - wide + "px", top: y - wide + "px" });
        el.dataset.param = id + "_amt";
        knobs[id] = el;
        face.classList.add("small-box");
        face.append(el);
        let before = 0;
        el.addEventListener("pointerdown", () => {
          before = amountOf(id);
          const mine = hand = { id, by: by(id) };
          window.addEventListener("pointerup", () => { if (hand === mine) hand = null; }, { once: true });
        }, true);
        // Clicked, not turned: pick what moves it, to see where else that goes.
        el.addEventListener("click", () => {
          const k = by(id);
          if (before !== amountOf(id)) return;
          if (!k) { say(aim ? `Turn this and ${whose(aim).name} moves ${name(id)}` : first); return; }
          if (aim && aim !== k) say(`${whose(k).name} moves ${name(id)}. Turn this to give it to ${whose(aim).name}`);
          else { aimAt(aim ? 0 : k); say(tell(id)); }
        });
        return spare;
      },
      // On the grid's own knobs. The corner of a cell is as far from all four knobs round it as it can be, so it is as big as stays clear of
      // their rings there. reach: how far a knob's ring goes from its middle.
      onGrid(el, { cell, reach = 0.48 * cell }) {
        const wide = Math.min(half, Math.floor(cell * Math.SQRT1_2 - reach - 5));
        el.querySelectorAll(".v-cross").forEach(cross => { if (moved.includes(cross.dataset.param)) this.beside(cross, cross.dataset.param, 0, cell, { x: cell, y: cell, half: wide }); });
      },
      out(el, mover) {
        const k = numberOf(mover), lamp = el.firstElementChild;
        el.classList.add("small-out");
        lamp.classList.add("small-socket");
        el.style.setProperty("--small-whose", colours[whose(k).colour] ?? whose(k).colour);
        el.title = `Press this, then turn the small knob beside any dial: ${whose(k).name} moves it. Press it again, or Escape, to stop`;
        (outs[mover] ??= []).push(el);
        el.addEventListener("click", () => {
          aimAt(aim === k ? 0 : k);
          say(aim ? `${whose(k).name}: now turn a small knob` : `${whose(k).name} is let go. What it moves stays as it is`);
        });
      },
      // An Out that carries sound can't move a dial by itself, so it says what it is for.
      sound(el, words) {
        el.classList.add("small-sound");
        el.addEventListener("click", () => say(words));
      },
      ready() {
        const missing = moved.filter(id => !knobs[id]);
        if (missing.length) throw new Error(`smallKnobs: no beside() for ${missing.join(", ")}`);
        document.addEventListener("keydown", e => { if (e.key === "Escape") aimAt(0); });
        light();
      },
      stop: () => aimAt(0),
      // Whether a dial is moved by its small knob, and whether a mover moves anything by one.
      moves: id => moved.includes(id) && by(id) > 0 && amountOf(id) !== 0,
      uses: mover => goes(numberOf(mover)).length > 0,
      // Each ring glows as far as its mover has got: from its lowest to its highest.
      show(levels) {
        for (const id in knobs) {
          const k = by(id);
          if (!k || !amountOf(id)) continue;
          const v = levels[k - 1], glow = (whose(k).rests ? Math.abs(v) : 0.5 + 0.5 * v).toFixed(1);
          if (knobs[id].dataset.glow !== glow) { knobs[id].dataset.glow = glow; knobs[id].style.setProperty("--small-glow", glow); }
        }
      },
      // What to say while an Out is pressed.
      asking: () => {
        if (!aim) return "";
        const list = goes(aim).map(name);
        return `${whose(aim).name} moves ${list.length > 3 ? list.length + " things" : list.join(", ") || "nothing yet"}. Turn a small knob to add one`;
      }
    };
  }
  Object.assign(smallKnobs, { controls, ids, colours, place });
  Vintage.smallKnobs = smallKnobs;
})();
