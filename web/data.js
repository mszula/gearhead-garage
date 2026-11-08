// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's data loader (docs/WEB.md): the 16 KB blocks of the CD's data1.cab that the
// game reads, fetched with range requests in the manifest's order (tools/web_manifest.py), checked
// against its hashes and kept in IndexedDB, so that a second visit fetches nothing. The game asks
// for the cabinet's bytes through read() (src/platform/web_data.cpp) and waits for them. The
// cabinet may be parts one after the other (format 2: the CD's, then updates.cab with the official
// updates' files), a file each on the server; a request stays within one.
'use strict';

class GhgData {
	/**
	 * @param manifest the manifest's bytes (ArrayBuffer)
	 * @param baseUrl the folder of the manifest and the cabinet (with a trailing slash)
	 * @param events onProgress(done, total) for the start's bytes (counted as they arrive),
	 *   onWait(waiting) while the game waits for the network, onError(message)
	 */
	constructor(manifest, baseUrl, events = {}) {
		this.events = events;
		this.parse(new DataView(manifest));
		for (const part of this.parts)
			part.url = baseUrl + part.name;
		this.blocks = new Map();   // index -> Uint8Array, got this session
		this.pending = new Map();  // index -> {promise, resolve, reject, priority, order}
		this.stored = new Set();   // indices kept in IndexedDB
		this.requests = 0;
		this.order = 0;
		this.waiting = 0;
		this.startDone = 0;         // the start's bytes in whole blocks got
		this.streaming = 0;         // and those of its blocks still arriving (the bar moves with them)
		this.held = false;         // the page frozen in the back-forward cache: nothing kept meanwhile
		this.background = !(navigator.connection && navigator.connection.saveData);
		this.retryDelay = 500; // ms before the first retry of a failed request, doubled for each next
	}

	static get MISS() { return 0; }
	static get START() { return 1; }
	static get LATER() { return 2; }

	parse(v) {
		const magic = i => v.getUint8(i) === 'GHGWEB?\0'.charCodeAt(i);
		const format = v.getUint8(6) - 48;
		if (![0, 1, 2, 3, 4, 5, 7].every(magic) || (format !== 1 && format !== 2))
			throw new Error('not a manifest of the game data');
		let p = 8;
		const u32 = () => { const x = v.getUint32(p, true); p += 4; return x; };
		const u16 = () => { const x = v.getUint16(p, true); p += 2; return x; };
		const text = () => { const n = u16(); const s = new TextDecoder().decode(new Uint8Array(v.buffer, p, n)); p += n; return s; };
		this.cabSize = u32();
		this.cabKey = Array.from(new Uint8Array(v.buffer, p, 32), b => b.toString(16).padStart(2, '0')).join('');
		p += 32;
		this.blockSize = u32();
		this.blockCount = u32();
		this.hashes = new Uint8Array(v.buffer, p, this.blockCount * 32);
		p += this.blockCount * 32;
		// The parts: {name, size, first block, last block} (format 1: the cabinet alone)
		this.parts = [];
		if (format === 2) {
			for (let n = u32(); n > 0; n--) {
				const name = text(), size = u32(), first = u32();
				this.parts.push({ name, size, first, last: first + Math.ceil(size / this.blockSize) - 1 });
			}
		} else {
			this.parts.push({ name: text(), size: this.cabSize, first: 0, last: this.blockCount - 1 });
		}
		this.cabName = this.parts[0].name;
		const files = u32();
		for (let f = 0; f < files; f++) {
			text();
			p += 12;
			const chunks = u32(); // (not "p += u32()": p would be read before u32() moves it)
			p += 2 * chunks;
			const overlays = u32();
			for (let o = 0; o < overlays; o++) {
				p += 4;
				const length = u32();
				p += length;
			}
		}
		const list = () => { const n = u32(); const a = []; for (let i = 0; i < n; i++) a.push(u32()); return a; };
		this.start = list();
		this.later = list();
		this.startSet = new Set(this.start);
		this.needed = new Set(this.start.concat(this.later));
		this.startTotal = this.start.reduce((sum, b) => sum + this.blockLength(b), 0);
	}

	/** The part block @p index is in */
	partOf(index) {
		return this.parts.find(part => index >= part.first && index <= part.last);
	}

	blockLength(index) {
		const part = this.partOf(index);
		return Math.min(this.blockSize, part.size - (index - part.first) * this.blockSize);
	}

	/** Opens the cache: what earlier visits kept */
	async open() {
		try {
			this.db = await new Promise((resolve, reject) => {
				const req = indexedDB.open('gearhead-garage', 1);
				req.onupgradeneeded = () => req.result.createObjectStore('blocks');
				req.onsuccess = () => resolve(req.result);
				req.onerror = () => reject(req.error);
			});
			const keys = await this.request(this.store('readonly').getAllKeys(IDBKeyRange.bound([this.cabKey, 0], [this.cabKey, Infinity])));
			for (const k of keys)
				this.stored.add(k[1]);
		} catch (e) {
			this.db = null; // no cache (a private window): everything comes from the network
		}
		for (const b of this.start)
			if (this.stored.has(b))
				this.startDone += this.blockLength(b);
		this.progress();
	}

	store(mode) {
		return this.db.transaction('blocks', mode).objectStore('blocks');
	}

	request(req) {
		return new Promise((resolve, reject) => {
			req.onsuccess = () => resolve(req.result);
			req.onerror = () => reject(req.error);
		});
	}

	/** Starts fetching: the start's blocks in reading order, then (unless data is saved) the rest */
	begin() {
		this.preload(this.start.filter(b => this.stored.has(b)));
		for (const b of this.start)
			this.want(b, GhgData.START);
		if (this.background)
			for (const b of this.later)
				this.want(b, GhgData.LATER);
	}

	/** The cabinet's bytes [offset, offset + length): what the game reads */
	async read(offset, length) {
		const first = Math.floor(offset / this.blockSize), last = Math.floor((offset + length - 1) / this.blockSize);
		const parts = [];
		let waited = false;
		for (let b = first; b <= last; b++) {
			if (!this.blocks.has(b) && !waited) {
				waited = true;
				this.wait(true);
			}
			parts.push(this.want(b, GhgData.MISS));
		}
		try {
			const blocks = await Promise.all(parts);
			const out = new Uint8Array(length);
			for (let b = first; b <= last; b++) {
				const block = blocks[b - first], start = b * this.blockSize;
				const from = Math.max(offset, start), to = Math.min(offset + length, start + block.length);
				out.set(block.subarray(from - start, to - start), from - offset);
			}
			return out;
		} catch (e) {
			this.fail(e);
			return null;
		} finally {
			if (waited)
				this.wait(false);
		}
	}

	wait(on) {
		this.waiting += on ? 1 : -1;
		if (this.events.onWait)
			this.events.onWait(this.waiting > 0);
	}

	fail(e) {
		if (this.events.onError)
			this.events.onError(String(e && e.message || e));
	}

	progress() {
		if (this.events.onProgress)
			this.events.onProgress(this.startDone + this.streaming, this.startTotal);
	}

	/** A promise of block @p index; a higher priority (lower number) moves it up the queue */
	want(index, priority) {
		const got = this.blocks.get(index);
		if (got)
			return Promise.resolve(got);
		const known = this.pending.has(index);
		const p = this.entry(index, priority);
		if (!known) {
			if (this.stored.has(index))
				this.load(index, p);
			else
				this.pump();
		}
		return p.promise;
	}

	/** The pending entry of block @p index, made or moved up to @p priority (nothing is sent) */
	entry(index, priority) {
		let p = this.pending.get(index);
		if (p) {
			if (priority < p.priority && !p.fetching) {
				p.priority = priority;
				p.order = this.order++;
			}
			return p;
		}
		p = { priority, order: this.order++, fetching: false };
		p.promise = new Promise((resolve, reject) => { p.resolve = resolve; p.reject = reject; });
		p.promise.catch(() => {}); // a failed block nobody waits for (a neighbour in a range) is no error
		this.pending.set(index, p);
		return p;
	}

	/** Reads the kept blocks @p indices in one transaction (the start of a later visit) */
	preload(indices) {
		if (!indices.length)
			return;
		const store = this.store('readonly');
		for (const b of indices) {
			const p = this.entry(b, GhgData.START);
			if (p.fetching || this.blocks.has(b))
				continue;
			p.fetching = true;
			const req = store.get([this.cabKey, b]);
			const missing = () => {
				this.stored.delete(b);
				p.fetching = false;
				this.pump();
			};
			req.onsuccess = () => req.result ? this.got(b, new Uint8Array(req.result), false) : missing();
			req.onerror = missing;
		}
	}

	async load(index, p) {
		p.fetching = true;
		try {
			const data = await this.request(this.store('readonly').get([this.cabKey, index]));
			if (data) {
				this.got(index, new Uint8Array(data), false);
				return;
			}
		} catch (e) {
			// fetched instead
		}
		this.stored.delete(index);
		p.fetching = false;
		this.pump();
	}

	/**
	 * Sends requests while fewer than 4 are under way: the most wanted block and its neighbours.
	 * The background waits while the start or the game wants anything, so as not to share the line.
	 */
	pump() {
		while (this.requests < 4) {
			let best = -1, bp = null, urgent = false;
			for (const [index, p] of this.pending) {
				urgent = urgent || p.priority < GhgData.LATER;
				if (!p.fetching && (!bp || p.priority < bp.priority || (p.priority === bp.priority && p.order < bp.order))) {
					best = index;
					bp = p;
				}
			}
			if (!bp || (bp.priority === GhgData.LATER && urgent))
				return;
			// The blocks after it that are wanted as much (or, for a miss, will be), up to 512 KB, in
			// the same part
			let last = best;
			const end = this.partOf(best).last;
			while (last - best < 31 && last + 1 <= end && !this.blocks.has(last + 1) && !this.stored.has(last + 1)) {
				const next = this.pending.get(last + 1);
				if (next ? next.fetching || next.priority > bp.priority : !(bp.priority === GhgData.MISS && this.needed.has(last + 1)))
					break;
				last++;
			}
			for (let b = best; b <= last; b++)
				this.entry(b, bp.priority).fetching = true;
			this.fetchRange(best, last);
		}
	}

	async fetchRange(first, last) {
		this.requests++;
		const part = this.partOf(first);
		const from = (first - part.first) * this.blockSize, to = Math.min(part.size, (last + 1 - part.first) * this.blockSize) - 1;
		let error = null;
		for (let attempt = 0; attempt < 5; attempt++) {
			if (attempt)
				await new Promise(r => setTimeout(r, this.retryDelay * 2 ** (attempt - 1)));
			const partial = new Map(); // block -> its bytes in this.streaming
			try {
				const res = await fetch(part.url, { headers: { Range: `bytes=${from}-${to}` } });
				if (res.status !== 206 && res.status !== 200)
					throw new Error(`${part.name}: HTTP ${res.status}`);
				// A server without ranges sends the whole file: keep every block of it
				const base = res.status === 200 ? 0 : from;
				const lo = res.status === 200 ? part.first : first, hi = res.status === 200 ? part.last : last;
				const offset = b => (b - part.first) * this.blockSize - base;
				const body = await this.readBody(res, lo, hi, offset, partial);
				if (res.status === 200 && body.length !== part.size)
					throw new Error(`${part.name}: ${body.length} bytes instead of ${part.size}`);
				for (let b = lo; b <= hi; b++) {
					const block = body.slice(offset(b), offset(b) + this.blockLength(b));
					if (block.length !== this.blockLength(b) || !await this.verify(b, block))
						throw new Error(`${part.name}: block ${b} does not match the manifest`);
					// (its bytes move from the arriving to the got)
					this.streaming -= partial.get(b) || 0;
					partial.delete(b);
					if (!this.blocks.has(b))
						this.got(b, block, true);
				}
				error = null;
				break;
			} catch (e) {
				error = e;
			} finally {
				for (const n of partial.values())
					this.streaming -= n;
			}
		}
		this.requests--;
		if (error)
			for (let b = first; b <= last; b++) {
				const p = this.pending.get(b);
				if (p) {
					this.pending.delete(b);
					p.reject(error);
				}
			}
		this.pump();
	}

	/**
	 * The body of @p res, its bytes of the start's blocks lo..hi (still wanted) counted in
	 * this.streaming as they arrive and in @p partial per block; @p offset(b) is block b's in the body
	 */
	async readBody(res, lo, hi, offset, partial) {
		if (!res.body || !res.body.getReader)
			return new Uint8Array(await res.arrayBuffer());
		const reader = res.body.getReader(), chunks = [];
		let received = 0;
		for (;;) {
			const { done, value } = await reader.read();
			if (done)
				break;
			chunks.push(value);
			received += value.length;
			let moved = false;
			for (let b = lo; b <= hi; b++) {
				if (!this.startSet.has(b) || this.blocks.has(b))
					continue;
				const n = Math.max(0, Math.min(this.blockLength(b), received - offset(b))), was = partial.get(b) || 0;
				if (n !== was) {
					partial.set(b, n);
					this.streaming += n - was;
					moved = true;
				}
			}
			if (moved)
				this.progress();
		}
		const body = new Uint8Array(received);
		let at = 0;
		for (const c of chunks) {
			body.set(c, at);
			at += c.length;
		}
		return body;
	}

	async verify(index, block) {
		const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', block));
		const want = this.hashes.subarray(index * 32, index * 32 + 32);
		return digest.every((x, i) => x === want[i]);
	}

	got(index, block, fetched) {
		this.blocks.set(index, block);
		if (fetched && this.db && !this.held) {
			try {
				this.store('readwrite').put(block.buffer.byteLength === block.length ? block.buffer : block.slice().buffer,
				                            [this.cabKey, index]);
				this.stored.add(index);
			} catch (e) {
				// kept for this visit only
			}
		}
		if (fetched && this.startSet.has(index)) {
			this.startDone += block.length;
			this.progress();
		}
		const p = this.pending.get(index);
		if (p) {
			this.pending.delete(index);
			p.resolve(block);
		}
	}

	/** Forgets the downloaded game */
	async clear() {
		if (this.db)
			await this.request(this.store('readwrite').delete(IDBKeyRange.bound([this.cabKey, 0], [this.cabKey, Infinity])));
		this.stored.clear();
	}
}
