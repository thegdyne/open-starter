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
        view = [0, 1, 2, 3, 4, 5, 6, 7].map(k => new Float32Array(memory, wasm.buffers(k), k === 5 ? 2048 : 128));
      }
      return view[i];
    };
    const pair = () => ({ left: new Float32Array(128), right: new Float32Array(128) });
    const silent = pair();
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
      // Gives its memory back, for a page that swaps parts while it plays. Don't use it after.
      free() { wasm[this.name + "_free"]?.(this.self); }
    }

    const lab = {
      // For a control made with Lab.timedControls: the part's every, a place in Lab.DIVISIONS, or -1 when it is free.
      every: (c, id) => id + "_sync" in c && c[id + "_sync"] < 0.5 ? -1 : places[id + "_note"][Math.round(c[id + "_note"])],
      // A box's lamps (Lab.signals), once a block: way is "in" or "out", and what goes that way { left, right }; or a number, a
      // movement from low to 1 (low 0 is one that rests at 0, and is dark there); or { level }, how bright, 0 to 1, for one already known.
      signal: (id, way, what, low = -1) => {
        const key = id + "_" + way;
        if (typeof what === "number") { const v = (Math.max(low, Math.min(1, what)) - low) / (1 - low); signals[key] = low === 0 && v < 0.01 ? 0 : 0.15 + 0.85 * v; return; }
        if ("level" in what) { signals[key] = what.level; return; }
        let most = 0;
        for (let i = 0; i < 128; i++) most = Math.max(most, Math.abs(what.left[i]), Math.abs(what.right[i]));
        signals[key] = Math.max((signals[key] ?? 0) * 0.985, most < 1e-4 ? 0 : 1 + 20 * Math.log10(most) / 48);
      },
      show: (name, value) => { shown[name] = value; },
      add: (name, value) => { (shown[name] ??= []).push(value); },   // every one of them reaches the page, in a list
      reverb: () => new Block("reverb", { size: 1, decay: 1, preDelayMs: -1, brightness: 0.5, shimmer: 0.4, type: 3, freeze: false }),
      // The playable reverb (Wash.h): size, dense, regen and speed 0-1, tone and index -1 to 1, mix, style 0 limit 1 distort 2 shimmer,
      // change (what the tail does when size or dense moves) 0 blend 1 glide 2 jump, hold.
      wash: () => new Block("wash", { size: 0.5, dense: 0, regen: 0.3, tone: 0, index: 0, speed: 0.5, mix: 0.5, style: 0, change: 1, hold: false }),
      // The complex oscillator (ComplexOscillator.h): hzA, hzB, morph, fold, mod and damp 0-1, way 0 push 1 stack 2 burst, master 0 none
      // 1 A restarts B 2 B restarts A. It takes no sound: run() gives the next block. restart() starts both again, as a note can.
      complex() {
        const b = new Block("complex", { hzA: 110, hzB: 165, morph: 0, fold: 0, mod: 0, damp: 0, way: 0, master: 0 }), run = b.run.bind(b);
        b.run = () => run(silent);
        b.restart = () => wasm.complex_restart(b.self);
        return b;
      },
      // Slow drift with a quick flicker on top (Wander.h): run(speed 0-1, shake 0-1) gives where it is, -1 to 1.
      wander(seed = 1) {
        const self = wasm.wander_new(seed);
        return { run: (speed = 0.4, shake = 0) => wasm.wander_run(self, 128 / sampleRate, speed, shake), free: () => wasm.wander_free(self) };
      },
      // The synth voice (SynthVoice.h): model 0-23, frequency as a MIDI note, harmonics, timbre, morph, decay, colour 0-1. strike(hz, force)
      // plays a note and release() lets it go. Silent until it is struck.
      voice() {
        const b = new Block("voice", { model: 8, frequency: 48, harmonics: 0.5, timbre: 0.5, morph: 0.5, decay: 0.5, colour: 0 });
        const run = b.run.bind(b), nothing = pair(), tell = () => { if (b.changed) { Object.values(b.settings).forEach((v, i) => { at(5)[i] = number(v); }); wasm.voice_set(b.self); b.changed = false; } };
        b.run = () => run(nothing); b.strike = (hz, force = 1) => { tell(); wasm.voice_strike(b.self, hz, force); }; b.release = () => wasm.voice_release(b.self);
        return b;
      },
      // The grain cloud (Grains.h): density 0-1 (0.5 is none, left steady, right by chance), time, size, shape, pitch 0-1 (0.5 as it
      // was), timeRandom -1 to 1, feedback, mix, frozen.
      grains: () => new Block("grains", { density: 0.8, time: 0.25, size: 0.75, shape: 2 / 3, pitch: 0.5, timeRandom: 0, feedback: 0, mix: 1, frozen: false }),
      // The spring tank (SpringTank.h). kick(force) knocks it: 0 a fingertip, 0.5 a knuckle, 1 a good shake.
      spring() {
        const b = new Block("spring", { mix: 0.5, leak: 1, drive: 0, feedback: 0 });
        b.kick = force => wasm.spring_kick(b.self, force);
        return b;
      },
      // One clock for the whole page: run(bpm) once a block, before the parts, gives where the song is in quarter notes. A part whose bpm is 0
      // follows it, so all of them are on the same beat.
      // run(bpm, song): with a song, it follows that instead: { beat, at, bpm }, the beat it is on at a time of the sound's own clock (Lab.midiClock,
      // and heardAt below). It lands there, then leans by a quarter at most to stay there. Under 80 ms past a bar line it starts from the line, so the first note isn't lost.
      clock() {
        wasm.clock_new(sampleRate);
        let beat = null;
        const land = (to, perSecond) => { const bar = 4 * Math.floor(to / 4); return to - bar < 0.08 * perSecond ? bar : to; };
        return { run(bpm, song = null) {
          if (!song) { beat = null; return wasm.clock_run(bpm, 128); }
          const perSecond = song.bpm / 60, step = 128 / sampleRate * perSecond, to = song.beat + (currentTime - song.at) * perSecond;
          if (beat === null || Math.abs(to - beat - step) > 0.1 * perSecond) beat = land(to, perSecond);
          else { beat += step; beat += Math.max(-0.25 * step, Math.min(0.25 * step, 0.01 * (to - beat))); }
          return wasm.clock_follow(song.bpm, beat, 128);
        } };
      },
      // The echoes keep time with bpm when every is into Lab.DIVISIONS; -1 is free, at seconds. seconds() is the time it is going
      // to, and playing() which length that is: one over 3 s is halved until it fits.
      echo() {
        const b = new Block("echo", { seconds: 0.34, feedback: 0.5, pingPong: 0.5, tone: 0.8, flutter: 0.1, hold: false, every: -1, bend: 0, bpm: 120 });
        b.seconds = () => wasm.echo_seconds(b.self);
        b.playing = () => wasm.echo_playing(b.self);
        return b;
      },
      slip: () => new Block("slip", { seconds: 0.08, feedback: 0.3, semitones: 0, tone: 0.8, harmony: 0.6, direction: 0, interval: 4, hold: false }),
      heat: () => new Block("heat", { circuit: 0, drive: 0.5, low: 0, high: 0, mix: 1 }),
      tapeEcho() {
        const b = new Block("tape", { seconds: 0.3, feedback: 0.5, tone: 0.8, lows: 0.55, drive: 0.15, wow: 0.35, flutter: 0.4, wear: 0.35, spring: 0, heads: 4, every: -1, bend: 0, bpm: 120 });
        b.seconds = () => wasm.tape_seconds(b.self);
        b.playing = () => wasm.tape_playing(b.self);
        return b;
      },
      crush: () => new Block("crush", { hz: 8000, bits: 4, hiss: 0, tone: 1, mix: 1 }),
      // hz() says where the cutoff is just now, wherever Follow or a sweep has taken it.
      filter() {
        const b = new Block("filter", { type: 0, hz: 1000, resonance: 0.3, drive: 0, follow: 0, steep: true, mix: 1 });
        b.hz = () => wasm.filter_hz(b.self);
        return b;
      },
      // hz() is where it is set to just now, and sings() whether it would ring with nothing coming in.
      whalesong() {
        const b = new Block("whalesong", { input: 0.5, hz: 400, resonance: 0.6, wild: false, low: 1, band: 0, high: 0, notch: 0 });
        b.hz = () => wasm.whalesong_hz(b.self);
        b.sings = () => wasm.whalesong_sings(b.self) === 1;
        return b;
      },
      dualFilter() {
        const b = new Block("dual", { circuit: 1, drive: 0, type1: 0, type2: 0, hz1: 1000, resonance1: 0.3, hz2: 1000, resonance2: 0.3, track: 0, routing: 0,
          rate1: 6, rate2: 6, sweep1: 0, sweep2: 0, shape: 0, follow: 0, mix: 1, grain: 0, shake: 0, ring: 0, bpm: 120 });
        b.hz = which => wasm.dual_hz(b.self, which);
        b.restart = () => wasm.dual_restart(b.self);   // the clock back to beat 0
        return b;
      },
      // An LFO on its own: at() is where it is, -1 to 1. shape 0 sine 1 triangle 2 ramp 3 square 4 hump 5 random.
      lfo() {
        const b = new Block("lfo", { hz: 1, every: -1, shape: 0, skew: 0, bpm: 120 }), run = b.run.bind(b);
        b.run = () => { run(silent); return b; };
        b.at = () => wasm.lfo_at(b.self);
        b.restart = () => wasm.lfo_restart(b.self);
        return b;
      },
      // Both keep time with bpm when every is into Lab.DIVISIONS; -1 is free, at hz. restart(): the clock back to beat 0.
      chorus() {
        const b = new Block("chorus", { hz: 0.5, cents: 15, spread: 1, mix: 0.5, delayMs: 8, voices: 3, feedback: 0, tone: 1, fast: 0, every: -1, bpm: 120 });
        b.restart = () => wasm.chorus_restart(b.self);
        return b;
      },
      // apart() is how many ms behind the copy is just now; below 0, in front.
      flanger() {
        const b = new Block("flanger", { kind: 0, hz: 0.12, depth: 1, place: 0.5, feedback: 0, flip: false, spread: 0, mix: 0.5, every: -1, shape: 0, bounce: 0, follow: 0, wide: false, bounceHz: 1.5, bpm: 120 });
        b.restart = () => wasm.flanger_restart(b.self);
        b.apart = () => wasm.flanger_apart(b.self);
        return b;
      },
      isolator: () => new Block("isolator", { low: 0, mid: 0, high: 0, killLow: false, killMid: false, killHigh: false, lowHz: 250, highHz: 2500, cutHz: 20 }),
      // reduction() is how many dB it is turning down just now.
      compressor() {
        const b = new Block("compressor", { threshold: -18, ratio: 4, attackMs: 10, release: 0.3, autoRelease: true, knee: 6, cutHz: 0, makeup: 0, autoMakeup: true, mix: 1 });
        b.reduction = () => wasm.compressor_reduction(b.self);
        return b;
      },
      limiter() {
        const b = new Block("limiter", { push: 0, ceiling: -1, release: 0.1 });
        b.reduction = () => wasm.limiter_reduction(b.self);
        return b;
      },
      fold: () => new Block("fold", { amount: 0.5, offset: 0, mix: 1 }),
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
      // snap starts the loop on the nearest hit, sensitivity (0 to 1) is to hits, restart sends the playhead back to
      // the loop's start; result.hit says a hit was heard in this block. fromNewest measures Position from the newest
      // sound. sizeOfRoom: length is 0 to 1, the part of what lies from Position to the newest sound. clear (for one
      // block, like a button's press) empties the buffer: a loop playing fades out, and it stays unfrozen until on is
      // false again. About 30 times a second: result.wave, the whole buffer in 800 peaks, and result.zoom, 800 peaks
      // from result.zoomFrom to result.zoomTo of it: closeUp [from, to], or around the loop.
      freeze({ seconds = 4, stereo = false } = {}) {
        const self = wasm.freeze_new(sampleRate, seconds, stereo ? 2 : 1), out = pair();
        const result = { left: out.left, right: out.right, on: false, position: 0, length: seconds, semitones: 0, begin: 0, size: 1, head: 0, hit: false, wave: new Float32Array(800), zoom: new Float32Array(800), zoomFrom: 0, zoomTo: 1 };
        let block = 0;
        return {
          run(input, { on = false, position = 0, length = seconds, semitones = 0, snap = false, sensitivity = 0.5, restart = false, fromNewest = false, clear = false, sizeOfRoom = false, closeUp = null } = {}, { position: movePosition = 0, octaves = 0, semitones: moveSemitones = 0 } = {}) {
            const v = at(5);
            [on, position, length, semitones, movePosition, octaves, moveSemitones, snap, sensitivity, restart, fromNewest, clear, sizeOfRoom].forEach((x, i) => { v[i] = number(x); });
            wasm.freeze_set(self);
            at(0).set(input.left); at(1).set(input.right);
            wasm.freeze_run(self, 128);
            out.left.set(at(2)); out.right.set(at(3));
            const pictures = block++ % 12 === 0;
            const w = at(5);
            [w[13], w[14], w[15]] = [number(pictures), closeUp ? closeUp[0] : -1, closeUp ? closeUp[1] : 1];
            wasm.freeze_read(self);
            const r = at(5);
            result.on = r[0] >= 0.5;
            [result.position, result.length, result.semitones, result.begin, result.size, result.head] = [r[1], r[2], r[3], r[4], r[5], r[6]];
            result.hit = r[7] >= 0.5;
            if (pictures) {
              [result.zoomFrom, result.zoomTo] = [r[8], r[9]];
              result.wave.set(r.subarray(16, 816));
              result.zoom.set(r.subarray(816, 1616));
            }
            return result;
          }
        };
      },
      // One buffer, always recording up to 10 minutes, and windows into it played in grains (Hold Music). Each
      // block: s.buffer.run(input, { on, clear }) records it (clear for one block, like a button's press, forgets
      // everything; it stays unfrozen until on is false again); then each window's run({ position 0-1, size 0-1 (of
      // what lies from Position to the newest sound), semitones, speed -2 to 2 (1 as recorded, 0 holds a spot, below 0
      // backwards), playing (its transport: off fades it out, on again starts it from its start), grains (off: a
      // stretch that sounds like the sound, hits once and sharp; on: grains of grain's length, seconds 0.01-0.5, with
      // cloud, shimmer and width 0-1, all clean at 0), slices (0, or how many equal parts), off (an array of the
      // slices turned off, by number from 0) restarts (add 1 to send it back to its start: RTZ) and locks
      // (each slice's own settings, up to 16: { chance 0-1, semitones, level 0-1, reverse, retrig 1-8, nudge -0.5 to 0.5 of
      // a slice, send 0-1, and Vary: pitchVary 0-12, levelVary, retrigVary, nudgeVary 0-0.25, sendVary, reverseVary }), beat (samples in a beat: Size is whole beats; 0 free), clock (beats since the song began: the
      // playhead follows it; below 0 free) and send (0-1, unsliced) }) gives its left, right, sent (each slice's Send
      // of it, { left, right }, for an effect) and begin, size, head for Lab.waveBox. Windows play only while it is frozen. s.buffer.pictures(closeUp [from, to], whole [from, to]) gives wave (800 peaks of
      // whole, all of it unless asked), zoom (800 from the sound itself, of closeUp), on and recorded (seconds): call it
      // about 30 times a second, not every block. Places are parts of the whole buffer, 0 the oldest.
      buffer({ seconds = 600, stereo = true } = {}) {
        const self = wasm.buffer_new(sampleRate, seconds, stereo ? 2 : 1);
        const picture = { wave: new Float32Array(800), zoom: new Float32Array(800), from: 0, to: 1, wholeFrom: 0, wholeTo: 1, on: false, recorded: 0 };
        const part = x => Math.max(0, Math.min(1, x));
        let seeds = 0;
        return {
          run(input, { on = false, clear = false } = {}) {
            const v = at(5);
            v[0] = number(on); v[1] = number(clear);
            wasm.buffer_set(self);
            at(0).set(input.left); at(1).set(input.right);
            wasm.buffer_run(self, 128);
          },
          window() {
            const w = wasm.window_new(sampleRate, ++seeds), out = pair(), sent = pair();
            const result = { left: out.left, right: out.right, sent, begin: 0, size: 1, head: 0 };
            return {
              run({ position = 0, size = 1, semitones = 0, speed = 1, grain = 0.1, playing = true, grains = false,
                    cloud = 0, shimmer = 0, width = 0, slices = 0, off = [], restarts = 0, locks = [], beat = 0, clock = -1, send = 0 } = {}) {
                const v = at(5);
                [position, size, semitones, speed, grain, playing, grains, cloud, shimmer, width, slices].forEach((x, i) => { v[i] = number(x); });
                let bits = 0;
                for (const k of off) if (k >= 0 && k < 32) bits |= 1 << k;
                v[11] = bits & 0xffff;
                v[12] = (bits >>> 16) & 0xffff;
                v[13] = restarts;
                v[14] = beat;
                v[15] = clock;
                v[16] = send;
                for (let k = 0; k < 16; k++) {
                  const s = locks[k] || {};
                  v.set([s.chance ?? 1, s.semitones ?? 0, s.level ?? 1, s.reverse ? 1 : 0, s.retrig ?? 1, s.nudge ?? 0, s.send ?? 0,
                         s.pitchVary ?? 0, s.levelVary ?? 0, s.retrigVary ?? 0, s.nudgeVary ?? 0, s.sendVary ?? 0, s.reverseVary ?? 0], 20 + 13 * k);
                }
                wasm.window_set(w, self);
                wasm.window_run(w, self, 128);
                out.left.set(at(2)); out.right.set(at(3));
                sent.left.set(at(6)); sent.right.set(at(7));
                wasm.window_read(w, self);
                const r = at(5);
                [result.begin, result.size, result.head] = [r[0], r[1], r[2]];
                return result;
              }
            };
          },
          pictures([from, to] = [0, 1], [wholeFrom, wholeTo] = [0, 1]) {
            const v = at(5);
            [v[0], v[1], v[2], v[3]] = [wholeFrom, wholeTo, from, to];
            wasm.buffer_read(self);
            const r = at(5);
            picture.wave.set(r.subarray(16, 816));
            picture.zoom.set(r.subarray(816, 1616));
            [picture.from, picture.to, picture.wholeFrom, picture.wholeTo] = [part(from), part(to), part(wholeFrom), part(wholeTo)];
            [picture.on, picture.recorded] = [r[0] >= 0.5, r[1]];
            return picture;
          }
        };
      },
      // The slice deck (Deck.h): Hold Music's sound whole. One buffer, one window cut into slices, its Level, Pan and
      // FX Send, the slices' sends, the Space, Balance with the input and the ceiling. Each block:
      // s.deck.run(input, { record, play, reverse, rtz, eject (held while pressed), free, tempo, sync, hostPlaying,
      // hostBpm, hostBeats, position, size, pitch, speed, grain, pan, level, send, slices (0, 2, 4, 8, 16), off (slice
      // numbers), locks (as a window's), spaceType (1 Room .. 7 Space), spaceSize, spaceDecay, spaceTone, spaceReturn,
      // balance }) gives left, right and reading { begin, size, head, heard, frozen, recorded, beat, following, bpm,
      // speed, ejects }. s.deck.pictures(closeUp, whole) as a buffer's. The behaviour: the library README, The slice deck.
      deck({ seconds = 600 } = {}) {
        const self = wasm.deck_new(sampleRate, seconds), tape = wasm.deck_tape(self), out = pair();
        const reading = { begin: 0, size: 1, head: 0, heard: false, frozen: false, recorded: 0, beat: false, following: false, bpm: 120, speed: 1, ejects: 0 };
        const result = { left: out.left, right: out.right, reading };
        const picture = { wave: new Float32Array(800), zoom: new Float32Array(800), from: 0, to: 1, wholeFrom: 0, wholeTo: 1, on: false, recorded: 0 };
        const part = x => Math.max(0, Math.min(1, x));
        return {
          run(input, { record = true, play = false, reverse = false, rtz = false, eject = false, free = false, tempo = 120, sync = true,
                hostPlaying = false, hostBpm = 120, hostBeats = 0, position = 0, size = 1, pitch = 0, speed = 1, grain = 0.0427, pan = 0,
                level = 1, send = 0, slices = 0, off = [], locks = [], spaceType = 3, spaceSize = 1.15, spaceDecay = 1.6, spaceTone = 0.5,
                spaceReturn = 1, balance = 0.5 } = {}) {
            const v = at(5);
            let bits = 0;
            for (const k of off) if (k >= 0 && k < 32) bits |= 1 << k;
            [record, play, reverse, rtz, eject, free, tempo, sync, hostPlaying, hostBpm, hostBeats, position, size, pitch, speed, grain,
             pan, level, send, slices, bits & 0xffff, (bits >>> 16) & 0xffff, spaceType, spaceSize, spaceDecay, spaceTone, spaceReturn,
             balance].forEach((x, i) => { v[i] = number(x); });
            for (let k = 0; k < 16; k++) {
              const s = locks[k] || {};
              v.set([s.chance ?? 1, s.semitones ?? 0, s.level ?? 1, s.reverse ? 1 : 0, s.retrig ?? 1, s.nudge ?? 0, s.send ?? 0,
                     s.pitchVary ?? 0, s.levelVary ?? 0, s.retrigVary ?? 0, s.nudgeVary ?? 0, s.sendVary ?? 0, s.reverseVary ?? 0], 40 + 13 * k);
            }
            wasm.deck_set(self);
            at(0).set(input.left); at(1).set(input.right);
            wasm.deck_run(self, 128);
            out.left.set(at(2)); out.right.set(at(3));
            wasm.deck_read(self);
            const r = at(5);
            [reading.begin, reading.size, reading.head] = [r[0], r[1], r[2]];
            [reading.heard, reading.frozen, reading.recorded, reading.beat, reading.following] = [r[3] >= 0.5, r[4] >= 0.5, r[5], r[6] >= 0.5, r[7] >= 0.5];
            [reading.bpm, reading.speed, reading.ejects] = [r[8], r[9], r[10]];
            return result;
          },
          pictures([from, to] = [0, 1], [wholeFrom, wholeTo] = [0, 1]) {
            const v = at(5);
            [v[0], v[1], v[2], v[3]] = [wholeFrom, wholeTo, from, to];
            wasm.buffer_read(tape);
            const r = at(5);
            picture.wave.set(r.subarray(16, 816));
            picture.zoom.set(r.subarray(816, 1616));
            [picture.from, picture.to, picture.wholeFrom, picture.wholeTo] = [part(from), part(to), part(wholeFrom), part(wholeTo)];
            [picture.on, picture.recorded] = [r[0] >= 0.5, r[1]];
            return picture;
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
      // matrix-mixer.html's sound (matrix-mixer.h). settings: in sound.cc's order, at mixer_run.
      matrixMixer() {
        const self = wasm.mixer_new(sampleRate), out = pair();
        out.run = (input, settings) => {
          settings.forEach((x, i) => { at(5)[i] = number(x); });
          at(0).set(input.left); at(1).set(input.right);
          wasm.mixer_run(self, 128);
          out.left.set(at(2)); out.right.set(at(3));
          const v = at(5);
          let from = 0;
          const next = n => [...v.subarray(from, from += n)];
          [out.loud, out.turned, out.places, out.moving] = [next(4), next(4), next(27), next(8)];
          out.lfos = [0, 1].map(() => { const [place, hz] = next(2); return { place, hz, picture: next(128) }; });
          const [place, hears] = next(2);
          out.envelope = { place, hears, picture: next(128) };
          out.entering = next(4);
          out.sends = next(16);
          return out;
        };
        return out;
      },
      // The melody player (Melody.h), which gives notes and no sound, on a clock of its own: a sketch has no host. set({ seed 0 to 1048575,
      // style 0 Riffs 1 Rolling, part 0 Question 1 Answer 2 Both, key 0-11 from C, scale 0 Mixolydian 1 Dorian 2 Minor 3 Phrygian,
      // octave, busy, change 0-1, repeat, bars 1-2, rest 0-7, bpm }); play(on), from the song's top; dice() gives the next seed. run() gives
      // events, each { isOn, at (samples into the block), midi, hz, force 0-1 }, beat (the song, in quarter notes, always moving), playing,
      // place (0 to 8, in quarter notes) and restsFor (bars until it is back). line() is its notes now, { beat, midi, isOwn }, to draw.
      melody(seed = 1) {
        const self = wasm.melody_new(sampleRate, seed), out = { events: [], beat: 0, playing: false, place: 0, restsFor: 0 };
        const settings = { style: 0, part: 0, key: 9, scale: 2, octave: -1, busy: 0.5, change: 0, repeat: true, bars: 2, rest: 0, bpm: 120 };
        let riff = 1, changed = true;
        return {
          set(more) {
            for (const key in more) {
              if (key === "seed") { if (riff !== more.seed) { riff = more.seed; changed = true; } continue; }
              if (!(key in settings)) throw new Error(`melody has no setting called "${key}". It has: seed, ${Object.keys(settings).join(", ")}`);
              if (settings[key] !== more[key]) { settings[key] = more[key]; changed = true; }
            }
            if (changed) { Object.values(settings).forEach((v, i) => { at(5)[i] = number(v); }); wasm.melody_set(self, riff >>> 0); changed = false; }
            return this;
          },
          free: () => wasm.melody_free(self),
          play(on) { wasm.melody_play(self, on ? 1 : 0); return this; },
          dice: () => wasm.melody_throw(self) >>> 0,
          line() { const n = wasm.melody_line(self), v = at(5); return Array.from({ length: n }, (_, i) => ({ beat: v[3 * i], midi: v[3 * i + 1], isOwn: v[3 * i + 2] > 0.5 })); },
          run() {
            wasm.melody_run(self, 128);
            const v = at(5);
            out.beat = v[0]; out.playing = v[1] > 0.5; out.place = v[2]; out.restsFor = v[3];
            out.events = Array.from({ length: v[4] }, (_, i) => { const e = 5 + 4 * i; return { isOn: v[e] > 0.5, at: v[e + 1], midi: v[e + 2], hz: 440 * 2 ** ((v[e + 2] - 69) / 12), force: v[e + 3] }; });
            return out;
          }
        };
      },
      // The three delays, in a ring (delay-no-more-3.h). run (input, values): for each delay its ms, feedback, back, pass, in and level, then
      // Grit, Width, Mix, Chip and Faults. ms is where each one's time has got to, loud how loud it is, and pace how fast its chip's clock runs.
      delayNoMore3() {
        const self = wasm.dnm3_new(sampleRate), out = pair();
        out.run = (input, list) => {
          list.forEach((v, i) => { at(5)[i] = number(v); });
          at(0).set(input.left); at(1).set(input.right);
          wasm.dnm3_run(self, 128);
          out.left.set(at(2)); out.right.set(at(3));
          out.ms = Array.from(at(5).slice(0, 3)); out.loud = Array.from(at(5).slice(3, 6)); out.pace = Array.from(at(5).slice(6, 9));
          return out;
        };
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

    let shown = {}, modded = [], places = {};
    const signals = {};   // how bright each box's lamps are
    const silence = new Float32Array(128);
    registerProcessor("sketch", class extends AudioWorkletProcessor {
      constructor({ processorOptions: { values, blocks, mods = [], places: lengths = {} } }) {
        super();
        load(blocks);
        this.c = values;
        modded = mods;
        places = lengths;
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
          for (const any in signals) { shown.signals = { ...signals }; break; }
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

  // A test sound for anything that catches or follows the beat: two bars of a slow, heavy trip-hop beat at 90 BPM,
  // made here. A deep kick with a round body, a snare with a short room, 808-style metal hats, MPC swing (58%) on the
  // 16ths and ghost notes, all through a little warm saturation. Every beat lands exactly on the grid; it loops seamlessly.
  function drums(context) {
    const rate = context.sampleRate, bpm = 90, sixteenth = 60 / bpm / 4, length = Math.round(rate * sixteenth * 32);
    const buffer = context.createBuffer(2, length, rate), left = buffer.getChannelData(0), right = buffer.getChannelData(1);
    let seed = 90901;
    const noise = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 2147483648 - 1; };
    // RBJ biquads: "low", "high" or "band", run one sample at a time.
    const biquad = (type, hz, q) => {
      const w = 2 * Math.PI * hz / rate, cos = Math.cos(w), alpha = Math.sin(w) / (2 * q);
      const b = type === "low" ? [(1 - cos) / 2, 1 - cos, (1 - cos) / 2] : type === "high" ? [(1 + cos) / 2, -(1 + cos), (1 + cos) / 2] : [alpha, 0, -alpha];
      const a0 = 1 + alpha, a1 = -2 * cos / a0, a2 = (1 - alpha) / a0, b0 = b[0] / a0, b1 = b[1] / a0, b2 = b[2] / a0;
      let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
      return x => { const y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; };
    };
    const kick = new Float32Array(length), snare = new Float32Array(length), hats = new Float32Array(length);
    const add = (into, start, seconds, voice) => {
      for (let i = 0; i < seconds * rate; i++) into[(start + i) % length] += voice(i / rate);
    };

    // Each hit: [16th, kind, loudness]. K kick, S snare, G ghost snare, H closed hat, O open hat.
    const hits = [
      [0, "K", 1], [3, "K", 0.55], [4, "S", 1], [7, "G", 0.3], [10, "K", 0.85], [12, "S", 1], [14, "G", 0.25], [15, "K", 0.5],
      [16, "K", 1], [20, "S", 1], [22, "K", 0.7], [23, "G", 0.3], [25, "G", 0.25], [26, "K", 0.9], [28, "S", 1], [31, "G", 0.35]];
    for (let k = 0; k < 32; k++) {
      if (k === 30) hits.push([k, "O", 0.6]);
      else if (k % 2 === 0) hits.push([k, "H", k % 4 === 0 ? 0.7 : 0.5]);
      else if (k % 4 === 3 && k !== 31) hits.push([k, "H", 0.28]);
    }

    for (const [step, kind, loud] of hits) {
      // MPC swing: every second 16th a little late. Beats and 8ths stay exactly on the grid.
      const start = Math.round((step + (step % 2 ? 0.16 : 0)) * sixteenth * rate), vary = 1 + 0.06 * noise();
      if (kind === "K") {
        let phase = 0;
        const click = biquad("low", 3500, 0.7);
        add(kick, start, 0.7, t => {
          phase += 2 * Math.PI * (52 + 95 * Math.exp(-t * 32) + 40 * Math.exp(-t * 180)) / rate;
          const body = Math.sin(phase) * (0.7 * Math.exp(-t * 7.5) + 0.3 * Math.exp(-t * 16));
          return loud * vary * (Math.tanh(1.8 * body) / Math.tanh(1.8) + (t < 0.004 ? 0.35 * click(noise()) * (1 - t / 0.004) : 0));
        });
      } else if (kind === "S" || kind === "G") {
        let p1 = 0, p2 = 0;
        const crack = biquad("band", 1900, 0.6), low = biquad("high", 350, 0.7), top = biquad("low", 9000, 0.7), ghost = kind === "G";
        add(snare, start, ghost ? 0.18 : 0.45, t => {
          p1 += 2 * Math.PI * 186 / rate;
          p2 += 2 * Math.PI * 331 / rate;
          const tone = (0.55 * Math.sin(p1) + 0.3 * Math.sin(p2)) * Math.exp(-t * 26);
          const rattle = top(low(crack(noise()))) * 2.2 * Math.exp(-t * (ghost ? 30 : 13));
          return loud * vary * (tone + rattle) * Math.min(1, t * 3000);
        });
      } else {
        // 808-style metal: six square waves an odd distance apart, only the top of them, and a little air.
        const freqs = [205.3, 304.4, 369.6, 522.7, 540, 800].map(f => f * 1.38), phases = freqs.map(() => 0);
        const hp1 = biquad("high", 7200, 0.7), hp2 = biquad("high", 7200, 0.7), band = biquad("band", 10500, 1.1), air = biquad("high", 9000, 0.7);
        const open = kind === "O";
        add(hats, start, open ? 0.45 : 0.09, t => {
          let metal = 0;
          for (let j = 0; j < 6; j++) { phases[j] += freqs[j] / rate; metal += (phases[j] % 1) < 0.5 ? 1 : -1; }
          const shaped = band(hp2(hp1(metal / 6))) + 0.35 * air(noise());
          return loud * vary * 0.9 * shaped * Math.exp(-t * (open ? 7 : 55)) * Math.min(1, t * 4000);
        });
      }
    }

    // A short room on the snare: a few early reflections, darker as they go, spread left and right.
    const roomL = [[0.011, 0.32], [0.023, 0.22], [0.037, 0.15], [0.052, 0.1]], roomR = [[0.014, 0.3], [0.019, 0.24], [0.043, 0.14], [0.058, 0.09]];
    const dark = [biquad("low", 4500, 0.7), biquad("low", 4500, 0.7)];
    for (let i = 0; i < length; i++) {
      const tap = (taps, side) => dark[side](taps.reduce((sum, [s, g]) => sum + g * snare[(i - Math.round(s * rate) + length) % length], 0));
      const k = kick[i], s = snare[i], h = hats[i];
      const l = 0.95 * k + 0.8 * s + tap(roomL, 0) + 0.55 * h * 0.8;
      const r = 0.95 * k + 0.8 * s + tap(roomR, 1) + 0.55 * h * 1.2;
      // Warm glue: a touch of saturation over the whole kit.
      left[i] = Math.tanh(1.3 * l) * 0.72;
      right[i] = Math.tanh(1.3 * r) * 0.72;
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
      const before = {}, apart = new Set();
      // FINE (CC 99, the control "fine"): held, knobs move from where they are by a twelfth of what the controller's
      // knob did, as the plugin does (engine/MidiLearn.h). Let go, a knob that was moved finely carries on from where it
      // is at full speed until the controller's knob reaches an end, so nothing jumps.
      const fineBy = 12, fine = controls.fine;
      const hear = ({ data: [status, cc, value] }) => {
        if ((status & 0xf0) !== 0xb0) return;
        say(`CC ${cc}: ${value}`);
        const pressed = value >= 64 && !(before[cc] >= 64), steps = value === 127 && (before[cc] ?? 0) === 0;
        const previous = before[cc];
        before[cc] = value;
        if (fine && cc === fine.cc) { fine.setNormalisedValue(value >= 64 ? 1 : 0); return; }
        const finely = fine?.isOn() ?? false;
        for (const c of Object.values(controls)) {
          if (c.cc !== cc) continue;
          if (!c.kind || c.kind === "continuous") {
            if (!finely && (!apart.has(c) || value === 0 || value === 127)) {
              apart.delete(c);
              c.setNormalisedValue(value === 64 ? 0.5 : value / 127);   // 64 is exactly noon
            } else {
              apart.add(c);
              if (previous !== undefined) c.setNormalisedValue(Math.min(1, Math.max(0, c.getNormalisedValue() + (value - previous) / 127 / (finely ? fineBy : 1))));
            }
            continue;
          }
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
  // { test: "voice" } swaps the test riff for a made-up voice, { test: "drums" } for a breakbeat. A list gives a button
  // for each: { test: ["riff", "drums"] }.
  return (controls, show = () => {}, { test = "riff" } = {}) => {
    const tests = [test].flat();
    const bar = document.createElement("div");
    bar.className = "sketch-bar";
    bar.innerHTML = `${tests.map(name => `<button type="button" data-do="test-${name}">&#9654; Test ${name}</button>`).join("")}<button type="button" data-do="file">Audio file</button><button type="button" data-do="mic">Mic / interface</button><button type="button" data-do="stop">Stop</button><span data-say="midi"></span><span data-say="error"></span><input type="file" accept="audio/*" hidden>`;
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
      const places = Object.fromEntries(Object.entries(controls).filter(([, c]) => c.places).map(([id, c]) => [id, c.places]));
      node = new AudioWorkletNode(context, "sketch", { outputChannelCount: [2], processorOptions: { values, blocks, mods, places } });
      node.onprocessorerror = () => say("error", "The sound code stopped. The browser's console says why.");
      node.port.onmessage = ({ data }) => {
        if (data.error) return say("error", data.error);
        if (data.shown.signals) Lab.showSignals(data.shown.signals);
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
    for (const name of tests) on("test-" + name, run("test-" + name, () => play(({ voice: babble, drums }[name] ?? riff)(context))));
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
    // When what the sound makes at 0 on its own clock is heard, on the page's (ms): the average of the last few seconds, as each reading is a few ms
    // out. A gap in the sound moves it, and then it starts again.
    let readings = [], strays = 0;
    function zeroHeard() {
      if (!node || context.state !== "running") return null;
      const { contextTime = 0, performanceTime = 0 } = context.getOutputTimestamp?.() ?? {};
      const zero = contextTime > 0 && performanceTime > 0 ? performanceTime - 1000 * contextTime : performance.now() - 1000 * (context.currentTime - (context.outputLatency || context.baseLatency || 0));
      const mean = () => readings.reduce((sum, r) => sum + r, 0) / readings.length;
      if (readings.length > 10 && Math.abs(zero - mean()) > 25) { if (++strays < 6) return mean(); readings = []; }
      strays = 0; readings.push(zero); if (readings.length > 200) readings.shift();
      return mean();
    }
    // heardAt(ms): the time on the sound's own clock, in seconds, of what is heard at a time of the page's; null with the sound off. tell(id, value)
    // puts anything in the c that process() sees.
    const heardAt = ms => { const zero = zeroHeard(); return zero === null ? null : (ms - zero) / 1000; }, tell = (id, value) => node?.port.postMessage([id, value]);
    // start(): switches the sound on with nothing coming in, for a sketch with a Play button of its own. Call it from a click.
    return { heardAt, tell, start: async () => { try { say("error", ""); await start(); } catch (error) { say("error", `${error.name}: ${error.message}`); } } };
  };
})();

// Follows MIDI clock from anything that sends it: 24 ticks a quarter note, Start, Stop, Continue, and Song Position. const clock = Lab.midiClock();
// give hear() every MIDI message (it says whether it was one of these). following(now) says whether there is a song to follow, bpm is its tempo, and
// beatAt(ms) where it is in quarter notes, at a time of performance.now()'s.
// Song Position may come while it plays, just before the tick it names: opened in the middle of a song, that is how bar 1 is found. It counts 1024 bars and
// goes round. The tempo and place are the line through the last 192 ticks at most, so one late tick moves nothing; ticks that agree on another line start a new one.
// Each port is followed by itself, and the first to play is the boss until it stops, so a machine that only ticks is no trouble.
Lab.midiClock = () => {
  const PER_BEAT = 24, ROUND = 16384 * 6, MOST = 192, LEAST = 3, AGREE = 4, STRAY = 3, GONE = 500;   // the last two in ms
  // The line through some ticks { i, t }: when tick 0 was, and how long one lasts.
  const lineOf = list => {
    const n = list.length, mi = list.reduce((s, k) => s + k.i, 0) / n, mt = list.reduce((s, k) => s + k.t, 0) / n;
    let over = 0, under = 0; for (const { i, t } of list) { over += (i - mi) * (t - mt); under += (i - mi) ** 2; }
    const each = over / under; return { each, zero: mt - each * mi };
  };
  const isTempo = each => each > 60000 / 300 / PER_BEAT && each < 60000 / 20 / PER_BEAT;
  const isStraight = (list, { each, zero }) => isTempo(each) && list.every(k => Math.abs(k.t - zero - each * k.i) < STRAY / 2);
  function follower() {
    let i = 0, last = -1e9, line = null, ticks = [], strays = [], shift = null, playing = false, stopped = false, tempo = 0, toldAt = 0, asked = false;   // asked: told to play or where, and no tick yet
    const settle = () => {
      if (ticks.length < LEAST) return;
      line = lineOf(ticks);
      if (!isTempo(line.each)) { line = null; ticks = ticks.slice(-1); return; }
      // Told in steps, as an echo in time would waver with every hair's breadth.
      const bpm = 60000 / PER_BEAT / line.each, n = ticks.length;
      if (!tempo || Math.abs(bpm / tempo - 1) > (n >= 8 ? 0.0005 : 0.02) || n >= 2 * toldAt) { tempo = bpm; toldAt = n; }
    };
    const forget = () => { line = null; ticks = []; strays = []; tempo = toldAt = 0; };
    return {
      tick(t) {
        if (t - last > GONE) { forget(); if (!stopped && !asked) { playing = false; shift = null; } }
        last = t; asked = false;
        const k = { i: i++, t };
        if (line && Math.abs(t - line.zero - line.each * k.i) > STRAY) {
          strays.push(k); if (strays.length > 24) strays.shift();
          const some = strays.slice(-AGREE);
          if (some.length === AGREE && (isStraight(some, lineOf(some)) || strays.length === 24)) { ticks = some; strays = []; toldAt = 4; settle(); }
          return;
        }
        strays = []; ticks.push(k); if (ticks.length > MOST) ticks.shift();
        settle();
      },
      start() { asked = true; shift = -i; playing = true; stopped = false; },
      go() { asked = true; shift ??= -i; playing = true; stopped = false; },
      stop() { playing = false; stopped = true; },
      // The place of the next tick. Nearest to where it should be, as the count goes round.
      place(sixteenths) {
        const to = 6 * sixteenths; asked = true;
        if (shift === null) shift = to - i;
        else { const off = to - (i + shift); shift += off - ROUND * Math.round(off / ROUND); }
        if (!stopped) playing = true;
      },
      get playing() { return playing; },
      following: now => playing && shift !== null && line !== null && now - last < GONE,
      gone: now => now - last >= GONE,
      get bpm() { return tempo; },
      beatAt: ms => ((ms - line.zero) / line.each + shift) / PER_BEAT
    };
  }
  const ports = new Map(); let boss = null;
  return {
    hear({ data: [status, low = 0, high = 0], timeStamp, target }) {
      if (![0xf2, 0xf8, 0xfa, 0xfb, 0xfc].includes(status)) return false;
      const name = target?.id ?? "", one = ports.get(name) ?? ports.set(name, follower()).get(name), t = timeStamp || performance.now();
      if (status === 0xf8) one.tick(t); else if (status === 0xf2) one.place(low + 128 * high); else if (status === 0xfa) one.start(); else if (status === 0xfb) one.go(); else one.stop();
      if (one.playing && !one.gone(t) && (!boss?.playing || boss.gone(t))) boss = one;
      return true;
    },
    following: (now = performance.now()) => boss?.following(now) ?? false,
    get bpm() { return boss?.bpm ?? 0; },
    beatAt: ms => boss.beatAt(ms)
  };
};
