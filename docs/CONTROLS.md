# Controls reference

**Generated from the plugin. Do not edit by hand.** It is regenerated when someone runs this, not on every build, so it can be behind the code:

```bash
scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"
```

How the signal path works: [ARCHITECTURE.md](ARCHITECTURE.md). Default MIDI CCs: the capsule's `midi-map.json` (`source/capsules/<name>/midi-map.json`).

## Every parameter

| Control | Id | Type | Range | Default |
|---|---|---|---|---|
| Blend | `blend` | Knob | 0 to 100 % | 50 % |
| Regen | `regen` | Knob | 0 to 100 % | 30 % |
| Tone | `tone` | Knob | -100 to 100 % | 0 % |
| Speed | `speed` | Knob | 0 to 100 % | 25 % |
| Size | `size` | Knob | 0 to 100 % | 55 % |
| Index | `index` | Knob | -100 to 100 % | 0 % |
| Dense | `dense` | Knob | 0 to 100 % | 0 % |
| Style | `style` | Steps | Limit, Distort, Shimmer | Limit |
| Change | `change` | Steps | Blend, Glide, Jump | Glide |
| Hold | `hold` | Switch | Off, On | Off |
