// Plays made-up MIDI clocks to Lab.midiClock and to a page's clock and Melody (lab.clock), as the sound thread runs them, and says how far off the beat they are.
// node check-clock.js
const fs = require("fs"), path = require("path"), RATE = 48000, HEARD = 20;   // HEARD: ms from made to heard
const page = fs.readFileSync(path.join(__dirname, "lab-sketch.js"), "utf8");
globalThis.window = {}; globalThis.Lab = {};
(0, eval)(page); (0, eval)(fs.readFileSync(path.join(__dirname, "sound.js"), "utf8"));
const bytes = Uint8Array.from(Buffer.from(window.RUMINATION_SOUND, "base64"));
const thread = page.match(/function soundThread\(\) \{[\s\S]*?\n  \}\n/)[0];
let Sketch = null, made = null;
globalThis.currentTime = 0;
new Function("sampleRate", "registerProcessor", "AudioWorkletProcessor", "give", `
  function setup(lab) { return { clock: lab.clock(), melody: lab.melody().set({ seed: 247, style: 1, octave: 0, bpm: 0 }).play(true), echo: lab.echo().set({ every: 6, bpm: 0 }) }; }
  function process(s, c, input) { const beat = s.clock.run(c.tempo, c.drums), notes = s.melody.run().events.filter(e => e.isOn).map(e => e.at); s.echo.run(input); give({ beat, notes, echo: s.echo.seconds() }); }
  (${thread.trim()})();`)(RATE, (_, C) => { Sketch = C; }, class { constructor() { this.port = { postMessage(m) { if (m.error) throw new Error(m.error); } }; } }, m => { made = m; });

let seed = 1; const chance = () => (seed = (seed * 1664525 + 1013904223) >>> 0) / 4294967296;
// A player: tempi [[from beat, bpm]], ticks of lead-in, up to `jitter` ms late, some later still. Song Position at every bar, Start straight after the last tick of the lead-in.
function player({ tempi, beats, lead = 24, jitter = 1, late = {}, stop = true }) {
  const messages = [], line = []; let t = 1300;
  const bpmAt = b => tempi.filter(([from]) => b >= from - 1e-9).at(-1)?.[1] ?? tempi[0][1];
  for (let i = -lead; i < beats * 24; i++) {
    if (i === 0) messages.push({ t: t - (lead ? 18 : 0.5), data: [0xfa] });
    else if (i > 0 && i % 96 === 0) { const s = (i / 6) % 16384; messages.push({ t: t - 0.5, data: [0xf2, s & 127, s >> 7] }); }
    line.push([t, i / 24]); messages.push({ t: t + jitter * chance() + (late[i] ?? 0), data: [0xf8] });
    t += 60000 / bpmAt(i / 24) / 24;
  }
  if (stop) messages.push({ t, data: [0xfc] });
  for (let i = 1; i < messages.length; i++) messages[i].t = Math.max(messages[i].t, messages[i - 1].t + 0.01);   // a port keeps its order
  let k = 0;
  const beatAt = w => { if (w <= line[0][0] || w >= line.at(-1)[0]) return null; if (line[k][0] > w) k = 0; while (line[k + 1][0] <= w) k++; const [a, x] = line[k], [b, y] = line[k + 1]; return x + (y - x) * (w - a) / (b - a); };
  return { messages, beatAt, from: line[lead][0], end: t };
}
function listen(messages, end, { from = 0 } = {}) {
  const clock = Lab.midiClock(), out = []; currentTime = 0;
  const sketch = new Sketch({ processorOptions: { values: { tempo: 117 }, blocks: bytes } }), quiet = [[new Float32Array(128)]], speaker = [[new Float32Array(128), new Float32Array(128)]];
  for (let block = 0, k = 0; ; block++) {
    const now = 1000 * block * 128 / RATE; if (now > end) return out;
    currentTime = now / 1000;
    for (; k < messages.length && messages[k].t <= now; k++) {
      const { t, data, id = "drums" } = messages[k]; if (t < from) continue;
      clock.hear({ data, timeStamp: t, target: { id } });
      sketch.port.onmessage({ data: ["drums", clock.following(t) ? { beat: clock.beatAt(t), at: (t - HEARD) / 1000, bpm: clock.bpm } : null] });
    }
    if (block % 90 === 0 && !clock.following(now)) sketch.port.onmessage({ data: ["drums", null] });
    sketch.process(quiet, speaker);
    out.push({ at: now + HEARD, following: clock.following(now), bpm: clock.bpm, ...made });
  }
}
const worst = (heard, p, bpm, from, to) => Math.max(...[heard.filter(h => h.at > from && h.at < to && p.beatAt(h.at) !== null).reduce((most, h) => Math.max(most, Math.abs(h.beat - p.beatAt(h.at)) * 60000 / bpm), 0)]);
let failed = 0;
const check = (what, value, most, unit = "ms") => { const good = value <= most; if (!good) failed++; console.log(`${good ? "pass" : "FAIL"}  ${what}: ${value.toFixed(2)} ${unit}, ${most} at most`); };

let p = player({ tempi: [[0, 128.57]], beats: 2572 }), h = listen(p.messages, p.end);
check("20 minutes at 128.57, worst", worst(h, p, 128.57, p.from + 2000, p.end - 50), 1.5);
const echo = h.filter(x => x.at > p.from + 4000 && x.at < p.end - 50).reduce(([low, high], x) => [Math.min(low, x.echo), Math.max(high, x.echo)], [9, 0]);
check("an echo in time wavers by", 1000 * (echo[1] - echo[0]), 0.5);
const first = h.find(x => x.at > p.from - 20 && x.following && x.notes.length);
check("the first note after Start", Math.abs(first.at + first.notes[0] / 48 - p.from), 10);
p = player({ tempi: [[0, 128.57]], beats: 32, lead: 0 }); h = listen(p.messages, p.end);
check("no lead-in, two seconds on", worst(h, p, 128.57, p.from + 2000, p.end - 50), 1.5);
for (const [to, most] of [[135, 15], [90, 100]]) { p = player({ tempi: [[0, 128.57], [32, to]], beats: 64 }); h = listen(p.messages, p.end); const from = p.from + 32 * 60000 / 128.57; check(`128.57 to ${to}, at the change`, worst(h, p, to, from - 100, p.end - 50), most); check(`128.57 to ${to}, two seconds on`, worst(h, p, to, from + 2000, p.end - 50), 1.5); }
p = player({ tempi: [[0, 128.57]], beats: 64, late: { 200: 40, 400: 80, 700: 15, 1000: 97, 1001: 78, 1002: 58, 1003: 39, 1004: 19 } }); h = listen(p.messages, p.end);
check("late ticks, and five in a bunch", worst(h, p, 128.57, p.from + 2000, p.end - 50), 1.5);
p = player({ tempi: [[0, 128.57]], beats: 96 }); h = listen(p.messages, p.end, { from: p.from + 20000 });
check("opened 20 seconds in, bar 1 found after", h.find(x => x.following).at - p.from - 20000, 1950); check("and then", worst(h, p, 128.57, p.from + 24000, p.end - 50), 1.5);
p = player({ tempi: [[0, 128.57]], beats: 16 }); h = listen(p.messages, p.end + 3000);
const after = h.filter(x => x.at > p.end + 100); check("after Stop, off its own 117 by", Math.abs((after.at(-1).beat - after[0].beat) * 60000 / (after.at(-1).at - after[0].at) - 117), 0.01, "BPM");
check("the jump at Stop", Math.max(...h.filter(x => x.at > p.end - 40).map((x, i, all) => i ? Math.abs(x.beat - all[i - 1].beat) * 500 : 0)), 5);
p = player({ tempi: [[0, 128.57]], beats: 16, stop: false }); const idle = []; for (let t = 0; t < p.end + 2000; t += 20.83) idle.push({ t, data: [0xf8], id: "other" });
h = listen([...p.messages, ...idle].sort((a, b) => a.t - b.t), p.end + 1500);
check("another machine ticking beside it", worst(h, p, 128.57, p.from + 2000, p.end - 50), 1.5); check("no Stop, let go after", h.filter(x => x.following).at(-1).at - p.end, 600);
p = player({ tempi: [[0, 200]], beats: 4112 }); h = listen(p.messages, p.end);
check("past 1024 bars", worst(h, p, 200, p.end - 20000, p.end - 50), 1.5);
console.log(failed ? `${failed} failed` : "All good"); process.exitCode = failed ? 1 : 0;
