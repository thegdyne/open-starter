// Writes tests/plans.txt: plans made by the page's own script (index.html, "brain"), for tests/PlanTests.cpp to hold the plugin to.
//   node source/capsules/sampleplyr/sketch/plans.mjs
import { readFileSync, writeFileSync } from "node:fs";
const here = new URL(".", import.meta.url);
const brain = readFileSync(new URL("index.html", here), "utf8").match(/<script id="brain">([\s\S]*?)<\/script>/)[1];
const makePlan = new Function(`${brain}; return makePlan;`)();
const beats = [[192, [8, 32, 96, 104, 136, 168]], [176, [0, 64, 72, 128]], [187, [30, 38, 54, 94, 102, 114, 138, 147]], [64, []], [400, [5]]];
const kinds = [[0.5, 1.4, 2.2, 0.8, 5.1, 1, 3.3], [9, 17, 23, 28, 1.1, 19, 9, 8, 14, 26], [1, 20, 3, 9, 0.6, 14, 2]];
const out = [];
let seed = 0;
for (const [bars, changes] of beats)
  for (const many of [1, 2, 5, 12, 24, 40])
    for (const kind of kinds)
      for (const amount of [0.1, 0.3, 0.7, 1]) {
        seed = seed * 7 % 997 + 1;
        const lengths = Array.from({ length: many }, (_, i) => kind[(i * 3 + seed) % kind.length] + (i % 4) / 7);
        const plan = makePlan(lengths.map((length, id) => ({ id, length })), seed, amount, bars, changes);
        out.push([bars, changes.length, ...changes, seed, amount, many, ...lengths, plan.length, ...plan.flatMap(p => [p.id, p.bar])].join(" "));
      }
writeFileSync(new URL("../tests/plans.txt", here), out.join("\n") + "\n");
console.log(`${out.length} plans`);
