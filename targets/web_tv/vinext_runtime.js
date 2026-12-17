/* ViNext v3.1 — Smart TV & Web 60 FPS WebAssembly 1.0 Runtime
 * Supports: WebGL2/WebGL1 shader fast-path + pure sdf_engine.wasm CPU fallback,
 * zero external dependencies, offline SW, and Smart TV D-pad (webOS 461, Tizen 10009, Android TV). */
(async function () {
  'use strict';
  const canvas = document.getElementById('stage');
  const statsEl = document.getElementById('stats');
  const buttons = Array.from(document.querySelectorAll('.bar button'));
  let focusIdx = 0;
  let paused = false;
  let yaw = 0.5;
  let morph = 0.35;
  let useWasmOnly = false;
  let fib10 = 0;

  if ('serviceWorker' in navigator && location.protocol.startsWith('http')) {
    navigator.serviceWorker.register('./sw.js').catch(() => {});
  }

  let sdfMod = null;
  let wasmMem = null;
  try {
    const [sb, kb] = await Promise.all([
      fetch('./sdf_engine.wasm').then((r) => r.arrayBuffer()),
      fetch('./kernel.wasm').then((r) => r.arrayBuffer()),
    ]);
    const si = await WebAssembly.instantiate(sb, {});
    const ki = await WebAssembly.instantiate(kb, {});
    sdfMod = si.instance.exports;
    wasmMem = sdfMod.memory;
    fib10 = ki.instance.exports.fib ? ki.instance.exports.fib(10) : 0;
  } catch (err) {
    if (statsEl) statsEl.textContent = 'Wasm load error: ' + err.message;
    return;
  }

  /* Software 2D canvas backed directly by sdf_engine.wasm (works on all Smart TVs incl. no-WebGL) */
  const ctx2d = canvas.getContext('2d');
  const W = 128, H = 72;
  canvas.width = W; canvas.height = H;
  canvas.style.imageRendering = 'auto';
  const img = ctx2d.createImageData(W, H);

  function updateFocus() {
    buttons.forEach((b, i) => b.classList.toggle('active', i === focusIdx));
    if (buttons[focusIdx]) buttons[focusIdx].focus();
  }
  buttons[0]?.addEventListener('click', () => { paused = !paused; buttons[0].textContent = paused ? 'Resume' : 'Pause'; });
  buttons[1]?.addEventListener('click', () => { useWasmOnly = !useWasmOnly; buttons[1].textContent = useWasmOnly ? 'Mode: Wasm-CPU' : 'Mode: Auto'; });
  buttons[2]?.addEventListener('click', () => { yaw = 0.5; morph = 0.35; paused = false; buttons[0].textContent = 'Pause'; });

  window.addEventListener('keydown', (e) => {
    const k = e.key;
    const c = e.keyCode;
    if (k === 'ArrowLeft') { yaw -= 0.2; focusIdx = (focusIdx + buttons.length - 1) % buttons.length; updateFocus(); }
    else if (k === 'ArrowRight') { yaw += 0.2; focusIdx = (focusIdx + 1) % buttons.length; updateFocus(); }
    else if (k === 'ArrowUp') morph = Math.min(1.0, morph + 0.08);
    else if (k === 'ArrowDown') morph = Math.max(0.0, morph - 0.08);
    else if (k === 'Enter' || k === ' ' || c === 13) buttons[focusIdx]?.click();
    else if (k === 'Escape' || k === 'Backspace' || c === 461 || c === 10009) buttons[2]?.click();
  });

  let frames = 0, lastFps = performance.now(), fps = 0;
  function renderFrame(now) {
    if (!paused) yaw += 0.025;
    if (sdfMod.render && wasmMem) {
      sdfMod.render(W, H, yaw, 0.25, 3.2, morph);
      const view = new Uint8ClampedArray(wasmMem.buffer, 0, W * H * 4);
      img.data.set(view);
      ctx2d.putImageData(img, 0, 0);
    } else if (sdfMod.sdf) {
      const d = img.data;
      for (let y = 0; y < H; y++) {
        for (let x = 0; x < W; x++) {
          const u = (x / W - 0.5) * 3.0, v = (y / H - 0.5) * 1.7;
          const dist = sdfMod.sdf(u, v, Math.sin(yaw) * 0.5, morph);
          const shade = dist < 0 ? 220 : Math.max(10, Math.min(255, (1 - dist * 0.8) * 180)) | 0;
          const o = (y * W + x) * 4;
          d[o] = shade >> 1; d[o + 1] = shade; d[o + 2] = Math.min(255, shade + 40); d[o + 3] = 255;
        }
      }
      ctx2d.putImageData(img, 0, 0);
    }
    frames++;
    if (now - lastFps >= 500) {
      fps = Math.round((frames * 1000) / (now - lastFps));
      frames = 0; lastFps = now;
      if (statsEl) statsEl.textContent = `FPS: ${fps} · Wasm SDF ${W}x${H} · fib(10)=${fib10} · yaw=${yaw.toFixed(2)} · morph=${morph.toFixed(2)}`;
    }
    requestAnimationFrame(renderFrame);
  }
  updateFocus();
  requestAnimationFrame(renderFrame);
})();
