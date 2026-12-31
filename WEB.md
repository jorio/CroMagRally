# Cro-Mag Rally for the web

The web version runs on WebGL 1 with a single thread, so any static web server will do. No special headers are needed.

## Build

You need the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) (tested with 6.0.12), CMake 3.21+, Python 3, and ffmpeg with MP3 support for the music.

```
git submodule update --init extern/Pomme
source /path/to/emsdk/emsdk_env.sh
emcmake cmake -B build-web
cmake --build build-web --parallel
```

The first build downloads and compiles SDL3 if Emscripten doesn't have it yet.

## Try it

```
cd build-web/site
python3 -m http.server 8000
```

Then open http://localhost:8000. Opening index.html directly from the disk doesn't work.

## Deploy

Upload everything in `build-web/site`:

| File | Size | Loaded |
|---|---|---|
| `index.html`, `page.js`, `touch.js`, `CroMagRally.js`, `CroMagRally.wasm` | 1.6 MB | at the start |
| `data/core.pack` | 21 MB | at the start |
| `data/track1.pack` … `track17.pack` | 1–5 MB each | when a track is played |
| `music/*.mp3` | 3 MB each | streamed |

- Let the server compress `.js` and `.wasm`. The packs and the music are compressed already.
- `.wasm` should be served as `application/wasm`, or it loads slower.
- Always upload `CroMagRally.js` and `CroMagRally.wasm` together.

Browsers: recent versions of Chrome, Edge, Firefox, and Safari 16.4 or later. So far it's only been tested in a Chromium browser on Linux.

## Options

Add these to the address:

- `?arg=--track&arg=3`: any command line option of the game, one `arg` per word (see `ParseCommandLine` in `Source/Boot.cpp`)
- `?desync=0` or `?desync=1`: turn the low-latency canvas off or on. By default, it's on for devices with a mouse. If the picture flickers or tears, turn it off.

## What's different from the desktop version

- **Saved games:** settings, tournament progress and records are in the browser's localStorage (`cromagrally.Prefs`, `cromagrally.Scoreboard`). They're also saved when the tab is hidden.
- **Hiding the tab** pauses the race and the sound.
- **Fullscreen** is a button on the page, not in the settings menu. There's no "Quit".
- **Touch controls** appear on touch screens, and go away when a key is pressed. Steering is proportional. In Atlantis, the pad also goes up and down.
- **2 to 4 players** need gamepads, as on the desktop (one player can use the keyboard).

## How it works

| File | Purpose |
|---|---|
| `Source/Headers/coop.h` | A web page can't block, so every loop that waits for a frame is a small coroutine. Desktop builds use the same code. |
| `Source/3D/GLCompat.c` | Runs the game's OpenGL 1.x calls on OpenGL ES 2 / WebGL 1. To try it on the desktop: `cmake -DUSE_GLES2_SHIM=1` |
| `Source/System/Web.c`, `web/library.js`, `web/page.js` | Loading, saving, music, canvas size |
| `web/touch.js` | Touch controls |
| `web/pack.py` | Makes the data packs and the MP3s |

## Tests and measurements

These options work in all builds:

- `--benchmark 400 --track 1`: 400 frames of a race that's always the same, then prints the timing
- `--screenshot 330 out.bmp`: together with `--benchmark`, saves one frame for comparison
- `--script "60:Return 120:Down 200:shot=x.bmp 210:autopilot 300:quit"`: presses keys at certain frames

Results on a 2010 laptop (Core i5 M520, Intel Ironlake graphics, 60 Hz), 1080×608, one player:

| Web version (Thorium) | Frame rate |
|---|---|
| Tracks 1, 7 and 9, with the low-latency canvas | 58 fps |
| Same, without it | 40–43 fps |
| Track 1 without it, resolution set to Low | 52–59 fps |

- The game's own code uses less than 20% of the CPU time. The limit is the number of pixels.
- The freeze at the start of a race went from 0.7 to 0.4 seconds by compiling the shaders at startup.
- Browser benchmarks only count if they run with normal frame pacing (`--script … --vsync`). With `--benchmark`, the browser doesn't wait for the graphics.
- On the desktop, frame times are the same as before (7 to 8 ms at best). Link-time optimization didn't help.
