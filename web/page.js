// The browser's side of the web version: loading, saving, music and canvas size.
// The game's C code calls the functions in Module.page, by way of library.js.

'use strict';

const $ = (id) => document.getElementById(id);
const canvas = $('canvas');
const body = document.body.classList;

const MAX_PIXEL_RATIO = 2;		// phones may have 3 or more, which costs a lot of speed for no visible gain
const STORAGE_PREFIX = 'cromagrally.';

let running = false;


// ---------------------------------------------------------------- Messages

function showLoading(text) {
	$('progress').textContent = text;
	body.add('loading');
}

function hideLoading() {
	body.remove('loading');
	canvas.focus();
}

// Shows a message with a button. The game's picture stays visible behind it.
function showMessage(text, buttonText, onClick) {
	$('text').textContent = text;
	$('retry').textContent = buttonText;
	$('retry').onclick = () => {
		body.remove('message');
		onClick();
	};
	body.add('message');
}

function crash(text) {
	if (!running && body.contains('message'))
		return;					// keep the first message, it's the one that matters
	running = false;
	stopMusic();
	suspendAudio();
	showMessage(text, 'Reload', () => location.reload());
}


// ---------------------------------------------------------------- Downloads

async function gunzip(bytes) {
	if (bytes[0] !== 0x1f || bytes[1] !== 0x8b)
		return bytes;			// the web server had it unpacked by the browser already
	const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'));
	return new Uint8Array(await new Response(stream).arrayBuffer());
}

async function download(url, onProgress) {
	const response = await fetch(url);
	if (!response.ok)
		throw new Error(`${url}: ${response.status} ${response.statusText}`);

	const total = Number(response.headers.get('Content-Length'));
	const chunks = [];
	let received = 0;
	for (const reader = response.body.getReader();;) {
		const { done, value } = await reader.read();
		if (done)
			break;
		chunks.push(value);
		received += value.length;
		onProgress(total ? `${Math.min(100, Math.floor(100 * received / total))}%` : `${(received / 1e6).toFixed(1)} MB`);
	}

	const bytes = new Uint8Array(received);
	let offset = 0;
	for (const chunk of chunks) {
		bytes.set(chunk, offset);
		offset += chunk.length;
	}
	return bytes;
}

// Returns [[name, contents], ...]. See pack.py for the format.
async function downloadPack(name, label) {
	showLoading(`${label}…`);
	const pack = await gunzip(await download(`data/${name}.pack`, (progress) => showLoading(`${label}… ${progress}`)));
	const indexLength = new DataView(pack.buffer).getUint32(0, true);
	const index = JSON.parse(new TextDecoder().decode(pack.subarray(4, 4 + indexLength)));
	let offset = 4 + indexLength;
	return index.map(([file, size]) => {
		const contents = pack.subarray(offset, offset + size);
		offset += size;
		return [file, contents];
	});
}

async function downloadPackWithRetries(name, label) {
	for (;;) {
		try {
			return await downloadPack(name, label);
		} catch (error) {
			console.warn(error);
			await new Promise((resolve) =>
				showMessage(`Couldn't download the game's data.\n${error.message}`, 'Retry', resolve));
		}
	}
}

function mountFiles(files) {
	for (const [name, contents] of files) {
		const path = `/Data/${name}`;
		Module.FS.mkdirTree(path.slice(0, path.lastIndexOf('/')));
		Module.FS.writeFile(path, contents, { canOwn: true });
	}
}


// ---------------------------------------------------------------- Tracks

// Only one track is kept in memory. The browser's cache has the others.
const track = { number: -1, loaded: false, files: [] };

async function loadTrack(number) {
	if (track.number === number)
		return;
	for (const [name] of track.files)
		Module.FS.unlink(`/Data/${name}`);
	track.number = number;
	track.loaded = false;
	track.files = [];

	const files = await downloadPackWithRetries(`track${number + 1}`, 'Loading track');
	mountFiles(files);
	track.files = files.map(([name]) => [name]);
	track.loaded = true;
	hideLoading();
}


// ---------------------------------------------------------------- Saved files

function readStorage(key) {
	try {
		const text = localStorage.getItem(STORAGE_PREFIX + key);
		return text === null ? null : Uint8Array.from(atob(text), (c) => c.charCodeAt(0));
	} catch (error) {
		console.warn(`Couldn't load ${key}:`, error);
		return null;
	}
}

function writeStorage(key, bytes) {
	try {
		let text = '';
		for (const byte of bytes)
			text += String.fromCharCode(byte);
		localStorage.setItem(STORAGE_PREFIX + key, btoa(text));
		return true;
	} catch (error) {
		console.warn(`Couldn't save ${key}:`, error);
		return false;
	}
}


// ---------------------------------------------------------------- Music

// Streamed by the browser, so there's no wait and little memory used.
// The volume goes through Web Audio, because iOS ignores an <audio> element's volume.
let music = null;

function initMusic() {			// call this in a click handler, or the browser won't let us play
	const context = new (window.AudioContext || window.webkitAudioContext)();
	const element = new Audio();
	const gain = context.createGain();
	context.createMediaElementSource(element).connect(gain).connect(context.destination);
	context.resume();
	music = { context, element, gain, playing: false };
}

function startMusicElement() {
	music.element.play().catch((error) => {
		if (error.name !== 'AbortError')		// (it's normal to be interrupted by the next song)
			console.warn("Can't play music:", error);
	});
}

function playMusic(path, loop) {
	const name = path.match(/([^:/]+)\.aiff$/)[1];
	music.element.src = `music/${name}.mp3`;
	music.element.loop = loop;
	music.playing = true;
	startMusicElement();
}

function stopMusic() {
	if (!music)
		return;
	music.playing = false;
	music.element.pause();
}

function pauseMusic(pause) {
	if (pause)
		music.element.pause();
	else if (music.playing && music.element.paused && !music.element.ended)
		startMusicElement();
}

function setMusicVolume(volume) {
	music.gain.gain.value = volume;
}

function allAudioContexts() {
	return [music?.context, window.Module?.SDL3?.audioContext].filter((c) => c && c.state !== 'closed');
}

function suspendAudio() {
	allAudioContexts().forEach((context) => context.suspend());
}

function resumeAudio() {
	allAudioContexts().forEach((context) => context.resume());
}


// ---------------------------------------------------------------- Canvas

function resizeCanvas() {
	const scale = Math.min(window.devicePixelRatio || 1, MAX_PIXEL_RATIO) * Number($('resolution').value);
	const width = Math.max(1, Math.round(canvas.clientWidth * scale));
	const height = Math.max(1, Math.round(canvas.clientHeight * scale));
	if (canvas.width !== width || canvas.height !== height) {
		canvas.width = width;
		canvas.height = height;
	}
}

function toggleFullscreen() {
	if (document.fullscreenElement)
		document.exitFullscreen();
	else
		document.documentElement.requestFullscreen({ navigationUI: 'hide' })
			.then(() => screen.orientation?.lock?.('landscape'))
			.catch(() => {});	// not all devices can lock the orientation
	canvas.focus();
}

if (!document.documentElement.requestFullscreen)
	body.add('no-fullscreen');		// iPhones: use "Add to Home Screen" instead
$('fullscreen').onclick = toggleFullscreen;

let idleTimer = 0;
function onMouseMove() {
	body.remove('idle');
	clearTimeout(idleTimer);
	idleTimer = setTimeout(() => body.add('idle'), 2500);
}
window.addEventListener('mousemove', onMouseMove);
onMouseMove();

// Lets the canvas bypass a queue in the browser's compositor: 58 instead of 43 fps on a 2010 laptop.
// Not on phones and tablets, where some browsers flicker. Override with ?desync=1 or ?desync=0.
const options = new URLSearchParams(location.search);
const desynchronized = options.has('desync')
	? options.get('desync') !== '0'
	: matchMedia('(pointer: fine)').matches;
canvas.getContext = (type, attributes) =>
	HTMLCanvasElement.prototype.getContext.call(canvas, type, { ...attributes, desynchronized });

canvas.addEventListener('webglcontextlost', (event) => {
	event.preventDefault();
	crash('The browser has reset the graphics. Please reload the page.\nYour progress is saved.');
});


// ---------------------------------------------------------------- Start

const resolution = readStorage('resolution');
if (resolution)
	$('resolution').value = new TextDecoder().decode(resolution);
if (!$('resolution').value)
	$('resolution').value = '1';
$('resolution').onchange = () => writeStorage('resolution', new TextEncoder().encode($('resolution').value));

document.addEventListener('visibilitychange', () => {
	if (!running)
		return;
	if (document.hidden) {
		Module._Web_PageHidden();		// saves, and pauses the race
		suspendAudio();
	} else {
		resumeAudio();
	}
});

// iOS suspends audio after a phone call or when Siri comes up, and wants a touch to resume it.
window.addEventListener('pointerdown', () => {
	if (running && !document.hidden)
		resumeAudio();
});

async function start() {
	body.remove('start');
	initMusic();

	if (typeof DecompressionStream === 'undefined' || typeof WebAssembly === 'undefined') {
		crash('This browser is too old to run the game.');
		return;
	}

	const core = await downloadPackWithRetries('core', 'Loading');
	showLoading('Starting…');

	window.Module = {
		canvas,
		arguments: options.getAll('arg'),
		print: (text) => console.log(text),
		printErr: (text) => console.warn(text),
		onAbort: (reason) => crash(`The game has crashed.\n${reason}`),
		preRun: [() => mountFiles(core)],
		page: {
			setLayout: (layout) => {
				running = true;
				hideLoading();
				Touch.setLayout(layout);
				resizeCanvas();
			},
			gameEnded: (message) => crash(message ? `The game has crashed.\n${message}` : 'Thanks for playing!'),
			loadTrack,
			isTrackLoaded: (number) => track.loaded && track.number === number,
			readStorage,
			writeStorage,
			playMusic,
			stopMusic,
			pauseMusic,
			setMusicVolume,
		},
	};

	window.addEventListener('error', (event) => crash(`The game has crashed.\n${event.message}`));

	const script = document.createElement('script');
	script.src = 'CroMagRally.js';
	script.onerror = () => crash("Couldn't download the game.");
	script.onload = () => {
		// SDL sets the size of the canvas when it opens its window; take over from there.
		Touch.init((buttons, x, y) => running && Module._Web_Touch(buttons, x, y));
		new ResizeObserver(resizeCanvas).observe(canvas);
	};
	document.body.append(script);
}

$('play').onclick = start;
$('play').focus();
