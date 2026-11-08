// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's saves (docs/WEB.md): the game's folder /persist (gearhead.cfg and saves/,
// src/platform/sdl2_platform.cpp) kept in IndexedDB, written back after every change and when the
// page is hidden; exported as a zip of the saves and imported from one, or from .mek files: the
// same files as the PC version's, and the original's Data\Mechanics\N.mek. The mechanic saved last
// is noted for the project's home page (the same origin), whose Play then continues with it.
'use strict';

class GhgSaves {
	/** @param fs Emscripten's FS (Module.FS) */
	constructor(fs, root = '/persist') {
		this.fs = fs;
		this.root = root;
		this.dir = root + '/saves';
		this.syncing = null;
		this.again = false;
		this.timer = 0;
		this.held = false;
	}

	/** Mounts the folder and reads what IndexedDB keeps of it */
	async mount() {
		this.fs.mkdir(this.root);
		this.fs.mount(this.fs.filesystems.IDBFS, {}, this.root);
		await new Promise(resolve => this.fs.syncfs(true, err => {
			if (err)
				console.warn('The saves could not be read:', err);
			resolve();
		}));
		if (!this.exists(this.dir))
			this.fs.mkdir(this.dir);
		this.note();
	}

	exists(path) {
		try {
			this.fs.stat(path);
			return true;
		} catch (e) {
			return false;
		}
	}

	/** Writes the folder back to IndexedDB; one write at a time, and a change during one is written after it */
	sync() {
		if (this.held)
			return Promise.resolve();
		if (this.syncing) {
			this.again = true;
			return this.syncing;
		}
		this.syncing = new Promise(resolve => this.fs.syncfs(false, err => {
			if (err)
				console.warn('The saves could not be written:', err);
			resolve();
		})).then(() => {
			this.syncing = null;
			this.note();
			if (this.again) {
				this.again = false;
				return this.sync();
			}
		});
		return this.syncing;
	}

	/**
	 * No writes while the page is frozen in the back-forward cache (an unfinished one would hold
	 * IndexedDB from the game's next page); release() writes what changed meanwhile
	 */
	hold() {
		this.held = true;
		clearTimeout(this.timer);
	}

	release() {
		this.held = false;
		return this.sync();
	}

	/** After a change: written back shortly (several files at once are one write) */
	soon() {
		clearTimeout(this.timer);
		this.timer = setTimeout(() => this.sync(), 300);
	}

	/** The files of the saves folder: [{name, data}] */
	files() {
		return this.fs.readdir(this.dir)
			.filter(name => name !== '.' && name !== '..' && this.fs.isFile(this.fs.stat(this.dir + '/' + name).mode))
			.map(name => ({ name, data: this.fs.readFile(this.dir + '/' + name) }));
	}

	/**
	 * Notes the mechanic saved last for the home page: localStorage ghg-mechanic = {slot, name, cash},
	 * which its Play offers to continue (--load slot); removed when there is none
	 */
	note() {
		try {
			const saved = this.fs.readdir(this.dir)
				.map(name => ({ name, slot: /^mechanic(\d)\.mek$/.exec(name) }))
				.filter(f => f.slot)
				.map(f => ({ ...f, time: Number(this.fs.stat(this.dir + '/' + f.name).mtime) }))
				.sort((a, b) => b.time - a.time);
			for (const f of saved) {
				const mechanic = GhgSaves.mechanic(this.fs.readFile(this.dir + '/' + f.name));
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

	/**
	 * The name and the cash in a mechanic's save (MECHANICFILE > MECHANIC > MECH_NAME, MECH_CASH:
	 * docs/re/logic/datamodel.md §5), or null when it is not one
	 */
	static mechanic(data) {
		const v = new DataView(data.buffer, data.byteOffset, data.length);
		// The chunk tagged @p tag (type << 28 | id) among those in [from, to)
		const find = (from, to, tag) => {
			for (let p = from; p + 8 <= to;) {
				const size = v.getUint32(p + 4, true);
				if (p + 8 + size > to)
					return null;
				if (v.getUint32(p, true) === tag)
					return { at: p + 8, end: p + 8 + size };
				p += 8 + size;
			}
			return null;
		};
		const file = find(0, data.length, 0x80000003);
		const mechanic = file && find(file.at, file.end, 0x80000066);
		const name = mechanic && find(mechanic.at, mechanic.end, 0x60000579);
		const cash = mechanic && find(mechanic.at, mechanic.end, 0x4000057B);
		if (!name || !cash || cash.end - cash.at !== 4)
			return null;
		return {
			name: new TextDecoder('windows-1252').decode(data.subarray(name.at, name.end)),
			cash: v.getFloat32(cash.at, true),
		};
	}

	/** The saves as a zip (null when there are none) */
	exportZip() {
		const files = this.files();
		return files.length ? new Blob([GhgSaves.zip(files)], { type: 'application/zip' }) : null;
	}

	/**
	 * Takes saves from @p fileList (a zip of them, or .mek files); asks before replacing any.
	 * Returns how many files were taken.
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
			const name = /^\d+\.mek$/i.test(base) ? 'mechanic' + base.toLowerCase() : base;
			if (/^mechanic\d+\.mek$/i.test(name) || /\.(png|bmp|jpe?g)$/i.test(name))
				taken.push({ name, data: f.data });
		}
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
