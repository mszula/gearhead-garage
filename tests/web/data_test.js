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

const BLOCK = 16384;
const cab = crypto.randomBytes(BLOCK * 20 + 1234);
const blockCount = Math.ceil(cab.length / BLOCK);
const start = [3, 4, 5, 0, 12], later = [];
for (let b = 0; b < blockCount; b++)
	if (!start.includes(b))
		later.push(b);

function manifest() {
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
	u32(1); // one file: 2 chunks and an overlay of 3 bytes, which the loader skips
	text('Data/Test.dat');
	u32(20000); u32(0); u32(10240); u32(2); u16(100); u16(200);
	u32(1); u32(0); u32(3); parts.push(Buffer.from('abc'));
	u32(start.length); start.forEach(u32);
	u32(later.length); later.forEach(u32);
	const all = Buffer.concat(parts);
	return all.buffer.slice(all.byteOffset, all.byteOffset + all.length);
}

/** A fetch of test.cab: ranges (unless @p ranges is false), some requests failing, a log of them;
 * with @p piece, a body that arrives in pieces of that many bytes (a stream's reader) */
function server({ ranges = true, failEvery = 0, corrupt = -1, piece = 0 } = {}) {
	const log = [];
	let n = 0;
	const fetch = async (url, opts) => {
		assert.strictEqual(url, 'data/test.cab');
		const m = /bytes=(\d+)-(\d+)/.exec(opts.headers.Range);
		log.push([+m[1], +m[2]]);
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
				if (at >= body.length)
					return { done: true };
				const value = new Uint8Array(body.subarray(at, at + piece));
				at += piece;
				return { done: false, value };
			} }) };
		}
		return res;
	};
	return { fetch, log };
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

function loader(fetch, events = {}, m = manifest()) {
	const context = vm.createContext({ navigator: {}, fetch, crypto: crypto.webcrypto, TextDecoder, setTimeout, clearTimeout,
	                                   console, Promise, Uint8Array, DataView, ArrayBuffer, Map, Set, Math, Error, Array, String });
	vm.runInContext(fs.readFileSync(path.join(__dirname, '../../web/data.js'), 'utf8') + '\nthis.GhgData = GhgData;', context);
	const g = new context.GhgData(m, 'data/', events);
	g.retryDelay = 1;
	return g;
}

async function readsMatch(g) {
	for (let i = 0; i < 40; i++) {
		const offset = Math.floor(Math.random() * (cab.length - 1)), length = 1 + Math.floor(Math.random() * Math.min(40000, cab.length - offset));
		const got = await g.read(offset, length);
		assert.ok(got && Buffer.from(got).equals(cab.subarray(offset, offset + length)), `read ${offset}+${length}`);
	}
}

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
