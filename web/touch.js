// Touch controls. index.html has the keys and how they look.
//
// Every finger is tracked on its own, and can slide from one key to another.
// The keys disappear as soon as a real keyboard is used, and come back with the next touch.

'use strict';

const Touch = (() => {
	// Bit numbers of the buttons, and the layouts: keep in sync with Source/System/Web.c
	const BUTTONS = ['up', 'down', 'left', 'right', 'ok', 'back', 'pause',
		'gas', 'reverse', 'brake', 'throwf', 'throwb', 'camera'];
	const LAYOUT_CAR = 1;
	const LAYOUT_SUBMARINE = 2;

	const DEAD_ZONE = 0.08;

	const fingers = new Map();		// pointer id -> name of the key it's on, 'steer', or null
	const byId = (id) => document.getElementById(id);
	let submarine = false;
	let steerX = 0;
	let steerY = 0;
	let send = () => {};

	function keyAt(x, y) {
		const key = document.elementFromPoint(x, y)?.closest('#touch .key');
		return key ? key.id : null;
	}

	function update() {
		const held = new Set(fingers.values());
		let bits = 0;
		BUTTONS.forEach((name, bit) => {
			byId(name).classList.toggle('held', held.has(name));
			if (held.has(name))
				bits |= 1 << bit;
		});
		if (!held.has('steer'))
			steerX = steerY = 0;

		const pad = byId('steer');
		byId('knob').style.transform =
			`translate(${steerX * pad.clientWidth * 0.32}px, ${-steerY * pad.clientHeight * 0.32}px)`;
		send(bits, steerX, steerY);
	}

	function steer(event) {
		const pad = byId('steer').getBoundingClientRect();
		const reach = pad.width * 0.4;			// full lock a little before the edge of the pad
		const axis = (distance) => {
			const value = Math.min(1, Math.abs(distance) / reach);
			return value < DEAD_ZONE ? 0 : Math.sign(distance) * (value - DEAD_ZONE) / (1 - DEAD_ZONE);
		};
		steerX = axis(event.clientX - (pad.left + pad.width / 2));
		steerY = submarine ? axis((pad.top + pad.height / 2) - event.clientY) : 0;
	}

	function onDown(event) {
		if (event.pointerType === 'mouse' && !document.body.classList.contains('touch'))
			return;
		event.preventDefault();
		if (event.target.closest('#steer')) {
			fingers.set(event.pointerId, 'steer');
			steer(event);
		} else {
			fingers.set(event.pointerId, keyAt(event.clientX, event.clientY));
		}
		// Without this, we'd only hear about the finger while it's on the key where it started.
		event.target.releasePointerCapture?.(event.pointerId);
		update();
	}

	function onMove(event) {
		if (!fingers.has(event.pointerId))
			return;
		event.preventDefault();
		if (fingers.get(event.pointerId) === 'steer')
			steer(event);
		else
			fingers.set(event.pointerId, keyAt(event.clientX, event.clientY));
		update();
	}

	function onUp(event) {
		if (fingers.delete(event.pointerId))
			update();
	}

	function releaseAll() {
		fingers.clear();
		update();
	}

	return {
		init(sendFunction) {
			send = sendFunction;
			byId('touch').addEventListener('pointerdown', onDown);
			window.addEventListener('pointermove', onMove, { passive: false });
			window.addEventListener('pointerup', onUp);
			window.addEventListener('pointercancel', onUp);
			window.addEventListener('blur', releaseAll);
			window.addEventListener('contextmenu', (event) => event.preventDefault());
		},

		setLayout(layout) {
			submarine = layout === LAYOUT_SUBMARINE;
			document.body.classList.toggle('race', layout === LAYOUT_CAR || submarine);
			document.body.classList.toggle('submarine', submarine);
			releaseAll();			// or the key that started the race would stay held
		},
	};
})();

// Which device is in use? Known before the game starts, so that the page starts out right.
if (matchMedia('(pointer: coarse)').matches)
	document.body.classList.add('touch');
window.addEventListener('pointerdown', (event) => {
	if (event.pointerType === 'touch')
		document.body.classList.add('touch');
}, true);
window.addEventListener('keydown', () => document.body.classList.remove('touch'), true);
