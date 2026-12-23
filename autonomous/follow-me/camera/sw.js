// 把認人模型和程式存進手機：連上車子的 Wi-Fi（沒有網際網路）時，這一頁還是打得開。
const CACHE = 'follow-camera-1';
self.addEventListener('install', e => {
  self.skipWaiting();
  e.waitUntil(caches.open(CACHE).then(c => c.add('./')));   // 頁面本身第一次就存
});
self.addEventListener('activate', e => e.waitUntil((async () => {
  for (const k of await caches.keys()) if (k.startsWith('follow-camera-') && k !== CACHE) await caches.delete(k);
  await self.clients.claim();
})()));
self.addEventListener('fetch', e => {
  const u = new URL(e.request.url);
  if (e.request.method !== 'GET') return;
  const lib = (u.host === 'cdn.jsdelivr.net' && u.pathname.includes('/@mediapipe/')) ||
              (u.host === 'storage.googleapis.com' && u.pathname.startsWith('/mediapipe-models/'));
  const page = u.origin === location.origin && u.pathname.startsWith(new URL('./', location).pathname);
  if (!lib && !page) return;                       // 車子（192.168.4.1）的連線不經過這裡
  e.respondWith((async () => {
    const c = await caches.open(CACHE);
    const hit = await c.match(u.href);
    if (lib && hit) return hit;                    // 程式庫、模型有固定版本：直接用存好的
    try {
      const r = await fetch(lib ? new Request(u.href, { mode: 'cors', credentials: 'omit' }) : e.request);
      if (r.ok) await c.put(u.href, r.clone());
      return r;
    } catch (err) {                                // 沒有網路：頁面也用存好的
      if (hit) return hit;
      throw err;
    }
  })());
});
