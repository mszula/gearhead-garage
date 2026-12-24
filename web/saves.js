// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's saves (docs/WEB.md): the game's folder /persist (gearhead.cfg and saves/,
// src/platform/sdl2_platform.cpp) kept in IndexedDB, written back after every change and when the
// page is hidden; exported as a zip of the saves and imported from one, or from .mek files: the
// same files as the PC version's, and the original's Data\Mechanics\N.mek. The mechanic saved last
// is noted for the project's home page (the same origin), whose Play then continues with it.
//
// Several tabs may have the page open, each with a folder of its own, so the folder is never copied
// over the store: sync() merges the two file by file, against what this page last had in common with
// the store. Only what changed here is written or deleted there, and only what is in the store as
// this page last saw it; what changed there comes into the folder; and a mechanic that changed in
// both places is kept twice. The store is the one Emscripten's IDBFS made for the first versions of
// the page (the database /persist, its version and its entries), so the saves of then load.
'use strict';

class GhgSaves {
	/**
	 * @param fs Emscripten's FS (Module.FS)
	 * @param events onTrouble(error): the store could not be written (null: it can be again);
	 *   onCopy({name, file}): the mechanic @p name changed in another tab too and is kept beside it
	 */
	constructor(fs, events = {}, root = '/persist') {
		this.fs = fs;
		this.events = events;
		this.root = root;
		this.dir = root + '/saves';
		// What the folder and the store have in common: path -> {key: its path in the store, mine: its
		// contents in the folder, theirs: in the store, time}
		this.common = new Map();
		this.kept = null;     // the store after the last merge: path -> entry
		this.db = null;
		this.syncing = null;
		this.next = null;
		this.error = null;    // why the last sync() failed
		this.timer = 0;
		this.held = false;
		// The game runs and has read the folder: what other tabs change is not put there any more. (The
		// game would save over it without having seen it; so it stays a change of both, and both are kept.)
		this.playing = false;
		this.behind = false;  // there is such a change
		this.blind = false;   // a game plays that has not seen the store (its settings are not kept)
		this.leave = null;    // gives up the game's lock (own(), disown())
		this.retryDelay = 10000; // ms after a failed write
	}

	/**
	 * Makes the folder and reads what IndexedDB keeps of it, a few times if it does not answer: a
	 * browser fails now and then. False when it still does not (this.error says why): the game can
	 * start, but it does not see the saves there are.
	 */
	async mount(pauses = [300, 1000, 2500]) {
		this.fs.mkdir(this.root);
		this.fs.mkdir(this.dir);
		for (const pause of [0, ...pauses]) {
			await new Promise(resolve => setTimeout(resolve, pause));
			this.syncing = this.merge();
			const ok = await this.syncing;
			this.syncing = null;
			if (ok)
				return true;
		}
		return false;
	}

	exists(path) {
		try {
			this.fs.stat(path);
			return true;
		} catch (e) {
			return false;
		}
	}

	/**
	 * Brings the folder and IndexedDB in step, one merge at a time; the answer to a call during one is
	 * the next one's, which has the change. False when that failed (this.error, onTrouble): it is
	 * tried again in a while, and nothing is lost in the folder.
	 */
	sync() {
		if (this.held)
			return Promise.resolve(false);
		if (this.syncing) {
			this.next = this.next || this.syncing.then(() => {
				this.next = null;
				return this.sync();
			});
			return this.next;
		}
		const before = this.error;
		this.syncing = this.merge().then(ok => {
			this.syncing = null;
			// (a page going into the back-forward cache aborts its merge: release() does it again)
			if (!ok && this.held)
				return false;
			if (!ok && !this.timer)
				this.soon(this.retryDelay);
			if (this.events.onTrouble && ok === !!before)
				this.events.onTrouble(this.error);
			return ok;
		});
		return this.syncing;
	}

	/**
	 * No writes while the page is frozen in the back-forward cache (an unfinished one would hold
	 * IndexedDB from the game's next page), and the game is free for another page; release() writes
	 * what changed meanwhile
	 */
	hold() {
		this.held = true;
		clearTimeout(this.timer);
		this.timer = 0;
		this.disown();
	}

	release() {
		this.held = false;
		return this.sync();
	}

	/** After a change: written back shortly (several files at once are one write) */
	soon(delay = 300) {
		clearTimeout(this.timer);
		this.timer = setTimeout(() => {
			this.timer = 0;
			this.sync();
		}, delay);
	}

	/**
	 * Makes this page the one that plays (a Web Lock, until it is left or hold()): false when another
	 * tab or window has the game open. True also in a browser without locks: sync() loses nothing
	 * there either, two games only leave two copies of a mechanic played in both.
	 */
	own() {
		if (this.leave || !navigator.locks)
			return Promise.resolve(true);
		return new Promise(resolve => {
			// (a page just left, a reload's, may still have it for a moment)
			const patience = new AbortController();
			const timer = setTimeout(() => patience.abort(), 1000);
			navigator.locks.request('gearhead-garage-game', { signal: patience.signal }, () => {
				clearTimeout(timer);
				return new Promise(leave => {
					this.leave = leave;
					resolve(true);
				});
			}).catch(e => resolve(e.name !== 'AbortError'));
		});
	}

	/** The game is over here: another page may play */
	disown() {
		if (this.leave)
			this.leave();
		this.leave = null;
	}

	static get STORE() { return 'FILE_DATA'; }

	/** The database, as Emscripten's IDBFS makes it */
	open() {
		if (this.db)
			return Promise.resolve(this.db);
		return new Promise((resolve, reject) => {
			const req = indexedDB.open(this.root, 21);
			req.onupgradeneeded = e => {
				// (a new one while the folder has files: the browser lost the old one, nobody deleted them)
				if (!e.oldVersion)
					this.common.clear();
				const store = req.result.objectStoreNames.contains(GhgSaves.STORE) ?
					req.transaction.objectStore(GhgSaves.STORE) : req.result.createObjectStore(GhgSaves.STORE);
				if (!store.indexNames.contains('timestamp'))
					store.createIndex('timestamp', 'timestamp', { unique: false });
			};
			req.onsuccess = () => {
				this.db = req.result;
				this.db.onclose = () => { this.db = null; };
				resolve(this.db);
			};
			req.onerror = () => reject(req.error);
		});
	}

	/** One merge, in one transaction (another tab's waits for it): true when it is all in the store */
	async merge() {
		try {
			const db = await this.open();
			if (this.held)
				throw new Error('the page is in the back-forward cache');
			const plan = await new Promise((resolve, reject) => {
				const t = db.transaction(GhgSaves.STORE, 'readwrite'), store = t.objectStore(GhgSaves.STORE);
				const keys = store.getAllKeys(), entries = store.getAll();
				let plan = null, error = null;
				entries.onsuccess = () => {
					try {
						plan = this.reconcile(new Map(keys.result.map((key, i) => [key, entries.result[i]])));
						for (const [key, entry] of plan.writes) {
							if (entry)
								store.put(entry, key);
							else
								store.delete(key);
						}
						// (at once: a page that is going away may not be there to end it)
						if (t.commit)
							t.commit();
					} catch (e) {
						error = e;
						t.abort();
					}
				};
				t.oncomplete = () => resolve(plan);
				t.onabort = () => reject(error || t.error || new Error('interrupted'));
			});
			for (const [path, common] of plan.common) {
				if (common)
					this.common.set(path, common);
				else
					this.common.delete(path);
			}
			this.kept = plan.kept;
			this.behind = plan.behind;
			this.blind = this.blind && this.playing;
			this.error = null;
			this.note();
			for (const copy of plan.copies)
				if (this.events.onCopy)
					this.events.onCopy(copy);
			return true;
		} catch (e) {
			console.warn('The saves could not be read or written:', e);
			this.error = e || new Error('no reason given');
			// (a connection the browser has closed is no use any more)
			if (this.db)
				this.db.close();
			this.db = null;
			return false;
		}
	}

	/**
	 * Compares the folder with the store's entries @p kept (path -> {timestamp, mode, contents}) and
	 * brings into the folder what only changed there. Returns what is to be written: writes (path ->
	 * entry, or null to delete it), and what is then true: common, kept, copies, behind.
	 */
	reconcile(kept) {
		const folder = this.read(), writes = new Map(), common = new Map(), copies = [];
		let behind = false;
		const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);
		const put = (key, entry) => {
			writes.set(key, entry);
			kept.set(key, entry);
		};
		const write = (path, key, file) => {
			// (IDBFS makes folders of entries of their own and writes no file without its folder's)
			for (let i = key.indexOf('/', this.root.length + 1); i >= 0; i = key.indexOf('/', i + 1))
				if (!kept.has(key.slice(0, i)))
					put(key.slice(0, i), { timestamp: new Date(file.time), mode: 0o40777 });
			const contents = GhgSaves.numbered(file.contents, path, key);
			put(key, { timestamp: new Date(file.time), mode: file.mode, contents });
			common.set(path, { key, mine: file.contents, theirs: contents, time: file.time });
		};
		const take = (path, key) => {
			const entry = kept.get(key), theirs = new Uint8Array(entry.contents), time = Number(entry.timestamp) || 0;
			const mine = GhgSaves.numbered(theirs, key, path);
			this.fs.mkdirTree(path.slice(0, path.lastIndexOf('/')));
			this.fs.writeFile(path, mine);
			this.fs.utime(path, time, time);
			this.common.set(path, { key, mine, theirs, time });
		};

		for (const path of new Set([...this.common.keys(), ...folder.keys()])) {
			const was = this.common.get(path), mine = folder.get(path), key = was ? was.key : path, theirs = kept.get(key);
			const changedHere = !was || !mine || !same(mine.contents, was.mine);
			const changedThere = theirs ? !was || !same(theirs.contents, was.theirs) : !!was;
			const settings = path === this.root + '/gearhead.cfg';
			if (settings && theirs && this.blind)
				continue; // (made up from the defaults: the player's own stay)
			if (!changedHere && !changedThere) {
				// (saved again as it was: still the one saved last)
				if (mine.time > was.time)
					write(path, key, mine);
			} else if (!changedHere) {
				if (this.playing) {
					behind = true;
				} else if (theirs) {
					take(path, key);
				} else {
					this.fs.unlink(path);
					this.common.delete(path);
				}
			} else if (!theirs) {
				// New, or deleted in another tab while it was played here: what is played stays
				if (mine)
					write(path, key, mine);
				else
					common.set(path, null);
			} else if (!mine && !changedThere) {
				writes.set(key, null);
				kept.delete(key);
				common.set(path, null);
			} else if (!mine) {
				// Deleted here while it was played in another tab: it stays, as one that tab made
				this.common.delete(path);
			} else if (same(mine.contents, theirs.contents)) {
				common.set(path, { key, mine: mine.contents, theirs: mine.contents, time: Number(theirs.timestamp) || 0 });
			} else if (!changedThere || settings) {
				// (of settings changed in both places the last change stays)
				write(path, key, mine);
			} else {
				const copy = this.free(key, kept, folder);
				write(path, copy, mine);
				const mechanic = GhgSaves.mechanic(mine.contents);
				copies.push({ name: mechanic ? mechanic.name : null, file: copy.slice(copy.lastIndexOf('/') + 1) });
			}
		}
		// What another tab made
		const known = new Set([...this.common.values(), ...common.values()].map(c => c && c.key));
		for (const [key, entry] of kept) {
			if (!key.startsWith(this.root + '/') || known.has(key) || folder.has(key) || this.fs.isDir(entry.mode))
				continue;
			if (this.playing)
				behind = true;
			else
				take(key, key);
		}
		return { writes, common, kept, copies, behind };
	}

	/** The folder's files: path -> {contents, time, mode} */
	read(dir = this.root, files = new Map()) {
		for (const name of this.fs.readdir(dir)) {
			if (name === '.' || name === '..')
				continue;
			const path = dir + '/' + name, stat = this.fs.stat(path);
			if (this.fs.isDir(stat.mode))
				this.read(path, files);
			else
				files.set(path, { contents: this.fs.readFile(path), time: Number(stat.mtime), mode: stat.mode });
		}
		return files;
	}

	/** A name neither the store nor the folder has: the first free mechanicN.mek, or name-2.ext */
	free(key, kept, folder) {
		const mechanic = /^(.*\/mechanic)\d+(\.mek)$/.exec(key), [, stem, end] = mechanic || /^(.*?)(\.[^./]*)?$/.exec(key);
		for (let n = mechanic ? 0 : 2; ; n++) {
			const name = stem + (mechanic ? '' : '-') + n + (end || '');
			if (!kept.has(name) && !folder.has(name))
				return name;
		}
	}

	/** The files of the saves folder: [{name, data}] */
	files() {
		return this.fs.readdir(this.dir)
			.filter(name => name !== '.' && name !== '..' && this.fs.isFile(this.fs.stat(this.dir + '/' + name).mode))
			.map(name => ({ name, data: this.fs.readFile(this.dir + '/' + name) }));
	}

	/**
	 * Notes the mechanic saved last (as the store has it) for the home page: localStorage
	 * ghg-mechanic = {slot, name, cash}, which its Play offers to continue (--load slot); removed when
	 * there is none
	 */
	note() {
		try {
			const saved = [...this.kept]
				.map(([path, entry]) => ({ entry, slot: /\/saves\/mechanic(\d)\.mek$/.exec(path) }))
				.filter(f => f.slot)
				.sort((a, b) => b.entry.timestamp - a.entry.timestamp);
			for (const f of saved) {
				const mechanic = GhgSaves.mechanic(new Uint8Array(f.entry.contents));
				if (mechanic) {
					localStorage.setItem('ghg-mechanic', JSON.stringify({ slot: Number(f.slot[1]), ...mechanic }));
					return;
				}
			}
			localStorage.removeItem('ghg-mechanic');
		} catch (e) {
			// no storage (a private window, blocked): the home page just offers Play
		}
	}

	/** The part of the save @p data under the chunk tags @p tags (type << 28 | id), one in the other: {at, end} or null */
	static chunk(data, tags) {
		const v = new DataView(data.buffer, data.byteOffset, data.length);
		let from = 0, to = data.length;
		for (const tag of tags) {
			let p = from;
			for (;;) {
				if (p + 8 > to)
					return null;
				const size = v.getUint32(p + 4, true);
				if (p + 8 + size > to)
					return null;
				if (v.getUint32(p, true) === tag) {
					from = p + 8;
					to = from + size;
					break;
				}
				p += 8 + size;
			}
		}
		return { at: from, end: to };
	}

	/**
	 * The name and the cash in a mechanic's save (MECHANICFILE > MECHANIC > MECH_NAME, MECH_CASH),
	 * or null when it is not one
	 */
	static mechanic(data) {
		const name = GhgSaves.chunk(data, [0x80000003, 0x80000066, 0x60000579]);
		const cash = GhgSaves.chunk(data, [0x80000003, 0x80000066, 0x4000057B]);
		if (!name || !cash || cash.end - cash.at !== 4)
			return null;
		return {
			name: new TextDecoder('windows-1252').decode(data.subarray(name.at, name.end)),
			cash: new DataView(data.buffer, data.byteOffset).getFloat32(cash.at, true),
		};
	}

	/**
	 * The save @p data of the file @p from as the file @p to has it: a mechanic carries its number
	 * (MECH_ID), and the game loads and saves the file of that number, whichever row was chosen
	 */
	static numbered(data, from, to) {
		const number = /\/mechanic(\d+)\.mek$/.exec(to);
		const id = from !== to && number && GhgSaves.chunk(data, [0x80000003, 0x80000066, 0x20000578]);
		if (!id || id.end - id.at !== 4)
			return data;
		const out = data.slice();
		new DataView(out.buffer).setInt32(id.at, Number(number[1]), true);
		return out;
	}

	/** The saves as a zip (null when there are none) */
	exportZip() {
		const files = this.files();
		return files.length ? new Blob([GhgSaves.zip(files)], { type: 'application/zip' }) : null;
	}

	/**
	 * Takes saves from @p fileList (a zip of them, or .mek files); asks before replacing any. Returns
	 * how many files were taken; whether the browser keeps them, this.error tells.
	 */
	async import(fileList) {
		const files = [];
		for (const file of fileList) {
			const data = new Uint8Array(await file.arrayBuffer());
			if (/\.zip$/i.test(file.name))
				files.push(...await GhgSaves.unzip(data));
			else
				files.push({ name: file.name, data });
		}
		const taken = [];
		for (const f of files) {
			const base = f.name.split(/[\\/]/).pop();
			// The original's Data\Mechanics\3.mek is the port's mechanic3.mek
			const name = /^(mechanic)?\d+\.mek$/i.test(base) ? base.toLowerCase().replace(/^\d/, 'mechanic$&') : base;
			if (/^mechanic\d+\.mek$/.test(name) || /\.(png|bmp|jpe?g)$/i.test(name))
				taken.push({ name, data: f.data });
		}
		if (!taken.length)
			return 0;
		await this.sync(); // (the saves as they are now, also after another tab)
		const replaced = taken.filter(f => this.exists(this.dir + '/' + f.name)).length;
		if (replaced && !confirm(`Replace ${replaced} save${replaced > 1 ? 's' : ''} of this browser?`))
			return 0;
		for (const f of taken)
			this.fs.writeFile(this.dir + '/' + f.name, f.data);
		await this.sync();
		return taken.length;
	}

	static crc32(data) {
		if (!GhgSaves.crcTable) {
			GhgSaves.crcTable = new Uint32Array(256);
			for (let n = 0; n < 256; n++) {
				let c = n;
				for (let k = 0; k < 8; k++)
					c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
				GhgSaves.crcTable[n] = c >>> 0;
			}
		}
		let c = 0xFFFFFFFF;
		for (let i = 0; i < data.length; i++)
			c = GhgSaves.crcTable[(c ^ data[i]) & 0xFF] ^ (c >>> 8);
		return (c ^ 0xFFFFFFFF) >>> 0;
	}

	/** A zip of @p files, stored (the saves are small and some are compressed already) */
	static zip(files) {
		const now = new Date();
		const time = (now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() >> 1);
		const date = ((now.getFullYear() - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDate();
		const parts = [], central = [];
		let offset = 0;
		for (const f of files) {
			const name = new TextEncoder().encode(f.name), crc = GhgSaves.crc32(f.data);
			const local = new DataView(new ArrayBuffer(30));
			local.setUint32(0, 0x04034B50, true);
			local.setUint16(4, 20, true);
			local.setUint16(10, time, true);
			local.setUint16(12, date, true);
			local.setUint32(14, crc, true);
			local.setUint32(18, f.data.length, true);
			local.setUint32(22, f.data.length, true);
			local.setUint16(26, name.length, true);
			const entry = new DataView(new ArrayBuffer(46));
			entry.setUint32(0, 0x02014B50, true);
			entry.setUint16(4, 20, true);
			entry.setUint16(6, 20, true);
			entry.setUint16(12, time, true);
			entry.setUint16(14, date, true);
			entry.setUint32(16, crc, true);
			entry.setUint32(20, f.data.length, true);
			entry.setUint32(24, f.data.length, true);
			entry.setUint16(28, name.length, true);
			entry.setUint32(42, offset, true);
			parts.push(new Uint8Array(local.buffer), name, f.data);
			central.push(new Uint8Array(entry.buffer), name);
			offset += 30 + name.length + f.data.length;
		}
		const size = central.reduce((n, p) => n + p.length, 0);
		const end = new DataView(new ArrayBuffer(22));
		end.setUint32(0, 0x06054B50, true);
		end.setUint16(8, files.length, true);
		end.setUint16(10, files.length, true);
		end.setUint32(12, size, true);
		end.setUint32(16, offset, true);
		const out = new Uint8Array(offset + size + 22);
		let p = 0;
		for (const part of parts.concat(central, [new Uint8Array(end.buffer)])) {
			out.set(part, p);
			p += part.length;
		}
		return out;
	}

	/** The files of a zip, stored or deflated: [{name, data}] */
	static async unzip(bytes) {
		const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
		let end = bytes.length - 22;
		while (end >= 0 && v.getUint32(end, true) !== 0x06054B50)
			end--;
		if (end < 0)
			throw new Error('not a zip file');
		const count = v.getUint16(end + 10, true);
		let p = v.getUint32(end + 16, true);
		const out = [];
		for (let i = 0; i < count; i++) {
			if (v.getUint32(p, true) !== 0x02014B50)
				throw new Error('a broken zip file');
			const method = v.getUint16(p + 10, true), stored = v.getUint32(p + 20, true);
			const nameLength = v.getUint16(p + 28, true), extra = v.getUint16(p + 30, true), comment = v.getUint16(p + 32, true);
			const local = v.getUint32(p + 42, true);
			const name = new TextDecoder().decode(bytes.subarray(p + 46, p + 46 + nameLength));
			p += 46 + nameLength + extra + comment;
			if (name.endsWith('/'))
				continue;
			const start = local + 30 + v.getUint16(local + 26, true) + v.getUint16(local + 28, true);
			let data = bytes.slice(start, start + stored);
			if (method === 8)
				data = new Uint8Array(await new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer());
			else if (method !== 0)
				continue;
			out.push({ name, data });
		}
		return out;
	}
}
