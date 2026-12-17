const CACHE = 'vinext-v31-pwa-1';
const ASSETS = ['./', './index.html', './manifest.webmanifest', './vinext_runtime.js', './sdf_engine.wasm', './kernel.wasm'];
self.addEventListener('install', (e) => e.waitUntil(caches.open(CACHE).then((c) => c.addAll(ASSETS))));
self.addEventListener('fetch', (e) => e.respondWith(caches.match(e.request).then((r) => r || fetch(e.request))));
