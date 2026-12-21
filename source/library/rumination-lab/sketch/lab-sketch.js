// Runs a sketch: a pedal tried out in a browser, with the library's real sound blocks.
// sketch.html is the example, and says how to write one.
//
// The page's <script type="text/sound" id="sound"> defines setup(lab, rate) and
// process(state, c, input, output, n). They run in the browser's sound thread, away from the page:
// they see the controls' values in c, and show things on the page with lab.show(name, value).
Lab.sketch = (() => {
  // What the sound thread runs, with the sketch's own code put in at the end.
  function soundThread() {
    let wasm = null;
    const load = bytes => {
      const program = new WebAssembly.Module(bytes), needs = {};
      for (const { module, name } of WebAssembly.Module.imports(program)) (needs[module] ??= {})[name] = () => 0;
      wasm = new WebAssembly.Instance(program, needs).exports;
      wasm._initialize?.();
    };
    // The memory moves when it grows, so the views on it are looked up again then.
    let memory = null, view = [];
    const at = i => {
      if (memory !== wasm.memory.buffer) {
        memory = wasm.memory.buffer;
        view = [0, 1, 2, 3, 4, 5].map(k => new Float32Array(memory, wasm.buffers(k), k === 5 ? 320 : 128));
      }
      return view[i];
    };
    const pair = () => ({ left: new Float32Array(128), right: new Float32Array(128) });
    const number = v => (v === true ? 1 : v === false ? 0 : Number.isFinite(v) ? v : 0);

    // A block with named settings. set() keeps the ones it isn't given; run(input) gives back its sound.
    class Block {
      constructor(name, settings) {
        this.name = name;
        this.settings = settings;
        this.self = wasm[name + "_new"](sampleRate);
        this.out = pair();
        this.changed = true;
      }
      set(more) {
        for (const key in more) {
          if (!(key in this.settings)) throw new Error(`${this.name} has no setting called "${key}". It has: ${Object.keys(this.settings).join(", ")}`);
          if (this.settings[key] !== more[key]) { this.settings[key] = more[key]; this.changed = true; }
        }
        return this;
      }
      run(input) {
        if (this.changed) {
          Object.values(this.settings).forEach((v, i) => { at(5)[i] = number(v); });
          wasm[this.name + "_set"](this.self);
          this.changed = false;
        }
        at(0).set(input.left); at(1).set(input.right);
        wasm[this.name + "_run"](this.self, 128);
        this.out.left.set(at(2)); this.out.right.set(at(3));
        return this.out;
      }
    }

    const lab = {
      show: (name, value) => { shown[name] = value; },
      reverb: () => new Block("reverb", { size: 1, decay: 1, preDelayMs: -1, brightness: 0.5, shimmer: 0.4, type: 3, freeze: false }),
      echo: () => new Block("echo", { seconds: 0.34, feedback: 0.5, pingPong: 0.5, tone: 0.8, flutter: 0.1, hold: false }),
      slip: () => new Block("slip", { seconds: 0.08, feedback: 0.3, semitones: 0, tone: 0.8, harmony: 0.6, direction: 0, interval: 4, hold: false }),
      lorenz() {
        const self = wasm.lorenz_new(), out = { q: [0, 0, 0, 0], x: 0, y: 0, z: 0, self };
        // It starts close to a still point: let it swing out before anyone listens.
        for (let i = 0; i < 4000; i++) wasm.lorenz_run(self, 128, sampleRate, 4, 28);
        out.run = (speed = 1, stir = 0) => {
          wasm.lorenz_run(self, 128, sampleRate, speed, Math.min(48, 28 + 14 * stir));
          const v = at(5);
          for (let i = 0; i < 4; i++) out.q[i] = v[i];
          [out.x, out.y, out.z] = [v[4], v[5], v[6]];
          return out;
        };
        return out;
      },
      capacitors() {
        const self = wasm.capacitors_new(sampleRate), four = () => [0, 0, 0, 0];
        const out = { self, charge: four(), burst: four(), stir: 0, thrown: four().map(() => ({ position: 0, size: 0, semitones: 0, pan: 0 })) };
        out.run = (lorenz, { fire = [], reset = false, mix = 1 } = {}) => {
          const v = at(5);
          for (let i = 0; i < 4; i++) v[i] = number(!!fire[i]);
          v[4] = number(reset); v[5] = mix;
          wasm.capacitors_run(self, lorenz.self, 128, sampleRate);
          for (let h = 0; h < 4; h++) {
            [out.charge[h], out.burst[h]] = [v[6 * h], v[6 * h + 1]];
            const t = out.thrown[h];
            [t.position, t.size, t.semitones, t.pan] = [v[6 * h + 2], v[6 * h + 3], v[6 * h + 4], v[6 * h + 5]];
          }
          out.stir = v[24];
          return out;
        };
        return out;
      },
      looper() {
        const self = wasm.looper_new(sampleRate), out = pair();
        const plain = { position: 0, size: 1, semitones: 0, level: 0.5, loop: false, trigger: false, pan: 0 };
        const result = { left: out.left, right: out.right, state: 0, seconds: 0, at: [0, 0, 0, 0], on: [0, 0, 0, 0], wave: new Float32Array(280) };
        return {
          run(input, { record = false, clear = false, heads = [] } = {}, capacitors = null) {
            const inL = at(0), v = at(5);
            for (let i = 0; i < 128; i++) inL[i] = 0.5 * (input.left[i] + input.right[i]);
            v[0] = number(record); v[1] = number(clear);
            for (let h = 0; h < 4; h++) {
              const s = { ...plain, loop: h === 0, ...heads[h] };
              [s.position, s.size, s.semitones, s.level, s.loop, s.trigger, s.pan].forEach((x, i) => { v[2 + 7 * h + i] = number(x); });
            }
            wasm.looper_run(self, capacitors ? capacitors.self : 0, 128);
            out.left.set(at(2)); out.right.set(at(3));
            const fresh = wasm.looper_read(self), r = at(5);
            [result.state, result.seconds] = [r[0], r[1]];
            for (let h = 0; h < 4; h++) { result.at[h] = r[2 + h]; result.on[h] = r[6 + h]; }
            if (fresh) result.wave.set(r.subarray(16, 296));
            return result;
          }
        };
      },
      // Always recording the last `seconds`; frozen, it loops a part of them. moves are modulation, added on.
      freeze({ seconds = 4, stereo = false } = {}) {
        const self = wasm.freeze_new(sampleRate, seconds, stereo ? 2 : 1), out = pair();
        const result = { left: out.left, right: out.right, on: false, position: 0, length: seconds, semitones: 0, begin: 0, size: 1, head: 0, wave: new Float32Array(200) };
        return {
          run(input, { on = false, position = 0, length = seconds, semitones = 0 } = {}, { position: movePosition = 0, octaves = 0, semitones: moveSemitones = 0 } = {}) {
            const v = at(5);
            [on, position, length, semitones, movePosition, octaves, moveSemitones].forEach((x, i) => { v[i] = number(x); });
            wasm.freeze_set(self);
            at(0).set(input.left); at(1).set(input.right);
            wasm.freeze_run(self, 128);
            out.left.set(at(2)); out.right.set(at(3));
            wasm.freeze_read(self);
            const r = at(5);
            result.on = r[0] >= 0.5;
            [result.position, result.length, result.semitones, result.begin, result.size, result.head] = [r[1], r[2], r[3], r[4], r[5], r[6]];
            result.wave.set(r.subarray(8, 208));
            return result;
          }
        };
      },
      // Three slow chaotic double scrolls, each seen from three sides: x, y and z, -1 to 1.
      sloths(seed = 1) {
        const self = wasm.sloths_new(seed), out = { x: [0, 0, 0], y: [0, 0, 0], z: [0, 0, 0] };
        out.run = (speed = 1.5) => {
          wasm.sloths_run(self, 128, sampleRate, speed);
          const v = at(5);
          for (let k = 0; k < 3; k++) [out.x[k], out.y[k], out.z[k]] = [v[k], v[3 + k], v[6 + k]];
          return out;
        };
        out.kick = () => wasm.sloths_kick(self);
        return out;
      },
      breakup: () => new Block("breakup", { ms: 500 }),
      // The standard modulation: every control with an attenuverter (Lab.withMods), moved by one Lorenz,
      // each a different phase of it. const m = s.mod.run(c, speed 0.001-4, on); then m.value.time is where
      // Time has gone, in its own units, for every modulated control. The page shows it by itself.
      // modulation("rossler") moves them with a Rossler instead: one smooth loop, speed roughly turns a second;
      // m.x and m.y are where it is, -1 to 1.
      modulation(source = "lorenz") {
        const list = modded, n = list.length, rossler = source === "rossler";
        const self = rossler ? wasm.rossler_new() : wasm.lorenz_new();
        if (!rossler) for (let i = 0; i < 4000; i++) wasm.lorenz_run(self, 128, sampleRate, 4, 28);
        const travel = (m, v) => { const p = Math.min(1, Math.max(0, (v - m.min) / (m.max - m.min))); return m.skew === 1 ? p : Math.pow(p, m.skew); };
        const back = (m, t) => m.min + (m.skew === 1 ? t : Math.pow(t, 1 / m.skew)) * (m.max - m.min);
        const out = { value: {}, q: [0, 0, 0, 0], x: 0, y: 0, z: 0, moved: new Array(n).fill(0) };
        out.run = (c, speed = 0.5, on = true) => {
          if (rossler) wasm.rossler_run(self, 128, sampleRate, speed);
          else wasm.lorenz_run(self, 128, sampleRate, speed, 28);
          const v = at(5);
          if (rossler) [out.x, out.y] = [v[0], v[1]];
          else {
            for (let i = 0; i < 4; i++) out.q[i] = v[i];
            [out.x, out.z] = [v[4], v[6]];
          }
          list.forEach((m, k) => {
            const amount = Math.max(-1, Math.min(1, number(c[m.id + "_mod"])));
            v[k] = travel(m, number(c[m.id]));
            v[n + k] = Math.abs(amount) < 0.005 ? 0 : amount;
          });
          (rossler ? wasm.modulate_rossler : wasm.modulate)(self, n, on ? 1 : 0);
          list.forEach((m, k) => { out.moved[k] = v[k]; out.value[m.id] = back(m, v[k]); });
          shown.moved = out.moved.slice();
          return out;
        };
        return out;
      }
    };

    let shown = {}, modded = [];
    const silence = new Float32Array(128);
    registerProcessor("sketch", class extends AudioWorkletProcessor {
      constructor({ processorOptions: { values, blocks, mods = [] } }) {
        super();
        load(blocks);
        this.c = values;
        modded = mods;
        // The standard input stage, when the sketch has Input and Mute: what process() hears.
        if ("input_level" in values) this.inputStage = new Block("input", { db: 0, muted: false });
        this.output = pair();
        this.sinceShown = 0;
        this.peak = { in: [0, 0], out: [0, 0] };
        this.port.onmessage = ({ data: [id, value] }) => { this.c[id] = value; };
        this.attempt(() => { this.state = setup(lab, sampleRate) ?? {}; });
      }
      attempt(what) {
        try { what(); } catch (error) {
          this.broken = true;
          this.port.postMessage({ error: `${error.name}: ${error.message}` });
        }
      }
      process([source], [speaker]) {
        let input = { left: source[0] ?? silence, right: source[1] ?? source[0] ?? silence };
        const output = this.output;
        if (this.inputStage) input = this.inputStage.set({ db: number(this.c.input_level), muted: number(this.c.input_mute) >= 0.5 }).run(input);
        output.left.fill(0); output.right.fill(0);
        if (!this.broken) this.attempt(() => process(this.state, this.c, input, output, 128));
        for (const [side, ch] of [["left", 0], ["right", 1]]) {
          const to = speaker[ch];
          for (let i = 0; i < 128; i++) {
            const v = output[side][i];
            if (!Number.isFinite(v)) {
              if (!this.broken) this.attempt(() => { throw new Error("the sound went to infinity or NaN: look for a feedback above 1 or a divide by 0"); });
              to[i] = 0;
              continue;
            }
            this.peak.out[ch] = Math.max(this.peak.out[ch], Math.abs(v));
            this.peak.in[ch] = Math.max(this.peak.in[ch], Math.abs(input[side][i]));
            to[i] = Math.max(-0.98, Math.min(0.98, v));
          }
        }
        // To the page, 30 times a second.
        if ((this.sinceShown += 128) >= sampleRate / 30) {
          this.sinceShown = 0;
          this.port.postMessage({ shown, peak: this.peak });
          shown = {};
          this.peak = { in: [0, 0], out: [0, 0] };
        }
        return true;
      }
    });
  }

  // A test sound: two bars of plucked notes, so there is always something to hear.
  function riff(context) {
    const rate = context.sampleRate, beat = 0.5, notes = [45, 57, 52, 60, 64, 57, 55, 52, 41, 53, 48, 57, 60, 53, 52, 48];
    const buffer = context.createBuffer(2, Math.round(rate * beat * 8), rate), left = buffer.getChannelData(0), right = buffer.getChannelData(1);
    notes.forEach((note, k) => {
      const hz = 440 * Math.pow(2, (note - 69) / 12), start = Math.round(k * beat / 2 * rate), wide = 0.35 * Math.sin(k * 2.4);
      for (let i = 0; i < rate * 0.6 && start + i < left.length; i++) {
        const t = i / rate, gone = Math.exp(-t * 7) * Math.min(1, t * 400), turn = 2 * Math.PI * hz * t;
        const v = 0.24 * gone * (Math.sin(turn) + 0.5 * Math.sin(2 * turn) * Math.exp(-t * 9) + 0.3 * Math.sin(3 * turn) * Math.exp(-t * 14));
        left[start + i] += v * (1 - wide); right[start + i] += v * (1 + wide);
      }
    });
    return buffer;
  }

  // A test sound for anything that catches or follows the beat: two bars of a breakbeat at 120 BPM, made here (kick,
  // snare with ghost notes, hats), so its hits land exactly on the 16ths. Loops seamlessly.
  function drums(context) {
    const rate = context.sampleRate, sixteenth = 0.125, length = Math.round(rate * sixteenth * 32);
    const buffer = context.createBuffer(2, length, rate), left = buffer.getChannelData(0), right = buffer.getChannelData(1);
    let seed = 22222;
    const noise = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 2147483648 - 1; };
    // Each hit: [16th, kind, loudness]. K kick, S snare, G ghost snare, H closed hat, O open hat.
    const bar = [[0, "K", 1], [2, "K", 0.8], [4, "S", 1], [7, "G", 0.45], [9, "G", 0.5], [10, "K", 0.9], [11, "K", 0.7],
      [12, "S", 1], [15, "G", 0.4]];
    const bar2 = [[0, "K", 1], [2, "K", 0.8], [4, "S", 1], [7, "G", 0.45], [9, "S", 0.7], [10, "K", 0.9], [12, "G", 0.5],
      [14, "S", 1], [15, "O", 0.6]];
    const hits = [...bar, ...bar2.map(([at, kind, loud]) => [at + 16, kind, loud])];
    for (let k = 0; k < 32; k += 2) if (k !== 31) hits.push([k, "H", k % 4 === 0 ? 0.55 : 0.4]);
    for (const [at, kind, loud] of hits) {
      const start = Math.round(at * sixteenth * rate), pan = kind === "H" || kind === "O" ? 0.25 : kind === "K" ? 0 : -0.1;
      const long = { K: 0.45, S: 0.3, G: 0.12, H: 0.06, O: 0.3 }[kind];
      let phase = 0, hp = 0, last = 0;
      for (let i = 0; i < long * rate; i++) {
        const t = i / rate, at2 = (start + i) % length;
        let v = 0;
        if (kind === "K") {
          phase += 2 * Math.PI * (45 + 110 * Math.exp(-t * 28)) / rate;
          v = Math.sin(phase) * Math.exp(-t * 7) + (t < 0.002 ? noise() * 0.5 : 0);
        } else if (kind === "S" || kind === "G") {
          phase += 2 * Math.PI * 185 / rate;
          v = 0.5 * Math.sin(phase) * Math.exp(-t * 30) + 0.7 * noise() * Math.exp(-t * (kind === "G" ? 35 : 18));
        } else {
          const n = noise();
          hp = 0.6 * (hp + n - last);   // only the top of the noise
          last = n;
          v = hp * Math.exp(-t * (kind === "O" ? 9 : 60));
        }
        v *= 0.5 * loud * Math.min(1, t * 2000);
        left[at2] += v * (1 - pan);
        right[at2] += v * (1 + pan);
      }
    }
    return buffer;
  }

  // Another test sound: a made-up voice, in phrases with pauses between them, for anything that
  // listens for speech. One pause in the middle of the first phrase is only 0.8 s.
  function babble(context) {
    const rate = context.sampleRate, buffer = context.createBuffer(1, Math.round(rate * 24), rate), out = buffer.getChannelData(0);
    const vowels = [[730, 1090], [270, 2290], [570, 840], [300, 870], [530, 1840], [660, 1720]];
    // Start, syllables, pitch.
    for (const [from, syllables, hz] of [[0.4, 5, 118], [2.2, 4, 112], [7, 9, 124], [12.6, 3, 105], [17.2, 7, 130]]) {
      let turn = 0, y = [0, 0, 0, 0];
      for (let i = 0; i < syllables * 0.2 * rate; i++) {
        const t = i / rate, k = Math.floor(t / 0.2), in1 = (t % 0.2) / 0.2, along = t / (syllables * 0.2);
        turn += hz * (1.12 - 0.22 * along + 0.04 * Math.sin(k * 2.1)) / rate;
        // Each syllable starts with a little hiss, then a vowel: a buzz through two resonances.
        const loud = Math.pow(Math.sin(Math.PI * Math.min(1, in1 * 1.05)), 0.6), hiss = in1 < 0.16 ? (Math.random() - 0.5) * 0.5 : 0;
        const buzz = (2 * (turn % 1) - 1) * loud, v = vowels[(k * 5 + syllables) % 6];
        let sum = 0;
        for (let f = 0; f < 2; f++) {
          const r = Math.exp(-Math.PI * (70 + 40 * f) / rate), a = 2 * r * Math.cos(2 * Math.PI * v[f] / rate);
          const now = buzz * (1 - r) * 1.6 + a * y[2 * f] - r * r * y[2 * f + 1];
          y[2 * f + 1] = y[2 * f]; y[2 * f] = now;
          sum += now * (f ? 0.6 : 1);
        }
        out[Math.round(from * rate) + i] = Math.tanh(sum * 0.5) * 0.5 + hiss * 0.12;
      }
    }
    return buffer;
  }

  // Controls that a MIDI controller can move: any with a cc, on any channel.
  function midi(controls, say) {
    if (!navigator.requestMIDIAccess) { say("no MIDI in this browser"); return; }
    navigator.requestMIDIAccess().then(access => {
      const before = {};
      const hear = ({ data: [status, cc, value] }) => {
        if ((status & 0xf0) !== 0xb0) return;
        say(`CC ${cc}: ${value}`);
        const pressed = value >= 64 && !(before[cc] >= 64), steps = value === 127 && (before[cc] ?? 0) === 0;
        before[cc] = value;
        for (const c of Object.values(controls)) {
          if (c.cc !== cc) continue;
          const last = c.labels ? c.labels.length - 1 : 1;
          if (c.kind === "toggle") { if (pressed) c.setNormalisedValue(c.isOn() ? 0 : 1); }
          else if (c.kind === "trigger") c.setNormalisedValue(value >= 64 ? 1 : 0);
          else if (c.labels && steps) c.setNormalisedValue(((c.getScaledValue() + 1) % (last + 1)) / last);
          else if (c.labels) { if (value > 0) c.setNormalisedValue(Math.round(value / 127 * last) / last); }
          else c.setNormalisedValue(value === 64 ? 0.5 : value / 127);   // 64 is exactly noon
        }
      };
      const listen = () => {
        const inputs = [...access.inputs.values()];
        inputs.forEach(input => { input.onmidimessage = hear; });
        say(`MIDI: ${inputs.length} in`);
      };
      access.onstatechange = listen;
      listen();
    }, () => say("MIDI not allowed"));
  }

  // Starts the sketch: a bar along the top with the sound source and MIDI, and the sound itself.
  // show(shown, peak), 30 times a second, gets what lab.show sent and the in and out peaks.
  // { test: "voice" } swaps the test riff for a made-up voice, { test: "drums" } for a breakbeat.
  return (controls, show = () => {}, { test = "riff" } = {}) => {
    const bar = document.createElement("div");
    bar.className = "sketch-bar";
    bar.innerHTML = `<button type="button" data-do="riff">&#9654; Test ${test}</button><button type="button" data-do="file">Audio file</button><button type="button" data-do="mic">Mic / interface</button><button type="button" data-do="stop">Stop</button><span data-say="midi"></span><span data-say="error"></span><input type="file" accept="audio/*" hidden>`;
    document.body.appendChild(bar);
    const say = (what, text) => { bar.querySelector(`[data-say="${what}"]`).textContent = text; };
    const file = bar.querySelector("input");
    let context = null, node = null, source = null;

    async function start() {
      if (node) return context.resume();
      context = new AudioContext({ latencyHint: "interactive" });
      const written = document.getElementById("sound").textContent, code = `${written}\n;(${soundThread})();`;
      new Function(written);   // a typing mistake is explained here; the sound thread wouldn't say
      // As a data address: from a page opened off the disk, Chrome won't load a blob here.
      await context.audioWorklet.addModule("data:text/javascript;charset=utf-8," + encodeURIComponent(code));
      const values = Object.fromEntries(Object.entries(controls).map(([id, c]) => [id, c.getScaledValue()]));
      const blocks = Uint8Array.from(atob(window.RUMINATION_SOUND), ch => ch.charCodeAt(0));
      const mods = Object.keys(controls).filter(id => controls[id].mod).map(id => ({ id, ...controls[id].range }));
      node = new AudioWorkletNode(context, "sketch", { outputChannelCount: [2], processorOptions: { values, blocks, mods } });
      node.onprocessorerror = () => say("error", "The sound code stopped. The browser's console says why.");
      node.port.onmessage = ({ data }) => {
        if (data.error) return say("error", data.error);
        if (data.shown.moved) Lab.showMoved(controls, data.shown.moved);
        controls.input_level?.showPeak?.(data.peak.in);
        show(data.shown, data.peak);
      };
      for (const [id, c] of Object.entries(controls)) c.valueChangedEvent.addListener(() => node.port.postMessage([id, c.getScaledValue()]));
      node.connect(context.destination);
      await context.resume();
    }
    function stop() {
      source?.stop?.();
      source?.disconnect();
      source?.mediaStream?.getTracks().forEach(track => track.stop());
      source = null;
    }
    const play = buffer => {
      stop();
      source = context.createBufferSource();
      source.buffer = buffer;
      source.loop = true;
      source.connect(node);
      source.start();
    };
    const lit = which => bar.querySelectorAll("button").forEach(b => b.classList.toggle("active", b.dataset.do === which));
    const run = (which, what) => async () => {
      try { say("error", ""); await start(); await what(); lit(which); } catch (error) { say("error", `${error.name}: ${error.message}`); }
    };
    const on = (which, what) => { bar.querySelector(`[data-do="${which}"]`).onclick = what; };
    on("riff", run("riff", () => play(({ voice: babble, drums }[test] ?? riff)(context))));
    on("file", () => file.click());
    file.onchange = run("file", async () => { if (file.files[0]) play(await context.decodeAudioData(await file.files[0].arrayBuffer())); file.value = ""; });
    on("mic", run("mic", async () => {
      const stream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false } });
      stop();
      source = context.createMediaStreamSource(stream);
      source.connect(node);
    }));
    on("stop", () => { stop(); lit(""); });   // tails ring on
    midi(controls, text => say("midi", text));
  };
})();
