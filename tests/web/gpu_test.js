// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's GPU renderer in a headless Chrome (docs/WEB.md, "The GPU renderer"): "auto"
// takes the GPU on a real one and the rasteriser on SwiftShader (a GL in software), and the GPU forced
// on SwiftShader draws tests/scripts/render_views.txt like the rasteriser, also after a change of its
// options, and leaves the views to the rasteriser when its context is lost. Needs the game's data, so
// local only, like tools/web_tests.sh: build/web served with its data by tools/web_serve.py.
//   node tests/web/gpu_test.js [http://localhost:8643/]
// $CHROME: the browser (default: Google Chrome's place on macOS, else google-chrome).
'use strict';
const { spawn } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const url = process.argv[2] || 'http://localhost:8643/';
const chromePath = process.env.CHROME ||
	(process.platform === 'darwin' ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' : 'google-chrome');
const viewsScript = fs.readFileSync(path.join(__dirname, '..', 'scripts', 'render_views.txt'), 'utf8').replace(/@RUN@/g, '/shots');
const shots = ['v0_front', 'v1_side', 'v2_rear_top', 'v3_other', 'v4_carlot'];
// The GPU against the rasteriser, the original's settings: edges only (pixels off by more than one
// RGB565 step, 8 levels). Measured on SwiftShader: 0.08 to 0.28% of a car view, 0.74% of the Car Lot
const limits = { v4_carlot: 0.03 };
const defaultLimit = 0.01;

const sleep = ms => new Promise(r => setTimeout(r, ms));

// A headless Chrome of its own (a fresh profile; the port it picks, written in the profile), driven
// through its DevTools protocol
async function openChrome(flags) {
	const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'ghg-chrome-'));
	const proc = spawn(chromePath, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
		'--no-first-run', '--no-default-browser-check', '--window-size=1280,720', '--enable-unsafe-swiftshader', ...flags,
		'about:blank'], { stdio: 'ignore' });
	let targets = [];
	for (let i = 0; i < 100 && !targets.some(t => t.type === 'page'); i++) {
		await sleep(100);
		try {
			const port = fs.readFileSync(path.join(profile, 'DevToolsActivePort'), 'utf8').split('\n')[0];
			targets = await (await fetch(`http://127.0.0.1:${port}/json/list`, { signal: AbortSignal.timeout(2000) })).json();
		} catch (e) {}
	}
	const page = targets.find(t => t.type === 'page');
	if (!page) {
		proc.kill();
		throw new Error(`no page from ${chromePath} (set CHROME)`);
	}
	const ws = new WebSocket(page.webSocketDebuggerUrl);
	await new Promise((resolve, reject) => {
		ws.addEventListener('open', resolve);
		ws.addEventListener('error', () => reject(new Error('no connection to Chrome')));
	});
	let id = 0;
	const pending = new Map();
	ws.addEventListener('message', e => {
		const m = JSON.parse(e.data);
		if (m.id && pending.has(m.id)) {
			pending.get(m.id)(m);
			pending.delete(m.id);
		}
	});
	// (a page that stops answering fails the test instead of hanging it)
	const send = (method, params = {}) => new Promise((resolve, reject) => {
		const n = ++id;
		const timer = setTimeout(() => { pending.delete(n); reject(new Error(`no answer to ${method} in 60 s`)); }, 60000);
		pending.set(n, m => { clearTimeout(timer); resolve(m); });
		ws.send(JSON.stringify({ id: n, method, params }));
	});
	const evaluate = async expr => {
		const r = await send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true });
		if (r.result.exceptionDetails)
			throw new Error(r.result.exceptionDetails.exception ? r.result.exceptionDetails.exception.description : r.result.exceptionDetails.text);
		return r.result.result.value;
	};
	await send('Page.enable');
	await send('Page.addScriptToEvaluateOnNewDocument', { source: `window.__log = [];
		for (const f of ['log', 'warn']) { // (the game's output and its warnings)
			const print = console[f].bind(console);
			console[f] = t => { window.__log.push(String(t)); print(t); };
		}` });
	const close = () => {
		ws.close();
		proc.kill();
		setTimeout(() => fs.rmSync(profile, { recursive: true, force: true }), 500);
	};
	return { send, evaluate, close };
}

// Starts the game with these arguments (and a script at /t.txt, settings at /t.cfg) and waits until
// `done` (an expression in the page) is true
async function play(chrome, args, script, done, settings) {
	await chrome.send('Page.navigate', { url: url + '?args=' + encodeURIComponent(args) });
	await sleep(500);
	await chrome.evaluate(`(async () => {
		// (everything here: the engine, the saves and the start's data; the page's own test)
		const play = document.getElementById('play'), t0 = performance.now();
		while (!(typeof loaded === 'function' && loaded()) && performance.now() - t0 < 30000)
			await new Promise(r => setTimeout(r, 50));
		${script ? `Module.FS.mkdir('/shots'); Module.FS.writeFile('/t.txt', ${JSON.stringify(script)});` : ''}
		${settings ? `Module.FS.writeFile('/t.cfg', ${JSON.stringify(settings.join('\n') + '\n')});` : ''}
		play.click();
	})()`);
	const t0 = Date.now();
	while (!(await chrome.evaluate(`!!(${done})`))) {
		if (Date.now() - t0 > 90000)
			throw new Error('timed out waiting for ' + done);
		await sleep(200);
	}
	return chrome.evaluate('window.__log.join("\\n")');
}

const graphicsLine = log => (log.match(/^Graphics: .*$/m) || ['(no "Graphics:" line)'])[0];
const autoArgs = '-CarID 4 -d 1 --debugflags game,graphics';
const gotGraphics = 'window.__log.some(l => l.startsWith("Graphics: "))';
const viewsArgs = renderer => `--script /t.txt --virtual-time --novsync --mute --set gearhead_carid=4 --set gearhead_seed=1 ` +
	`--set renderer=${renderer} --set antialiasing=off --set texture_filter=original --set lighting=original -d 1 --debugflags graphics`;
const gotShots = `Module.FS && Module.FS.analyzePath('/shots/${shots[shots.length - 1]}.png').exists`;

const gotShot = name => `Module.FS && Module.FS.analyzePath('/shots/${name}.png').exists`;

// In the page: the pixels of a PNG (the browser decodes it) and the share of those that differ by more
// than one RGB565 step, in the whole picture or in a rectangle of it
const compareInPage = `
	const pixels = async bytes => {
		const bitmap = await createImageBitmap(new Blob([bytes], { type: 'image/png' }));
		const c = new OffscreenCanvas(bitmap.width, bitmap.height).getContext('2d');
		c.drawImage(bitmap, 0, 0);
		return c.getImageData(0, 0, bitmap.width, bitmap.height).data;
	};
	const share = (a, b, x0 = 0, y0 = 0, x1 = 640, y1 = 480) => {
		let differ = 0;
		for (let y = y0; y < y1; y++)
			for (let i = (y * 640 + x0) * 4; i < (y * 640 + x1) * 4; i += 4)
				differ += Math.max(Math.abs(a[i] - b[i]), Math.abs(a[i + 1] - b[i + 1]), Math.abs(a[i + 2] - b[i + 2])) > 8;
		return differ / ((x1 - x0) * (y1 - y0));
	};`;
const percent = share => (100 * share).toFixed(2) + '%';

// The workshop's car view, two shots of one run compared: the share of the pixels that differ
const carView = '5, 85, 385, 342';
const compareCar = (chrome, a, b) => chrome.evaluate(`(async () => {${compareInPage}
	return share(await pixels(Module.FS.readFile('/shots/${a}.png')), await pixels(Module.FS.readFile('/shots/${b}.png')), ${carView});
})()`);

// The settings in a file, which the pause menu can change (it cannot change those of --set)
const menuArgs = '--script /t.txt --config /t.cfg --virtual-time --novsync --mute -d 1 --debugflags graphics';
const menuSettings = ['gearhead_carid=4', 'gearhead_seed=1', 'renderer=gles2', 'antialiasing=off', 'texture_filter=original'];
// The pause menu's Graphics page: `down` items below "Renderer", its next value
const nextValue = down => 'key f10\nwait 300\nkey up\nkey up\nkey enter\nwait 200\n' + 'key down\n'.repeat(down) +
	'key enter\nwait 200\nkey esc\nkey f10\nwait 1000\n';

const tests = {
	async 'auto on the machine\'s GPU takes it, and the page shows its frames'() {
		const chrome = await openChrome([]);
		try {
			const log = await play(chrome, autoArgs, null, 'window.__log.some(l => l.includes("WorkShop Set Active"))');
			if (/is a GL in software|no GPU/.test(log))
				return 'skipped: no GPU here (' + graphicsLine(log) + ')';
			if (!/^Graphics: GPU/m.test(log))
				throw new Error(graphicsLine(log));
			// The page's canvas changes while the car turns (SDL's context current again after the GPU's)
			await sleep(1500);
			const key = type => chrome.send('Input.dispatchKeyEvent', { type, key: 'ArrowRight', code: 'ArrowRight', windowsVirtualKeyCode: 39 });
			await key('rawKeyDown');
			await sleep(300);
			const a = (await chrome.send('Page.captureScreenshot', { format: 'png' })).result.data;
			await sleep(500);
			const b = (await chrome.send('Page.captureScreenshot', { format: 'png' })).result.data;
			await key('keyUp');
			if (a === b)
				throw new Error('the page shows the same picture while the car turns');
			return (log.match(/WebGL \d, .*$/m) || [''])[0];
		} finally {
			chrome.close();
		}
	},
	async 'auto on SwiftShader takes the rasteriser'() {
		const chrome = await openChrome(['--disable-gpu']);
		try {
			const log = await play(chrome, autoArgs, null, gotGraphics);
			if (!/is a GL in software/.test(log) || !/^Graphics: software rasteriser/m.test(log))
				throw new Error(graphicsLine(log));
		} finally {
			chrome.close();
		}
	},
	async 'gles2 forced on SwiftShader draws like the rasteriser'() {
		// The rasteriser's shots, then the GPU's in the page, compared there (the browser decodes PNG)
		const reference = {};
		let chrome = await openChrome(['--disable-gpu']);
		try {
			const log = await play(chrome, viewsArgs('software'), viewsScript, gotShots);
			if (!/^Graphics: software rasteriser/m.test(log))
				throw new Error('software run: ' + graphicsLine(log));
			for (const s of shots)
				reference[s] = await chrome.evaluate(`(() => { const d = Module.FS.readFile('/shots/${s}.png'); let t = '';
					for (let i = 0; i < d.length; i += 32768) t += String.fromCharCode.apply(null, d.subarray(i, i + 32768)); return btoa(t); })()`);
		} finally {
			chrome.close();
		}
		chrome = await openChrome(['--disable-gpu']);
		try {
			const log = await play(chrome, viewsArgs('gles2'), viewsScript, gotShots);
			if (!/^Graphics: GPU/m.test(log))
				throw new Error('GPU run: ' + graphicsLine(log));
			const result = await chrome.evaluate(`(async () => {
				const reference = ${JSON.stringify(reference)};${compareInPage}
				const out = {}, gpu = {};
				for (const s of Object.keys(reference)) {
					gpu[s] = await pixels(Module.FS.readFile('/shots/' + s + '.png'));
					out[s] = share(await pixels(Uint8Array.from(atob(reference[s]), ch => ch.charCodeAt(0))), gpu[s]);
				}
				// The workshop against the Car Lot, so that the measure sees a difference where there is one
				out.apart = share(gpu.v0_front, gpu.v4_carlot);
				return out;
			})()`);
			if (!(result.apart > 0.5))
				throw new Error(`the workshop and the Car Lot differ in only ${(100 * result.apart).toFixed(2)}% of the pixels`);
			const notes = [];
			for (const s of shots) {
				const limit = limits[s] || defaultLimit;
				notes.push(`${s} ${(100 * result[s]).toFixed(2)}%`);
				if (!(result[s] <= limit))
					throw new Error(`${s}: ${(100 * result[s]).toFixed(2)}% of the pixels differ, more than ${100 * limit}%`);
			}
			return 'pixels off: ' + notes.join(', ') + `; the workshop against the Car Lot ${(100 * result.apart).toFixed(0)}%`;
		} finally {
			chrome.close();
		}
	},
	async 'the car is still drawn after Lighting is changed in the pause menu'() {
		// The menu's change makes the device again: a new context, not the old one with what it was left in
		const chrome = await openChrome(['--disable-gpu']);
		try {
			const script = 'wait 4500\nshot /shots/enhanced.png\n' + nextValue(3) + 'shot /shots/original.png\n' + nextValue(0) +
				'shot /shots/software.png\nquit\n';
			const log = await play(chrome, menuArgs, script, gotShot('software'), menuSettings);
			const lines = log.match(/^Graphics: .*$/mg) || [];
			if (lines.length !== 3 || !/^Graphics: GPU.*enhanced lighting/.test(lines[0]) || !/^Graphics: GPU.*original lighting/.test(lines[1]) ||
				!/^Graphics: software/.test(lines[2]))
				throw new Error('not the settings asked for: ' + lines.join(' / '));
			// A GL in software is known for one by the browser's word each time, not only the first
			const contexts = log.match(/^3D views on the GPU: .*$/mg) || [];
			if (contexts.length !== 2 || !contexts.every(l => /, in software \(/.test(l)))
				throw new Error('a GL in software not told: ' + contexts.join(' / '));
			const changed = await compareCar(chrome, 'enhanced', 'original'), off = await compareCar(chrome, 'original', 'software');
			if (!(changed > 0.02))
				throw new Error(`the car looks the same with enhanced lighting (${percent(changed)})`);
			if (!(off <= defaultLimit))
				throw new Error(`${percent(off)} of the view differ from the rasteriser's`);
			return `pixels off: ${percent(off)}`;
		} finally {
			chrome.close();
		}
	},
	async 'a lost GL context leaves the views to the rasteriser'() {
		// Lost at the readback of a view (the GPU's fault shows there), and between two views
		const notes = [];
		for (const when of ['at', 'after']) {
			const chrome = await openChrome(['--disable-gpu']);
			try {
				await chrome.send('Page.addScriptToEvaluateOnNewDocument', { source: `{
					const readPixels = WebGL2RenderingContext.prototype.readPixels;
					let lost = false;
					WebGL2RenderingContext.prototype.readPixels = function (...a) {
						const now = !lost && Module.FS.analyzePath('/shots/before.png').exists;
						lost = lost || now;
						if (now && ${when === 'at'})
							this.getExtension('WEBGL_lose_context').loseContext();
						readPixels.apply(this, a);
						if (now && ${when === 'after'})
							this.getExtension('WEBGL_lose_context').loseContext();
					};
				}` });
				// Turned a little after the loss; then the same view from the rasteriser, asked for in the menu
				const script = 'wait 4500\nshot /shots/before.png\nkeydown right\nwait 400\nkeyup right\nwait 1500\nshot /shots/lost.png\n' +
					nextValue(0) + 'shot /shots/software.png\nquit\n';
				const log = await play(chrome, menuArgs, script, gotShot('software'), [...menuSettings, 'lighting=original']);
				const turned = await compareCar(chrome, 'before', 'lost'), off = await compareCar(chrome, 'lost', 'software');
				if (!(turned > 0.02))
					throw new Error(`lost ${when} a readback: the view stands still`);
				if (off !== 0)
					throw new Error(`lost ${when} a readback: ${percent(off)} of the view differ from the rasteriser's`);
				if (!/^WARNING: The GPU renderer lost its GL context/m.test(log))
					throw new Error(`lost ${when} a readback: the log does not say so`);
				notes.push(`${when} a readback`);
			} finally {
				chrome.close();
			}
		}
		return 'lost ' + notes.join(', ');
	},
};

(async () => {
	let failed = 0;
	for (const name of Object.keys(tests)) {
		try {
			const note = await tests[name]();
			console.log(`ok ${name}${note ? ` (${note})` : ''}`);
		} catch (e) {
			failed++;
			console.log(`FAIL ${name}: ${e.message}`);
		}
	}
	console.log(`${Object.keys(tests).length} tests, ${failed} failed`);
	process.exitCode = failed ? 1 : 0;
})();
