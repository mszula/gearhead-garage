// SPDX-License-Identifier: GPL-3.0-or-later
// What the tests of the browser version need of a browser, in memory: IndexedDB (transactions one
// after the other, as those that write the same store are; failures to order) and Web Locks.
'use strict';

const compare = (a, b) => {
	if (Array.isArray(a) && Array.isArray(b)) {
		for (let i = 0; i < Math.min(a.length, b.length); i++)
			if (compare(a[i], b[i]))
				return compare(a[i], b[i]);
		return a.length - b.length;
	}
	return a < b ? -1 : a > b ? 1 : 0;
};
const failure = (name, message) => Object.assign(new Error(message), { name });

/**
 * One browser's indexedDB. @c fail counts what goes wrong next: open (databases that do not open),
 * read (a request for entries), write (a transaction that wrote, at its end: the storage is full);
 * @c databases has the contents: name -> store -> entries as [key, value]
 */
function indexedDB() {
	const databases = new Map(), fail = { open: 0, read: 0, write: 0 };
	let line = Promise.resolve();

	function transaction(stores, name, mode) {
		const before = new Map(stores.get(name));
		const queue = [], t = { error: null };
		let aborted = false, wrote = false;
		const request = fn => {
			const req = {};
			queue.push([req, fn]);
			return req;
		};
		const entries = () => stores.get(name);
		const inRange = range => [...entries().values()].filter(([key]) => !range || (compare(key, range.lower) >= 0 && compare(key, range.upper) <= 0))
			.sort((a, b) => compare(a[0], b[0]));
		const read = fn => request(() => {
			if (fail.read > 0) {
				fail.read--;
				throw failure('UnknownError', 'the disk does not answer');
			}
			return fn();
		});
		const write = fn => request(() => {
			if (mode !== 'readwrite')
				throw failure('ReadOnlyError', 'a readonly transaction');
			wrote = true;
			fn();
		});
		t.abort = () => { aborted = true; };
		t.objectStore = () => ({
			get: key => read(() => (entries().get(JSON.stringify(key)) || [])[1]),
			getAll: range => read(() => inRange(range).map(([, value]) => structuredClone(value))),
			getAllKeys: range => read(() => inRange(range).map(([key]) => key)),
			put: (value, key) => {
				const copy = structuredClone(value);
				return write(() => entries().set(JSON.stringify(key), [key, copy]));
			},
			delete: what => write(() => {
				for (const [key] of what && what.lower ? inRange(what) : [[what]])
					entries().delete(JSON.stringify(key));
			}),
		});
		line = line.then(() => new Promise(done => {
			const end = error => {
				if (error || aborted) {
					stores.set(name, before);
					t.error = error || null;
				}
				const event = error || aborted ? t.onabort : t.oncomplete;
				if (event)
					event();
				done();
			};
			const step = () => {
				if (aborted)
					return end();
				if (!queue.length) {
					if (wrote && fail.write > 0) {
						fail.write--;
						return end(failure('QuotaExceededError', 'no room'));
					}
					return end();
				}
				const [req, fn] = queue.shift();
				try {
					req.result = fn();
				} catch (e) {
					req.error = e;
					if (req.onerror)
						req.onerror();
					return end(e);
				}
				if (req.onsuccess)
					req.onsuccess();
				setImmediate(step);
			};
			// (what the transactions before it left is what it starts from)
			setImmediate(() => {
				before.clear();
				for (const [key, entry] of stores.get(name))
					before.set(key, entry);
				step();
			});
		}));
		return t;
	}

	const open = name => {
		const req = {};
		setImmediate(() => {
			if (fail.open > 0) {
				fail.open--;
				req.error = failure('UnknownError', 'the storage does not open');
				req.onerror();
				return;
			}
			const made = !databases.has(name);
			if (made)
				databases.set(name, new Map());
			const stores = databases.get(name);
			const store = { indexNames: { contains: () => false }, createIndex: () => {} };
			req.result = {
				objectStoreNames: { contains: s => stores.has(s) },
				createObjectStore: s => { stores.set(s, new Map()); return store; },
				transaction: (s, mode = 'readonly') => transaction(stores, s, mode),
				close: () => {},
			};
			if (made)
				req.onupgradeneeded({ oldVersion: 0 });
			req.onsuccess();
		});
		return req;
	};
	return { open, fail, databases };
}

const IDBKeyRange = { bound: (lower, upper) => ({ lower, upper }) };

/** One browser's navigator.locks */
function locks() {
	const held = [], waiting = [];
	const free = r => !held.some(h => h.name === r.name && (h.mode === 'exclusive' || r.mode === 'exclusive'));
	const grant = r => {
		held.push(r);
		Promise.resolve(r.callback({ name: r.name })).then(r.resolve, r.reject).then(() => {
			held.splice(held.indexOf(r), 1);
			for (const w of waiting.splice(0))
				free(w) ? grant(w) : waiting.push(w);
		});
	};
	return {
		request(name, options, callback) {
			return new Promise((resolve, reject) => {
				const r = { name, mode: options.mode || 'exclusive', callback, resolve, reject };
				if (free(r)) {
					grant(r);
				} else if (options.ifAvailable) {
					resolve(callback(null));
				} else {
					waiting.push(r);
					if (options.signal)
						options.signal.addEventListener('abort', () => {
							if (waiting.includes(r)) {
								waiting.splice(waiting.indexOf(r), 1);
								reject(failure('AbortError', 'given up'));
							}
						});
				}
			});
		},
	};
}

module.exports = { indexedDB, IDBKeyRange, locks };
