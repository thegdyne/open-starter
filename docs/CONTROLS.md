# Controls reference

**Generated from the plugin. Do not edit by hand.** It is regenerated when someone runs this, not on every build, so it can be behind the code:

```bash
scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"
```

How the signal path works: [ARCHITECTURE.md](ARCHITECTURE.md). Default MIDI CCs: the capsule's `midi-map.json` (`source/capsules/<name>/midi-map.json`).

## Every parameter

| Control | Id | Type | Range | Default |
|---|---|---|---|---|
| Amount | `amount` | Knob | 0 to 100 % | 30 % |
| Space | `space` | Knob | 0 to 100 % | 0 % |
| Hear | `hear` | Knob | 0 to 64 | 0 |
| Leave out | `leave` | Knob | 0 to 64 | 0 |
| Beat | `beat` | Steps | 1st, 2nd, 3rd, 4th, 5th, 6th, 7th, 8th | 1st |
| New | `new` | Switch | Off, On | Off |
| Back | `back` | Switch | Off, On | Off |
| Look again | `look` | Switch | Off, On | Off |
| Out | `out` | Switch | Off, On | Off |
