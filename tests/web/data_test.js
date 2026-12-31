// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's data loader (web/data.js) in Node, without the game's data: a made-up
// cabinet and manifest, a fetch that answers ranges (or the whole file, or fails now and then).
//   node tests/web/data_test.js
'use strict';
const assert = require('assert');
const crypto = require('crypto');
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const fake = require('./fake_browser.js');

const BLOCK = 16384;
const cab = crypto.randomBytes(BLOCK * 20 + 1234);
const blockCount = Math.ceil(cab.length / BLOCK);
const start = [3, 4, 5, 0, 12], later = [];
for (let b = 0; b < blockCount; b++)
	if (!start.includes(b))
		later.push(b);

/** test.cab's manifest; with @p files ([offset, end] each) an optional pack's: those files, nothing at the start */
function manifest(files = null) {
	const parts = [];
	const u32 = x => { const b = Buffer.alloc(4); b.writeUInt32LE(x); parts.push(b); };
	const u16 = x => { const b = Buffer.alloc(2); b.writeUInt16LE(x); parts.push(b); };
	const text = s => { u16(s.length); parts.push(Buffer.from(s)); };
	parts.push(Buffer.from('GHGWEB1\0', 'latin1'));
	u32(cab.length);
	parts.push(crypto.createHash('sha256').update(cab).digest());
	u32(BLOCK);
	u32(blockCount);
	for (let b = 0; b < blockCount; b++)
		parts.push(crypto.createHash('sha256').update(cab.subarray(b * BLOCK, (b + 1) * BLOCK)).digest());
	text('test.cab');
	if (files) {
		u32(files.length);
		for (const [offset, end] of files) {
			const chunks = [];
			for (let left = end - offset; left > 0; left -= chunks[chunks.length - 1])
				chunks.push(Math.min(left, 9000));
			text('Test.car');
			u32(chunks.length * 10240); u32(offset); u32(10240); u32(chunks.length);
			chunks.forEach(n => u16(n - 2));
			u32(1); u32(0); u32(3); parts.push(Buffer.from('abc'));
		}
		u32(0); u32(0);
	} else {
		u32(1); // one file: 2 chunks and an overlay of 3 bytes, which the loader skips
		text('Data/Test.dat');
		u32(20000); u32(0); u32(10240); u32(2); u16(100); u16(200);
		u32(1); u32(0); u32(3); parts.push(Buffer.from('abc'));
		u32(start.length); start.forEach(u32);
		u32(later.length); later.forEach(u32);
	}
	const all = Buffer.concat(parts);
	return all.buffer.slice(all.byteOffset, all.byteOffset + all.length);
}

/** A fetch of test.cab: ranges (unless @p ranges is false), some requests failing, a log of them;
 * with @p piece, a body that arrives in pieces of that many bytes (a stream's reader), counted in
 * sent.bytes; while state.down is set every request fails, with that status or (true) as without a line */
function server({ ranges = true, failEvery = 0, corrupt = -1, piece = 0, down = false } = {}) {
	const log = [], state = { down, bytes: 0 };
	let n = 0;
	const fetch = async (url, opts) => {
		assert.strictEqual(url, 'data/test.cab');
		const m = /bytes=(\d+)-(\d+)/.exec(opts.headers.Range);
		log.push([+m[1], +m[2]]);
		if (state.down === true)
			throw new TypeError('Failed to fetch');
		if (state.down)
			return { status: state.down };
		if (failEvery && ++n % failEvery === 0)
			return { status: 503, arrayBuffer: async () => new ArrayBuffer(0) };
		const body = Buffer.from(ranges ? cab.subarray(+m[1], +m[2] + 1) : cab);
		if (corrupt >= 0 && ranges && +m[1] <= corrupt * BLOCK && corrupt * BLOCK <= +m[2])
			body[corrupt * BLOCK - +m[1]] ^= 0xFF;
		await new Promise(r => setTimeout(r, 1));
		const res = { status: ranges ? 206 : 200, arrayBuffer: async () => body.buffer.slice(body.byteOffset, body.byteOffset + body.length) };
		if (piece) {
			let at = 0;
			res.body = { getReader: () => ({ read: async () => {
				await new Promise(r => setTimeout(r, 1));
				if (state.down || opts.signal.aborted)
					throw new TypeError('network error');
				if (at >= body.length)
					return { done: true };
				const value = new Uint8Array(body.subarray(at, at + piece));
				at += piece;
				state.bytes += value.length;
				return { done: false, value };
			} }) };
		}
		return res;
	};
	return { fetch, log, state };
}

// Format 2: test.cab and updates.cab one after the other, the second from the block after the first
const upd = crypto.randomBytes(BLOCK * 5 + 777);
const updFirst = blockCount;
const whole = Buffer.concat([cab, Buffer.alloc(updFirst * BLOCK - cab.length), upd]);
const wholeBlocks = updFirst + Math.ceil(upd.length / BLOCK);

function manifest2() {
	const parts = [];
	const u32 = x => { const b = Buffer.alloc(4); b.writeUInt32LE(x); parts.push(b); };
	const u16 = x => { const b = Buffer.alloc(2); b.writeUInt16LE(x); parts.push(b); };
	const text = s => { u16(s.length); parts.push(Buffer.from(s)); };
	const length = b => b < updFirst ? Math.min(BLOCK, cab.length - b * BLOCK) : Math.min(BLOCK, upd.length - (b - updFirst) * BLOCK);
	parts.push(Buffer.from('GHGWEB2\0', 'latin1'));
	u32(whole.length);
	parts.push(crypto.createHash('sha256').update(Buffer.concat([cab, upd])).digest());
	u32(BLOCK);
	u32(wholeBlocks);
	for (let b = 0; b < wholeBlocks; b++)
		parts.push(crypto.createHash('sha256').update(whole.subarray(b * BLOCK, b * BLOCK + length(b))).digest());
	u32(2);
	text('test.cab'); u32(cab.length); u32(0);
	text('updates.cab'); u32(upd.length); u32(updFirst);
	u32(0); // no files: the loader only skips them
	u32(2); u32(0); u32(updFirst + 1);
	u32(0);
	const all = Buffer.concat(parts);
	return all.buffer.slice(all.byteOffset, all.byteOffset + all.length);
}

/** A fetch of test.cab and updates.cab, each with its own ranges (unless @p ranges is false) */
function server2({ ranges = true } = {}) {
	const log = [];
	const fetch = async (url, opts) => {
		const file = { 'data/test.cab': cab, 'data/updates.cab': upd }[url];
		assert.ok(file, url);
		const m = /bytes=(\d+)-(\d+)/.exec(opts.headers.Range);
		assert.ok(+m[2] < file.length, `${url} ${m[0]} beyond its ${file.length} bytes`);
		log.push([url, +m[1], +m[2]]);
		const body = Buffer.from(ranges ? file.subarray(+m[1], +m[2] + 1) : file);
		await new Promise(r => setTimeout(r, 1));
		return { status: ranges ? 206 : 200, arrayBuffer: async () => body.buffer.slice(body.byteOffset, body.byteOffset + body.length) };
	};
	return { fetch, log };
}

function loader(fetch, events = {}, m = manifest(), browser = {}, how = undefined) {
	const context = vm.createContext({ navigator: browser.navigator || { locks: browser.locks }, indexedDB: browser.indexedDB, IDBKeyRange: fake.IDBKeyRange,
	                                   addEventListener: browser.addEventListener, AbortController, fetch, crypto: crypto.webcrypto, TextDecoder, setTimeout, clearTimeout,
	                                   console, Promise, Uint8Array, DataView, ArrayBuffer, Map, Set, Math, Error, Array, String });
	vm.runInContext(fs.readFileSync(path.join(__dirname, '../../web/data.js'), 'utf8') + '\nthis.GhgData = GhgData;', context);
	const g = new context.GhgData(m, 'data/', events, how);
	g.retryDelay = 1;
	return g;
}

// An optional pack's files, which share blocks 5 and 12
const packed = [[0, BLOCK * 5 + 8000], [BLOCK * 5 + 8000, BLOCK * 12 + 5000], [BLOCK * 12 + 5000, cab.length]];
const pack = (fetch, events = {}, browser = {}) => loader(fetch, events, manifest(packed), browser, { optional: true });

async function readsMatch(g) {
	for (let i = 0; i < 40; i++) {
		const offset = Math.floor(Math.random() * (cab.length - 1)), length = 1 + Math.floor(Math.random() * Math.min(40000, cab.length - offset));
		const got = await g.read(offset, length);
		assert.ok(got && Buffer.from(got).equals(cab.subarray(offset, offset + length)), `read ${offset}+${length}`);
	}
}

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
const loaded = async g => { while (g.pending.size) await wait(5); };

const tests = {
	async 'the manifest is parsed'() {
		const g = loader(server().fetch);
		assert.strictEqual(g.cabName, 'test.cab');
		assert.strictEqual(g.blockCount, blockCount);
		assert.deepStrictEqual(Array.from(g.start), start);
		assert.strictEqual(g.later.length, later.length);
		assert.strictEqual(g.startTotal, start.length * BLOCK);
	},
	async 'reads give the cabinet, through failing requests'() {
		const s = server({ failEvery: 3 });
		const g = loader(s.fetch);
		await g.open();
		await readsMatch(g);
	},
	async 'a server without ranges sends everything once'() {
		const s = server({ ranges: false });
		const g = loader(s.fetch);
		await g.open();
		await readsMatch(g);
		while (g.requests)
			await new Promise(r => setTimeout(r, 5));
		assert.strictEqual(g.blocks.size, blockCount);
		assert.ok(s.log.length <= 4, `${s.log.length} requests`);
	},
	async 'the start comes first, the background after it'() {
		const s = server();
		const g = loader(s.fetch);
		let progress = 0;
		g.events.onProgress = (done, total) => { progress = done / total; };
		await g.open();
		g.begin();
		while (g.pending.size)
			await new Promise(r => setTimeout(r, 5));
		assert.strictEqual(progress, 1);
		const blocksOf = ([a, b]) => { const out = []; for (let x = Math.floor(a / BLOCK); x <= Math.floor(b / BLOCK); x++) out.push(x); return out; };
		const firstLater = s.log.findIndex(r => blocksOf(r).some(b => !start.includes(b)));
		const lastStart = s.log.reduce((last, r, i) => blocksOf(r).some(b => start.includes(b)) ? i : last, -1);
		assert.ok(lastStart < firstLater, `start request ${lastStart} after background request ${firstLater}`);
		assert.strictEqual(g.blocks.size, blockCount);
	},
	async 'two parts: the manifest is parsed'() {
		const g = loader(server2().fetch, {}, manifest2());
		assert.strictEqual(g.parts.length, 2);
		assert.strictEqual(g.parts[1].url, 'data/updates.cab');
		assert.strictEqual(g.parts[1].first, updFirst);
		assert.strictEqual(g.blockCount, wholeBlocks);
		assert.strictEqual(g.blockLength(updFirst - 1), cab.length - (updFirst - 1) * BLOCK);
		assert.strictEqual(g.blockLength(wholeBlocks - 1), 777);
		assert.strictEqual(g.startTotal, BLOCK * 2);
	},
	async 'two parts: reads give the whole, each from its file'() {
		const s = server2();
		const g = loader(s.fetch, {}, manifest2());
		await g.open();
		for (let i = 0; i < 40; i++) {
			const inUpd = i % 2 === 1, base = inUpd ? updFirst * BLOCK : 0, size = inUpd ? upd.length : cab.length;
			const offset = Math.floor(Math.random() * (size - 1)), length = 1 + Math.floor(Math.random() * Math.min(40000, size - offset));
			const got = await g.read(base + offset, length);
			assert.ok(got && Buffer.from(got).equals((inUpd ? upd : cab).subarray(offset, offset + length)), `read ${base + offset}+${length}`);
		}
		assert.ok(s.log.some(r => r[0] === 'data/updates.cab') && s.log.some(r => r[0] === 'data/test.cab'));
	},
	async 'two parts: a server without ranges sends each file once'() {
		const s = server2({ ranges: false });
		const g = loader(s.fetch, {}, manifest2());
		await g.open();
		await g.read(updFirst * BLOCK + 100, 50);
		await g.read(5, 50);
		while (g.requests)
			await new Promise(r => setTimeout(r, 5));
		assert.strictEqual(g.blocks.size, wholeBlocks);
	},
	async 'the bytes of the start count as they arrive'() {
		const g = loader(server({ piece: 4000 }).fetch);
		const seen = [];
		g.events.onProgress = (done, total) => seen.push([done, total]);
		await g.open();
		g.begin();
		while (g.pending.size)
			await new Promise(r => setTimeout(r, 5));
		const total = start.length * BLOCK;
		assert.ok(seen.some(([done]) => done > 0 && done % BLOCK !== 0), 'no progress inside a block');
		for (let i = 1; i < seen.length; i++)
			assert.ok(seen[i][0] >= seen[i - 1][0], `progress went back at ${i}: ${seen[i - 1][0]} -> ${seen[i][0]}`);
		assert.deepStrictEqual(seen[seen.length - 1], [total, total]);
		assert.strictEqual(g.streaming, 0);
		assert.strictEqual(g.startDone, total);
	},
	async 'a block that does not match is an error'() {
		let error = '';
		const g = loader(server({ corrupt: 7 }).fetch, { onError: m => { error = m; } });
		await g.open();
		assert.strictEqual(await g.read(7 * BLOCK + 5, 10), null);
		assert.ok(/block 7/.test(error), error);
		assert.ok(await g.read(0, 100));
	},
	async 'an outage, however long, ends by itself'() {
		for (const down of [true, 503]) {
			const s = server({ down, piece: 4000 }), told = [];
			let error = '';
			const g = loader(s.fetch, { onError: m => { error = m; }, onTrouble: on => { if (told[told.length - 1] !== on) told.push(on); } });
			g.retryLimit = 2;
			await g.open();
			g.begin();
			const read = g.read(5 * BLOCK, 100);
			while (s.log.length < 40) // (5 tries were all there were)
				await wait(5);
			assert.deepStrictEqual(told, [true]);
			s.state.down = false;
			assert.ok(Buffer.from(await read).equals(cab.subarray(5 * BLOCK, 5 * BLOCK + 100)));
			while (s.state.bytes < 100000)
				await wait(1);
			s.state.down = true; // (and once more, in the middle of the answers)
			await wait(20);
			s.state.down = false;
			await loaded(g);
			assert.strictEqual(error, '');
			assert.strictEqual(told[told.length - 1], false);
			assert.strictEqual(g.blocks.size, blockCount);
			assert.strictEqual(g.streaming, 0);
			assert.strictEqual(g.startDone, g.startTotal);
		}
	},
	async 'an outage is not hammered, and over as soon as the line is back'() {
		const listeners = [], s = server({ down: true });
		const g = loader(s.fetch, {}, manifest(), { addEventListener: (type, fn) => listeners.push([type, fn]) });
		g.retryDelay = g.retryLimit = 1e6;
		await g.open();
		g.begin();
		await wait(50);
		assert.ok(s.log.length <= 4, `${s.log.length} requests in the pause`);
		s.state.down = false;
		listeners.filter(([type]) => type === 'online').forEach(([, fn]) => fn());
		await loaded(g);
		assert.strictEqual(g.blocks.size, blockCount);
	},
	async 'what the game waits for does not wait for the pause'() {
		const s = server({ down: true });
		const g = loader(s.fetch);
		g.retryDelay = g.retryLimit = 1e6;
		await g.open();
		g.begin();
		await wait(20);
		s.state.down = false;
		assert.ok(await g.read(9 * BLOCK, 10));
		await loaded(g);
	},
	async 'data the server does not have is an error'() {
		const errors = [], s = server({ down: 404 });
		const g = loader(s.fetch, { onError: (m, inGame) => errors.push([m, inGame]) });
		g.retryLimit = 2;
		await g.open();
		g.begin();
		while (!errors.length)
			await wait(5);
		assert.ok(/HTTP 404/.test(errors[0][0]) && !errors[0][1], errors[0].join());
		assert.strictEqual(await g.read(5 * BLOCK, 10), null);
		assert.strictEqual(errors[errors.length - 1][1], true);
	},
	async 'a request that stalls is made again'() {
		const s = server();
		let stalled = 0;
		const g = loader((url, opts) => stalled++ ? s.fetch(url, opts) :
			new Promise((resolve, reject) => opts.signal.addEventListener('abort', () => reject(new Error('aborted')))));
		g.stallLimit = 10;
		await g.open();
		assert.ok(await g.read(0, 10));
	},
	async 'a server without ranges: the start is not sent four times'() {
		const s = server({ ranges: false, piece: 16000 });
		const g = loader(s.fetch);
		await g.open();
		g.begin();
		await loaded(g);
		assert.strictEqual(g.blocks.size, blockCount);
		assert.ok(s.state.bytes < cab.length * 1.2, `${s.state.bytes} bytes for a file of ${cab.length}`);
	},
	async 'a later visit after the start alone was kept: the rest still comes'() {
		for (const read of [false, true]) {
			const browser = { indexedDB: fake.indexedDB() };
			const g = loader(server().fetch, {}, manifest(), browser);
			g.background = false; // (left before the rest came)
			await g.open();
			g.begin();
			await loaded(g);
			await wait(20);
			const next = loader(server().fetch, {}, manifest(), browser);
			await next.open();
			assert.strictEqual(next.startDone, next.startTotal);
			assert.strictEqual(next.stored.size, start.length);
			next.begin();
			const last = blockCount - 1;
			if (read)
				assert.ok(await Promise.race([next.read(last * BLOCK, 10), wait(1000)]), 'the game waits for good');
			await Promise.race([loaded(next), wait(1000)]);
			assert.strictEqual(next.pending.size, 0, 'the background does not begin');
		}
	},
	async 'an earlier version\'s blocks go, unless a tab plays from them'() {
		const browser = { indexedDB: fake.indexedDB(), locks: fake.locks() };
		const keys = () => new Set([...browser.indexedDB.databases.get('gearhead-garage').get('blocks').values()].map(([key]) => key[0]));
		const old = loader(server2().fetch, {}, manifest2(), browser);
		await old.open();
		await old.read(0, 10);
		await wait(20);
		const g = loader(server().fetch, {}, manifest(), browser);
		await g.open();
		await g.read(0, 10);
		await wait(20);
		assert.deepStrictEqual(keys(), new Set([old.cabKey, g.cabKey]));
		await g.forgetOthers();
		assert.deepStrictEqual(keys(), new Set([old.cabKey, g.cabKey]), 'an open tab lost its blocks');
		browser.locks = fake.locks(); // (the old tab is closed)
		const next = loader(server().fetch, {}, manifest(), browser);
		await next.open();
		await next.forgetOthers();
		assert.deepStrictEqual(keys(), new Set([g.cabKey]));
		const without = loader(server2().fetch, {}, manifest2(), { indexedDB: browser.indexedDB });
		await without.open();
		await without.forgetOthers();
		assert.deepStrictEqual(keys(), new Set([g.cabKey]), 'deleted without knowing who uses them');
	},
	async 'an optional pack: a file comes whole at its first read, and only the last one stays'() {
		const s = server(), browser = { indexedDB: fake.indexedDB() };
		let idle = 0;
		const g = pack(s.fetch, { onIdle: () => idle++ }, browser);
		await g.open();
		g.begin();
		assert.strictEqual(s.log.length, 0, 'something is fetched before the game asks');
		const [from, end] = packed[1];
		const got = await g.read(from, 2);
		assert.ok(Buffer.from(got).equals(cab.subarray(from, from + 2)));
		await loaded(g);
		assert.deepStrictEqual(s.log, [[5 * BLOCK, 13 * BLOCK - 1]]);
		assert.strictEqual(idle, 1);
		for (let at = from; at < end; at += 9000)
			assert.ok(Buffer.from(await g.read(at, Math.min(9000, end - at))).equals(cab.subarray(at, Math.min(at + 9000, end))));
		assert.strictEqual(s.log.length, 1);
		// The next file: the block they share is there already
		assert.ok(await g.read(packed[2][0], 10));
		await loaded(g);
		assert.deepStrictEqual(s.log.slice(1), [[13 * BLOCK, cab.length - 1]]);
		assert.deepStrictEqual([...g.blocks.keys()].sort((a, b) => a - b), Array.from({ length: blockCount - 12 }, (x, i) => 12 + i));
		// The first again, and in a later visit: from the cache
		await wait(20);
		assert.ok(Buffer.from(await g.read(from, end - from)).equals(cab.subarray(from, end)));
		const next = pack(s.fetch, {}, browser);
		await next.open();
		assert.ok(Buffer.from(await next.read(from, end - from)).equals(cab.subarray(from, end)));
		assert.strictEqual(s.log.length, 2);
	},
	async 'an optional pack that does not come is given up soon, and comes again later'() {
		for (const down of [true, 503, 404]) {
			const s = server({ down }), troubles = [], errors = [];
			const g = pack(s.fetch, { onTrouble: on => troubles.push(on), onError: (message, inGame) => errors.push(inGame) });
			await g.open();
			assert.strictEqual(await Promise.race([g.read(0, 10), wait(1000)]), null, `down ${down}: the game waits for good`);
			assert.deepStrictEqual(errors, [true]);
			assert.strictEqual(troubles[troubles.length - 1], false, 'the sign stays');
			assert.strictEqual(g.pending.size, 0);
			assert.strictEqual(g.waiting, 0);
			// For a moment the next file is not even asked for
			const requests = s.log.length;
			assert.strictEqual(await g.read(packed[2][0], 10), null);
			assert.strictEqual(s.log.length, requests);
			s.state.down = false;
			g.restUntil = 0;
			assert.ok(await g.read(0, 10));
		}
	},
	async 'an optional pack without a connection: what is kept plays, the rest is not waited for'() {
		const s = server(), browser = { indexedDB: fake.indexedDB(), navigator: { onLine: true } };
		const g = pack(s.fetch, {}, browser);
		await g.open();
		assert.ok(await g.read(0, 10));
		await loaded(g);
		await wait(20);
		browser.navigator.onLine = false;
		s.state.down = true;
		assert.strictEqual(await g.read(packed[2][0] + BLOCK, 10), null);
		assert.strictEqual(s.log.length, 1);
		assert.ok(Buffer.from(await g.read(0, packed[0][1])).equals(cab.subarray(0, packed[0][1])));
	},
	async 'the background makes room for the optional pack'() {
		const s = server();
		let busy = true;
		const g = loader(s.fetch, { busy: () => busy });
		await g.open();
		g.begin();
		while (g.startDone < g.startTotal)
			await wait(5);
		await wait(20);
		assert.strictEqual(g.blocks.size, start.length);
		assert.ok(await g.read(BLOCK * 20, 10)); // (what the game waits for comes all the same)
		busy = false;
		g.pump();
		await loaded(g);
		assert.strictEqual(g.blocks.size, blockCount);
	},
	async 'the game\'s data and the optional pack leave each other\'s blocks be'() {
		const browser = { indexedDB: fake.indexedDB(), locks: fake.locks() };
		const keys = () => new Set([...browser.indexedDB.databases.get('gearhead-garage').get('blocks').values()].map(([key]) => key[0]));
		const g = loader(server().fetch, {}, manifest(), browser), cars = pack(server().fetch, {}, browser);
		for (const one of [g, cars]) {
			await one.open();
			await one.read(0, 10);
		}
		await wait(20);
		browser.locks = fake.locks();
		for (const one of [loader(server().fetch, {}, manifest(), browser), pack(server().fetch, {}, browser)]) {
			await one.open();
			await one.forgetOthers();
		}
		assert.notStrictEqual(g.cabKey, cars.cabKey);
		assert.deepStrictEqual(keys(), new Set([g.cabKey, cars.cabKey]));
	},
};

(async () => {
	let failed = 0;
	for (const [name, fn] of Object.entries(tests)) {
		try {
			await fn();
		} catch (e) {
			failed++;
			console.log(`FAIL ${name}: ${e.message}`);
		}
	}
	console.log(`${Object.keys(tests).length} tests, ${failed} failed`);
	process.exitCode = failed ? 1 : 0;
})();
