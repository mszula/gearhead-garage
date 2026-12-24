// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's service worker (docs/WEB.md): the page and the data's manifest come from the
// network when there is one and from a cache when there is not, so a game that was downloaded plays
// offline (the cabinet's blocks are in IndexedDB: web/data.js, which this leaves be).
//
// It only reads the caches. The page fills one for each version of it, gearhead-garage-<version>,
// with files that belong together, once it has them all (keepForOffline() in web/index.html), and
// deletes the earlier ones; so no answer waits for a cache or is lost for want of room in it.
'use strict';

const CACHE = 'gearhead-garage';

self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', e => e.waitUntil(self.clients.claim()));

/** The kept answer for the address @p key: of the newest version that has it */
async function kept(key) {
	const names = (await caches.keys()).filter(name => name.startsWith(CACHE + '-')).reverse();
	// (the one cache of the first versions of this worker, until the page has made one of its own)
	for (const name of names.concat(CACHE)) {
		const answer = await caches.match(key, { cacheName: name });
		if (answer)
			return answer;
	}
	return undefined;
}

self.addEventListener('fetch', e => {
	const req = e.request;
	const url = new URL(req.url);
	// (of other origins only the data's manifest: the fonts, say, have a fallback)
	if (req.method !== 'GET' || req.headers.has('range') || (url.origin !== location.origin && !url.pathname.endsWith('.manifest')))
		return;
	// A file named with its contents' hash (?v=) is that one, from a cache or the network, and nothing
	// else; of the others there is one copy, whatever the page's ?args= or ?embed= say. (The page asks
	// past every cache when what it got was not the file it named)
	const versioned = url.searchParams.has('v');
	const key = versioned ? url.href : url.origin + url.pathname.replace(/\/index\.html$/, '/');
	e.respondWith((async () => {
		const known = versioned && req.cache !== 'reload' && await kept(key);
		if (known)
			return known;
		try {
			return await fetch(req);
		} catch (err) {
			const answer = await kept(key);
			if (answer)
				return answer;
			throw err;
		}
	})());
});
