// The cars of the home page and of the catalogue (cars.html). Their list, assets/cars/cars.json, and
// their pictures are made by tools/site_cars.py, which also says what its fields mean.
const Cars = (() => {
	const reduceMotion = matchMedia('(prefers-reduced-motion: reduce)').matches;
	const SKILLS = ['the start', 'skill Novice', 'skill Handy', 'skill Expert', 'the top skill'];

	/** The list: [{ id, name, origin: 'ours' | 'players' | 'game', kind, ... }] */
	const load = () => fetch('assets/cars/cars.json').then((res) => {
		if (!res.ok) throw new Error(`cars.json: ${res.status}`);
		return res.json();
	});

	const photo = (car) => {
		const img = document.createElement('img');
		img.src = `assets/cars/${car.id}.webp`;
		img.width = 480;
		img.height = 360;
		img.loading = 'lazy';
		img.decoding = 'async';
		img.alt = '';
		return img;
	};

	/** A car of the grid: its photo and name, and for one of our own also what is special about it */
	const card = (car) => {
		const item = document.createElement('li');
		item.className = `car car--${car.origin}`;
		item.id = `car-${car.id}`;
		const name = document.createElement('span');
		name.className = 'car__name';
		name.textContent = car.name;
		item.append(photo(car), name);
		const more = (cls, text) => {
			const el = document.createElement('span');
			el.className = cls;
			el.textContent = text;
			item.append(el);
		};
		if (car.by) more('car__by', `by ${car.by}`);
		if (car.text) more('car__text', car.text);
		return item;
	};

	/** When the game first offers a car: it goes by the mechanic's skill */
	const from = (car) => `From ${SKILLS[car.skill] || SKILLS[0]}`;

	/**
	 * A car that turns on a canvas: by itself until somebody takes hold of it, then with the two
	 * buttons, the arrow keys, A and D, or by dragging. The sprite has its frames one below the other.
	 */
	const turntable = (canvas, left, right) => {
		const ctx = canvas.getContext('2d');
		let sprite = null, frames = 1, frame = 0, rate = 0;
		let auto = !reduceMotion, visible = true;
		let spin = 0; // -1, 0, 1 while a key or button is held
		let last = 0, acc = 0;

		const draw = () => {
			if (!sprite || !sprite.complete || !sprite.naturalWidth) return;
			const { width, height } = canvas;
			ctx.drawImage(sprite, 0, frame * height, width, height, 0, 0, width, height);
		};
		const step = (d) => { frame = (frame + d + frames) % frames; draw(); };

		/** Another car: a picture of `count` frames, and the one to start with. A turn takes 4.5 s */
		const show = (src, count, first) => {
			frames = count;
			frame = first;
			rate = count / 4.5;
			acc = 0;
			const next = new Image();
			// (the car before it stays until this one is here)
			next.onload = () => { if (sprite === next) draw(); };
			next.src = src;
			sprite = next;
		};

		const tick = (t) => {
			const dt = Math.min(100, t - last);
			last = t;
			if (visible && !document.hidden) {
				const speed = spin ? rate * 2 : (auto ? rate : 0);
				if (speed) {
					acc += dt * speed / 1000;
					while (acc >= 1) { step(spin || 1); acc -= 1; }
				}
			}
			requestAnimationFrame(tick);
		};
		ctx.fillStyle = '#4a494a';
		ctx.fillRect(0, 0, canvas.width, canvas.height);
		requestAnimationFrame((t) => { last = t; tick(t); });
		new IntersectionObserver(([e]) => { visible = e.isIntersecting; }).observe(canvas);

		const take = () => { auto = false; };
		const hold = (btn, dir) => {
			const start = (e) => { e.preventDefault(); take(); spin = dir; acc = 1; };
			const stop = () => { if (spin === dir) spin = 0; };
			btn.addEventListener('pointerdown', start);
			['pointerup', 'pointerleave', 'pointercancel', 'blur'].forEach((n) => btn.addEventListener(n, stop));
			btn.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); take(); step(dir * 3); } });
		};
		hold(left, -1);
		hold(right, 1);

		// The arrows, or A and D as in the game (by position: Q and D on a French keyboard)
		const turnOf = (e) => e.key === 'ArrowLeft' || e.code === 'KeyA' ? -1 : e.key === 'ArrowRight' || e.code === 'KeyD' ? 1 : 0;
		canvas.addEventListener('keydown', (e) => {
			const dir = turnOf(e);
			if (dir) {
				e.preventDefault(); take();
				if (!e.repeat) { spin = dir; acc = 1; }
			}
		});
		canvas.addEventListener('keyup', (e) => { if (turnOf(e)) spin = 0; });
		canvas.addEventListener('blur', () => { spin = 0; });

		let dragX = null;
		canvas.addEventListener('pointerdown', (e) => { take(); dragX = e.clientX; canvas.setPointerCapture(e.pointerId); });
		canvas.addEventListener('pointermove', (e) => {
			if (dragX === null) return;
			const px = canvas.clientWidth * .55 / frames;
			while (e.clientX - dragX >= px) { step(1); dragX += px; }
			while (dragX - e.clientX >= px) { step(-1); dragX -= px; }
		});
		['pointerup', 'pointercancel'].forEach((n) => canvas.addEventListener(n, () => { dragX = null; }));
		return { show };
	};

	return { load, photo, card, from, turntable };
})();
