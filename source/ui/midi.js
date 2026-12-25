import { getNativeFunction } from "./index.js";

// MIDI learn (docs/SPEC.md "MIDI control"). Right-click (or Ctrl-click, or a two-finger
// click) any control: MIDI Learn arms it, then move a knob or press a button on your
// controller and it's mapped. Right-clicking the armed control again, or Escape, cancels.
// The menu also forgets one control's mapping or all of them. Mapped controls wear a small
// "CC 21" badge. Controls with nothing learned follow the default CC map
// (the capsule's midi-map.json), shown in the menu; forgetting gives the default back. The plugin
// does the learning; this page only asks and shows.
// The menu, anywhere on the page, also chooses the one MIDI channel that the default CCs are heard on, or all of them.
const learn = getNativeFunction("midiLearn");
const cancelLearn = getNativeFunction("midiCancelLearn");
const forget = getNativeFunction("midiForget");
const forgetAll = getNativeFunction("midiForgetAll");
const setChannel = getNativeFunction("midiChannel");
const readState = getNativeFunction("midiState");

// nameOf (id), if given, is the parameter's name for the top of the menu; without it, or when it
// has none, the name comes from the control's own text.
export function setUpMidiLearn(nameOf = () => "") {
  let state = { learning: "", mappings: {}, defaults: {}, channel: 0 };
  let menu = null;

  const controlOf = target => target instanceof Element ? target.closest("[data-param]") : null;
  const mappingsOf = id => state.mappings?.[id] ?? [];
  const anyMappings = () => Object.values(state.mappings ?? {}).some(list => list.length);

  function show() {
    for (const control of document.querySelectorAll("[data-param]")) {
      const id = control.dataset.param;
      const learning = state.learning === id;
      const mapped = mappingsOf(id);
      control.dataset.midiLearning = learning ? "true" : "false";
      let badge = control.querySelector(":scope > .midi-badge");
      const text = learning ? "Move a control…" : mapped.join(", ");
      if (!text) {
        badge?.remove();
        continue;
      }
      if (!badge) {
        badge = document.createElement("span");
        badge.className = "midi-badge";
        control.append(badge);
      }
      badge.textContent = text;
      badge.dataset.learning = learning ? "true" : "false";
    }
  }

  let asking = false;
  async function refresh() {
    if (asking) return;
    asking = true;
    try {
      state = (await readState()) ?? state;
      show();
    } finally {
      asking = false;
    }
  }

  // Ask, then look again straight away so the change shows without waiting for the poll.
  const act = async promise => {
    await promise;
    await refresh();
  };

  function closeMenu() {
    menu?.remove();
    menu = null;
  }

  function openMenu(x, y, items) {
    closeMenu();
    menu = document.createElement("div");
    menu.className = "midi-menu";
    menu.setAttribute("role", "menu");
    for (const { label, run, hint, more } of items) {
      if (hint) {
        const note = document.createElement("div");
        note.className = "midi-menu-hint";
        note.textContent = hint;
        menu.append(note);
        continue;
      }
      const item = document.createElement("button");
      item.type = "button";
      item.setAttribute("role", "menuitem");
      item.textContent = label;
      item.addEventListener("click", () => {
        closeMenu();
        if (more) more();
        else act(run());
      });
      menu.append(item);
    }
    document.body.append(menu);
    // Keep it inside the window.
    const box = menu.getBoundingClientRect();
    menu.style.left = `${Math.min(x, window.innerWidth - box.width - 4)}px`;
    menu.style.top = `${Math.min(y, window.innerHeight - box.height - 4)}px`;
  }

  document.addEventListener("contextmenu", event => {
    event.preventDefault();   // never the browser's own menu
    const control = controlOf(event.target);
    const id = control?.dataset.param;
    if (id && state.learning === id) {
      closeMenu();
      act(cancelLearn());
      return;
    }
    const items = [];
    if (id) {
      const name = (nameOf(id)
        || control.querySelector("label")?.textContent
        || control.querySelector("[role=radiogroup]")?.getAttribute("aria-label")
        || control.querySelector("button")?.textContent)?.trim();
      if (name) items.push({ hint: name });
      const fallback = state.defaults?.[id];
      if (fallback) items.push({ hint: `Default: ${fallback}, ${state.channel ? "channel " + state.channel : "any channel"}` });
      items.push({ label: "MIDI Learn", run: () => learn(id) });
      const mapped = mappingsOf(id);
      if (mapped.length) items.push({ label: `Forget ${mapped.join(", ")}`, run: () => forget(id) });
    }
    if (state.learning) items.push({ label: "Cancel MIDI Learn", run: () => cancelLearn() });
    if (anyMappings()) items.push({ label: "Forget all learned mappings (defaults return)", run: () => forgetAll() });
    const channelName = channel => channel ? `Channel ${channel}` : "All channels";
    items.push({ label: `MIDI Channel: ${state.channel || "All"}…`, more: () => openMenu(event.clientX, event.clientY, [
      { hint: "MIDI channel to listen to" },
      ...Array.from({ length: 17 }, (_, channel) => ({ label: channelName(channel) + (channel === state.channel ? " ✓" : ""), run: () => setChannel(channel) }))
    ]) });
    openMenu(event.clientX, event.clientY, items);
  });

  // Right-click and Ctrl-click open the menu; they mustn't also turn a knob or press a button.
  document.addEventListener("pointerdown", event => {
    if (event.button === 2 || (event.ctrlKey && event.button === 0)) event.stopPropagation();
    if (menu && !menu.contains(event.target)) closeMenu();
  }, { capture: true });

  document.addEventListener("keydown", event => {
    if (event.key !== "Escape") return;
    if (menu) closeMenu();
    if (state.learning) act(cancelLearn());
  });

  // Learning finishes in the plugin when a CC arrives, so keep looking.
  setInterval(refresh, 200);
  refresh();
}
