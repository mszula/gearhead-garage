// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's saves (web/saves.js) in Node, without the game: several tabs of one browser,
// each with a folder of its own, and the IndexedDB they share, which fails when told to.
//   node tests/web/saves_test.js
'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const fake = require('./fake_browser.js');

const source = fs.readFileSync(path.join(__dirname, '../../web/saves.js'), 'utf8') + '\nthis.GhgSaves = GhgSaves;';

/** A folder in memory with the calls of Emscripten's FS that the saves use */
function folder(clock) {
	const nodes = new Map([['/', { mode: 0o40777 }]]);
	const node = p => { if (!nodes.has(p)) throw new Error('no ' + p); return nodes.get(p); };
	const self = {
		stat: node,
		isDir: mode => (mode & 0o170000) === 0o40000,
		isFile: mode => (mode & 0o170000) === 0o100000,
		mkdir: p => { nodes.set(p, { mode: 0o40777, mtime: new Date(clock.now) }); },
		mkdirTree: p => { for (let i = p.indexOf('/', 1); i !== -1; i = p.indexOf('/', i + 1)) if (!nodes.has(p.slice(0, i))) self.mkdir(p.slice(0, i)); if (!nodes.has(p)) self.mkdir(p); },
		readdir: p => ['.', '..', ...[...nodes.keys()].filter(k => k !== p && k.startsWith(p + '/') && !k.slice(p.length + 1).includes('/')).map(k => k.slice(p.length + 1))],
		readFile: p => node(p).contents.slice(),
		writeFile: (p, data) => { node(p.slice(0, p.lastIndexOf('/')) || '/'); nodes.set(p, { mode: 0o100666, contents: Uint8Array.from(data), mtime: new Date(clock.now) }); },
		utime: (p, atime, mtime) => { node(p).mtime = new Date(mtime); },
		unlink: p => { node(p); nodes.delete(p); },
	};
	return self;
}

/** One browser: what its tabs share */
function browser({ withLocks = true } = {}) {
	const b = { indexedDB: fake.indexedDB(), locks: withLocks ? fake.locks() : undefined, clock: { now: 1e12 }, notes: new Map(), warnings: 0 };
	b.localStorage = { setItem: (k, v) => b.notes.set(k, v), removeItem: k => b.notes.delete(k) };
	/** The store's files: name -> contents */
	b.kept = () => new Map([...(b.indexedDB.databases.get('/persist') || new Map([['FILE_DATA', new Map()]])).get('FILE_DATA').values()]
		.filter(([, entry]) => entry.contents).map(([key, entry]) => [key.replace(/^\/persist\/(saves\/)?/, ''), entry.contents]));
	b.names = () => [...b.kept().keys()].sort().join(' ');
	return b;
}

/** A tab: its folder, its saves; @p start false: nothing read yet */
async function tab(b, { start = true, events = {} } = {}) {
	const context = vm.createContext({ navigator: { locks: b.locks }, indexedDB: b.indexedDB, localStorage: b.localStorage, TextDecoder, TextEncoder,
		setTimeout, clearTimeout, AbortController, console: { warn: () => { b.warnings++; } }, confirm: () => true });
	vm.runInContext(source, context);
	const t = { fs: folder(b.clock), GhgSaves: context.GhgSaves };
	t.saves = new context.GhgSaves(t.fs, events);
	t.saves.retryDelay = 5;
	t.save = (name, data) => { b.clock.now += 1000; t.fs.writeFile('/persist/' + name, data); };
	t.load = name => { try { return t.fs.readFile('/persist/' + name); } catch (e) { return null; } };
	if (start)
		assert.ok(await t.saves.mount([1, 1]));
	return t;
}

/** A mechanic's save as the game writes it: chunks of a tag, a length and what is in it */
function mechanic(slot, name, cash) {
	const chunk = (tag, body) => { const head = Buffer.alloc(8); head.writeUInt32LE(tag); head.writeUInt32LE(body.length, 4); return Buffer.concat([head, body]); };
	const id = Buffer.alloc(4), money = Buffer.alloc(4);
	id.writeInt32LE(slot);
	money.writeFloatLE(cash);
	return new Uint8Array(chunk(0x80000003, chunk(0x80000066, Buffer.concat([
		chunk(0x20000578, id), chunk(0x60000579, Buffer.from(name)), chunk(0x4000057B, money)]))));
}
const slotOf = data => Buffer.from(data).readInt32LE(24);
const equal = (a, b, what) => assert.ok(a && b && Buffer.from(a).equals(Buffer.from(b)), what || 'the contents differ');
const wait = ms => new Promise(resolve => setTimeout(resolve, ms));

const bob = cash => mechanic(3, 'Bob', cash);

const tests = {
	async 'a save is there on the next visit'() {
		const b = browser(), a = await tab(b);
		a.save('saves/mechanic3.mek', bob(100));
		a.save('gearhead.cfg', Buffer.from('music=1'));
		assert.ok(await a.saves.sync());
		const next = await tab(b);
		equal(next.load('saves/mechanic3.mek'), bob(100));
		equal(next.load('gearhead.cfg'), Buffer.from('music=1'));
		assert.deepStrictEqual(JSON.parse(b.notes.get('ghg-mechanic')), { slot: 3, name: 'Bob', cash: 100 });
	},
	async 'what Emscripten\'s IDBFS kept is read, and written as it wrote it'() {
		const b = browser();
		await tab(b); // (makes the database)
		const store = b.indexedDB.databases.get('/persist').get('FILE_DATA');
		const put = (key, value) => store.set(JSON.stringify(key), [key, value]);
		put('/persist/saves', { timestamp: new Date(5e11), mode: 0o40777 });
		put('/persist/saves/mechanic3.mek', { timestamp: new Date(5e11), mode: 0o100666, contents: bob(7) });
		const a = await tab(b);
		equal(a.load('saves/mechanic3.mek'), bob(7));
		assert.strictEqual(Number(a.fs.stat('/persist/saves/mechanic3.mek').mtime), 5e11);
		store.clear();
		const c = await tab(b);
		c.save('saves/mechanic0.mek', mechanic(0, 'Ann', 1));
		await c.saves.sync();
		assert.deepStrictEqual([...store.values()].map(([key]) => key).sort(), ['/persist/saves', '/persist/saves/mechanic0.mek']);
		const [, entry] = store.get('"/persist/saves/mechanic0.mek"');
		assert.deepStrictEqual(Object.keys(entry).sort(), ['contents', 'mode', 'timestamp']);
		assert.ok(entry.timestamp instanceof Date && entry.contents instanceof Uint8Array);
		assert.ok(!('contents' in store.get('"/persist/saves"')[1]));
	},
	async 'an idle tab removes and overwrites nothing'() {
		const b = browser(), first = await tab(b);
		first.save('saves/mechanic3.mek', bob(100));
		await first.saves.sync();
		const idle = await tab(b), played = await tab(b);
		played.save('saves/mechanic3.mek', bob(200));
		played.save('saves/mechanic0.mek', mechanic(0, 'Ann', 1));
		await played.saves.sync();
		assert.ok(await idle.saves.sync());
		assert.strictEqual(b.names(), 'mechanic0.mek mechanic3.mek');
		equal(b.kept().get('mechanic3.mek'), bob(200));
		equal(idle.load('saves/mechanic3.mek'), bob(200), 'the idle tab does not have the newer save');
	},
	async 'a deleted save stays deleted'() {
		const b = browser(), a = await tab(b);
		a.save('saves/mechanic3.mek', bob(100));
		await a.saves.sync();
		const idle = await tab(b);
		a.fs.unlink('/persist/saves/mechanic3.mek');
		await a.saves.sync();
		assert.strictEqual(b.names(), '');
		assert.ok(!b.notes.has('ghg-mechanic'));
		await idle.saves.sync();
		assert.strictEqual(b.names(), '', 'the idle tab brought it back');
		assert.strictEqual(idle.load('saves/mechanic3.mek'), null);
	},
	async 'deleted here, played there: it stays'() {
		const b = browser(), a = await tab(b);
		a.save('saves/mechanic3.mek', bob(100));
		await a.saves.sync();
		const other = await tab(b);
		other.save('saves/mechanic3.mek', bob(200));
		await other.saves.sync();
		a.fs.unlink('/persist/saves/mechanic3.mek');
		await a.saves.sync();
		equal(b.kept().get('mechanic3.mek'), bob(200));
	},
	async 'a mechanic played in two tabs is kept twice'() {
		const b = browser(), copies = [], first = await tab(b);
		first.save('saves/mechanic3.mek', bob(100));
		first.save('saves/mechanic0.mek', mechanic(0, 'Ann', 1));
		await first.saves.sync();
		const one = await tab(b), two = await tab(b, { events: { onCopy: c => copies.push(c) } });
		one.saves.playing = two.saves.playing = true;
		one.save('saves/mechanic3.mek', bob(200));
		await one.saves.sync();
		two.save('saves/mechanic3.mek', bob(300));
		await two.saves.sync();
		assert.strictEqual(b.names(), 'mechanic0.mek mechanic1.mek mechanic3.mek');
		equal(b.kept().get('mechanic3.mek'), bob(200));
		equal(b.kept().get('mechanic1.mek'), mechanic(1, 'Bob', 300), 'the copy does not have its own number');
		assert.deepStrictEqual(copies.map(c => ({ ...c })), [{ name: 'Bob', file: 'mechanic1.mek' }]);
		// Both play on: each its own
		one.save('saves/mechanic3.mek', bob(210));
		await one.saves.sync();
		two.save('saves/mechanic3.mek', bob(310));
		await two.saves.sync();
		await one.saves.sync();
		assert.strictEqual(b.names(), 'mechanic0.mek mechanic1.mek mechanic3.mek');
		equal(b.kept().get('mechanic3.mek'), bob(210));
		equal(b.kept().get('mechanic1.mek'), mechanic(1, 'Bob', 310));
		assert.strictEqual(copies.length, 1);
		assert.strictEqual(slotOf(two.load('saves/mechanic3.mek')), 3, 'the running game\'s own file changed under it');
	},
	async 'a running game does not save over what it has not seen'() {
		const b = browser(), first = await tab(b);
		first.save('saves/mechanic3.mek', bob(100));
		await first.saves.sync();
		const one = await tab(b), two = await tab(b);
		one.saves.playing = two.saves.playing = true;
		two.save('saves/mechanic3.mek', bob(200));
		two.save('saves/mechanic0.mek', mechanic(0, 'Ann', 1));
		await two.saves.sync();
		// Only its settings changed so far: the other's save must not slip into its folder unnoticed
		one.save('gearhead.cfg', Buffer.from('music=0'));
		await one.saves.sync();
		assert.ok(one.saves.behind);
		equal(one.load('saves/mechanic3.mek'), bob(100));
		one.save('saves/mechanic3.mek', bob(300));
		one.save('saves/mechanic0.mek', mechanic(0, 'Joe', 5)); // (a new one in the row the other took)
		await one.saves.sync();
		equal(b.kept().get('mechanic3.mek'), bob(200));
		equal(b.kept().get('mechanic0.mek'), mechanic(0, 'Ann', 1));
		const all = [...b.kept().values()].map(data => Buffer.from(data).toString('latin1'));
		assert.strictEqual(all.filter(s => s.includes('Bob')).length, 2);
		assert.strictEqual(all.filter(s => s.includes('Joe')).length, 1);
	},
	async 'settings changed in two tabs: the last change stays'() {
		const b = browser(), one = await tab(b), two = await tab(b);
		one.save('gearhead.cfg', Buffer.from('one'));
		await one.saves.sync();
		two.save('gearhead.cfg', Buffer.from('two'));
		await two.saves.sync();
		assert.strictEqual(b.names(), 'gearhead.cfg');
		equal(b.kept().get('gearhead.cfg'), Buffer.from('two'));
		await one.saves.sync();
		equal(b.kept().get('gearhead.cfg'), Buffer.from('two'));
	},
	async 'saves that cannot be read are never written over'() {
		for (const what of ['open', 'read']) {
			const b = browser(), first = await tab(b);
			first.save('saves/mechanic3.mek', bob(100));
			first.save('gearhead.cfg', Buffer.from('mine'));
			await first.saves.sync();
			const a = await tab(b, { start: false });
			b.indexedDB.fail[what] = 1e9;
			assert.strictEqual(await a.saves.mount([1, 1]), false);
			assert.ok(a.saves.error);
			assert.strictEqual(await a.saves.sync(), false);
			// The player plays on without them, and the storage works again: his new mechanic goes beside
			a.saves.blind = a.saves.playing = true;
			a.saves.error = null;
			a.save('saves/mechanic3.mek', mechanic(3, 'New', 1));
			a.save('gearhead.cfg', Buffer.from('defaults'));
			b.indexedDB.fail[what] = 0;
			assert.ok(await a.saves.sync());
			equal(b.kept().get('mechanic3.mek'), bob(100));
			equal(b.kept().get('mechanic0.mek'), mechanic(0, 'New', 1));
			equal(b.kept().get('gearhead.cfg'), Buffer.from('mine'));
		}
	},
	async 'a read that fails once is tried again'() {
		const b = browser(), first = await tab(b);
		first.save('saves/mechanic3.mek', bob(100));
		await first.saves.sync();
		b.indexedDB.fail.read = 1;
		equal((await tab(b)).load('saves/mechanic3.mek'), bob(100));
		b.indexedDB.fail.open = 1;
		equal((await tab(b)).load('saves/mechanic3.mek'), bob(100));
	},
	async 'a failed write is told, tried again, and noted only when it worked'() {
		const b = browser(), told = [], a = await tab(b, { events: { onTrouble: e => told.push(e && e.name) } });
		a.saves.retryDelay = 1e6;
		b.indexedDB.fail.write = 2;
		a.save('saves/mechanic3.mek', bob(100));
		assert.strictEqual(await a.saves.sync(), false);
		assert.deepStrictEqual(told, ['QuotaExceededError']);
		assert.strictEqual(b.names(), '');
		assert.ok(!b.notes.has('ghg-mechanic'), 'the home page offers a mechanic that is not kept');
		clearTimeout(a.saves.timer);
		a.saves.timer = 0;
		a.saves.retryDelay = 5;
		assert.strictEqual(await a.saves.sync(), false);
		await wait(60); // (by itself)
		assert.strictEqual(told[told.length - 1], null);
		equal(b.kept().get('mechanic3.mek'), bob(100));
		assert.ok(b.notes.has('ghg-mechanic'));
	},
	async 'an import tells how many, and whether they are kept'() {
		const b = browser(), a = await tab(b);
		const file = (name, data) => ({ name, arrayBuffer: async () => data.buffer.slice(data.byteOffset, data.byteOffset + data.length) });
		assert.strictEqual(await a.saves.import([file('Mechanic3.MEK', bob(5)), file('0.mek', mechanic(0, 'Ann', 1)), file('x.txt', bob(1))]), 2);
		assert.strictEqual(a.saves.error, null);
		assert.strictEqual(b.names(), 'mechanic0.mek mechanic3.mek');
		a.saves.retryDelay = 1e6;
		b.indexedDB.fail.write = 1;
		assert.strictEqual(await a.saves.import([file('4.mek', mechanic(4, 'Joe', 1))]), 1);
		assert.ok(a.saves.error);
		clearTimeout(a.saves.timer);
	},
	async 'a page in the back-forward cache writes nothing, and what it has when it is back'() {
		const b = browser(), a = await tab(b);
		a.saves.playing = true;
		a.save('saves/mechanic3.mek', bob(100));
		a.saves.hold();
		assert.strictEqual(await a.saves.sync(), false);
		assert.strictEqual(b.names(), '');
		const next = await tab(b);
		next.save('saves/mechanic0.mek', mechanic(0, 'Ann', 1));
		await next.saves.sync();
		assert.ok(await a.saves.release());
		assert.strictEqual(b.names(), 'mechanic0.mek mechanic3.mek');
		assert.ok(a.saves.behind, 'the page does not know that it must start over');
	},
	async 'one page plays at a time'() {
		const b = browser(), one = await tab(b), two = await tab(b);
		assert.strictEqual(await one.saves.own(), true);
		assert.strictEqual(await one.saves.own(), true);
		const asked = two.saves.own();
		await wait(20);
		one.saves.hold(); // (left while the other asks: a reload)
		assert.strictEqual(await asked, true);
		one.saves.release();
		assert.strictEqual(await one.saves.own(), false);
		two.saves.disown();
		assert.strictEqual(await one.saves.own(), true);
		const without = await tab(browser({ withLocks: false }));
		assert.strictEqual(await without.saves.own(), true);
	},
	async 'saves the browser lost while the page was open are written again'() {
		const b = browser(), a = await tab(b);
		a.save('saves/mechanic3.mek', bob(100));
		await a.saves.sync();
		b.indexedDB.databases.clear();
		a.saves.db.onclose();
		await a.saves.sync();
		equal(b.kept().get('mechanic3.mek'), bob(100));
	},
	async 'many syncs at once: the last has everything'() {
		const b = browser(), a = await tab(b);
		const answers = [];
		for (let i = 1; i <= 20; i++) {
			a.save('saves/mechanic3.mek', bob(i));
			answers.push(a.saves.sync());
		}
		assert.ok((await Promise.all(answers)).every(Boolean));
		equal(b.kept().get('mechanic3.mek'), bob(20));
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
