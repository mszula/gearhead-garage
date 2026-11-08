// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's service worker (docs/WEB.md): the page, the engine and the data's manifest
// come from the network when there is one and from this cache when there is not, so a game that was
// downloaded plays offline (the cabinet's blocks are in IndexedDB: web/data.js, which this leaves be).
// The manifest is on the data's own host, another origin; the page puts what its first visit fetched
// before this worker was there into the same cache (keepForOffline in web/index.html).
'use strict';

const CACHE = 'gearhead-garage';

self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', e => e.waitUntil(self.clients.claim()));

self.addEventListener('fetch', e => {
	const req = e.request;
	const url = new URL(req.url);
	// (of other origins only the data's manifest: the fonts, say, have a fallback)
	if (req.method !== 'GET' || req.headers.has('range') || (url.origin !== location.origin && !url.pathname.endsWith('.manifest')))
		return;
	// One copy of each file, whatever the page's ?args= or ?data= say
	const key = url.origin + url.pathname;
	e.respondWith((async () => {
		const cache = await caches.open(CACHE);
		try {
			const res = await fetch(req);
			if (res.ok && res.status === 200)
				await cache.put(key, res.clone());
			return res;
		} catch (err) {
			const kept = await cache.match(key);
			if (kept)
				return kept;
			throw err;
		}
	})());
});
