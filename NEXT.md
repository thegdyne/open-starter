# The last round

If this is done already, say so and stop. Delete this file in the last commit.

Don't build the fallback. The graphics card stays off by default, and `PLUGIN_PANEL_GPU` stays as a switch for trying it, nothing more.

One change in the shared library, the same with the card on or off, no per-plugin values: keep taking turns and the light look, but a turn every screen frame (60 a second, so 14 ms in place of both 28s), and live values sent every frame, not every other.

Then weigh Sine of Our Times, ForeHead Looper and Bad Channel once each with the card off. All under 60%: push and finish. If any is over, put the 28s and every other frame back, push and finish. No tuning either way.

Write the three numbers and the commits at the top of `tools/panel-lab/HANDOFF.md`, push, and leave Gareth one command that opens Sine of Our Times with the card off. He is away from the workstation: don't wait for him.
