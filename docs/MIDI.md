# MIDI: user notes

How to play the plugin from a MIDI controller, and the routing that has been checked to work
in each host. What the plugin does with MIDI is specified in [SPEC.md](SPEC.md) "MIDI control".

## The default CC map

The plugin listens to MIDI CC on all 16 channels to start with. With more than one of these plugins, or more than one
controller, give each its own channel: right-click anywhere on the panel, **MIDI Channel**. It is saved with the project, so set it
once in each. A control you have mapped yourself keeps the channel it was learned on.

Default CCs are listed in the capsule's
`midi-map.json` (`source/capsules/<name>/midi-map.json`); a control with `"cc": null` there has
none, and is mapped with MIDI learn. Only CC messages are used;
notes do nothing.
For on/off controls use momentary buttons (127 on press, 0 on release): a toggle-mode button
flips a toggle only every second press.

**MIDI learn** overrides the default for one control: right-click it, choose MIDI Learn, move a
control on your hardware. Learned mappings are saved with the project. The right-click menu
shows a control's default CC. Forgetting a control's mapping, or "Forget all learned
mappings", gives the defaults back.

Your host's own controller mapping and automation always work too, since every control is a
host parameter.

## Fine control

A plugin may have a fine button (`midiFine` in its capsule; the example has none). While it is
held, a knob on your controller moves its control 12 times less, like Shift with the mouse. Use a
momentary button.

When you let go nothing jumps: the control goes on from where it is, at full speed, and lines up
with the knob again when the knob reaches either end.

## Bitwig (Linux)

1. In Bitwig Settings > Controllers, add a Generic controller on your MIDI input. Set Remote
   Controls CC 1-8 all to -1, otherwise Bitwig takes those CCs.
2. Host mapping: on the device, right-click a parameter > Map to Controller or Key, then move
   the hardware control.
3. **Test MIDI on instrument tracks only.** Use an instrument track with your MIDI input (or
   All ins) and monitor On. Audio tracks in Bitwig get no MIDI, so a test there shows nothing.
4. To process another track's audio and also give the plugin MIDI: on an instrument track, put
   an Audio Receiver first in the chain (source: the audio track you want, Pre), then the
   plugin.

"Hung while processing audio" means the plug-in's audio thread stalled and Bitwig killed the
plug-in host. Check Bitwig's `engine.log` for what it reported.

## Logic (macOS)

The AU is a MIDI-controlled effect (`aumf`):

1. Make a Software Instrument track.
2. In its instrument slot, choose AU MIDI-controlled Effects, then the plugin.
3. Feed it audio through the Side Chain menu.
