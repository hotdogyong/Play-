// The emulator creates its audio context while loading, but browsers only let audio
// start from a tap or a key press. Keep track of contexts to resume them at that point.
(function () {
  const contexts = [];
  for (const name of ["AudioContext", "webkitAudioContext"]) {
    const Original = window[name];
    if (!Original) continue;
    window[name] = class extends Original {
      constructor(...args) {
        super(...args);
        contexts.push(this);
      }
    };
  }

  function resume() {
    for (const context of contexts) {
      if (context.state !== "running" && context.state !== "closed") {
        context.resume().catch(() => {});
      }
    }
  }

  for (const type of ["pointerup", "touchend", "click", "keydown"]) {
    window.addEventListener(type, resume, { capture: true, passive: true });
  }

  // Keep playing when the device is in silent mode.
  if (navigator.audioSession) {
    navigator.audioSession.type = "playback";
  }
})();
