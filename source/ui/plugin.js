import { getSliderState, getToggleState } from "./index.js";
import { setUpMidiLearn } from "./midi.js";
import { createGestures, hostParameter, link } from "./page-link.js";
import { pluginText } from "./plugin-text.js";
import { setUpTyping } from "./typing.js";

// What every page in the plugin's window needs, the framework's or a capsule's own: MIDI learn,
// typed values, the frame handshake, and window.plugin. A capsule's own page (ui/index.html) loads it with
//
//   <script type="module" src="./plugin/plugin.js"></script>
//
// in its <head>, and uses window.plugin from DOMContentLoaded on. The same file opened in a
// browser as a mock-up has no such file, so window.plugin is undefined there and the page runs
// alone:
//
//   if (window.plugin) window.plugin.link("output_gain", gainControl, gainElement);
const data = window.__JUCE__.initialisationData;
const productName = data.productName?.[0] ?? "";

const parameters = new Map();
for (const { id } of data.rotaryParameters ?? []) parameters.set(id, hostParameter(id, getSliderState(id), false));
for (const id of data.toggleParameters ?? []) parameters.set(id, hostParameter(id, getToggleState(id), true));

const gestures = createGestures();
window.addEventListener("pointerdown", event => {
  if (event.button === 0 && !event.ctrlKey) gestures.press();   // the others open the MIDI menu
}, { capture: true });
for (const type of ["pointerup", "pointercancel"]) window.addEventListener(type, gestures.release, { capture: true });
window.addEventListener("blur", gestures.release);   // the window's own, not a control's

const live = {};
const liveListeners = new Set();
window.__JUCE__.backend.addEventListener("pluginLive", changes => {
  Object.assign(live, changes);
  for (const listener of liveListeners) listener(live, Object.keys(changes));
});

window.plugin = {
  // PRODUCT_NAME in CMakeLists.txt.
  productName,
  // Every parameter's id.
  parameters: [...parameters.keys()],
  // Keeps `control` and parameter `id` at the same value (page-link.js says what a control
  // is). `element`, if given, is the control on the page: right-click it for MIDI learn.
  link(id, control, element = undefined) {
    const host = parameters.get(id);
    if (!host) throw new Error(`plugin.link: the plugin has no parameter "${id}"`);
    link(host, control, gestures);
    if (element) window.plugin.tag(id, element);
  },
  // Right-click `element` to MIDI learn parameter `id`. Call it again when the element stands
  // for another parameter.
  tag(id, element) {
    element.dataset.param = id;
  },
  // Calls fn (values, changed) about 30 times a second while the plugin has something new to
  // show: meters, a waveform, playheads. `values` has the latest of every list of numbers the
  // capsule's live() sends, by name; `changed` is the names that are new this time.
  onLive(fn) {
    liveListeners.add(fn);
    if (liveListeners.size === 1) window.__JUCE__.backend.emitEvent("pluginLiveWanted", {});
  },
  // The plugin's own readout ("340 ms") and its reading of typed text (plugin-text.js).
  text: pluginText,
};

document.title = productName || document.title;

// Hover over the name for the version and build: "Bad Channel 0.2.0 build 261221.2214".
document.querySelector(".nameplate, #product")?.setAttribute("title", `${productName} ${data.build?.[0] ?? ""}`);

const styles = document.createElement("link");
styles.rel = "stylesheet";
styles.href = new URL("./midi.css", import.meta.url).href;
document.head.append(styles);

// Right-click any control to MIDI learn it (midi.js).
setUpMidiLearn(id => parameters.get(id)?.name());

// Double-click a value marked data-value to type it (typing.js).
setUpTyping(id => parameters.get(id), pluginText);

// The plugin sends parameter values a frame at a time and waits for the page to have handled
// each before sending the next (WebParameterSync.h), so a burst of MIDI never piles up
// between them. The frame mark comes after the frame's values, so they have been handled.
window.__JUCE__.backend.addEventListener("pluginFrame", () =>
  window.__JUCE__.backend.emitEvent("pluginFrameHandled", {}));
