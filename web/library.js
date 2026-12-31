// Lets the game's C code (Source/System/Web.c) call the page (page.js).

mergeInto(LibraryManager.library, {
	Web_JS_SetLayout: (layout) => Module.page.setLayout(layout),
	Web_JS_GameEnded__deps: ['$UTF8ToString'],
	Web_JS_GameEnded: (message) => Module.page.gameEnded(message ? UTF8ToString(message) : ''),

	Web_JS_LoadTrack: (track) => Module.page.loadTrack(track),
	Web_JS_IsTrackLoaded: (track) => Module.page.isTrackLoaded(track) ? 1 : 0,

	Web_JS_ReadStorage__deps: ['$UTF8ToString'],
	Web_JS_ReadStorage: (key, buffer, size) => {
		const bytes = Module.page.readStorage(UTF8ToString(key));
		if (!bytes)
			return -1;
		if (bytes.length <= size)
			HEAPU8.set(bytes, buffer);
		return bytes.length;
	},
	Web_JS_WriteStorage__deps: ['$UTF8ToString'],
	Web_JS_WriteStorage: (key, data, size) =>
		Module.page.writeStorage(UTF8ToString(key), HEAPU8.slice(data, data + size)) ? 1 : 0,

	Web_JS_PlayMusic__deps: ['$UTF8ToString'],
	Web_JS_PlayMusic: (path, loop) => Module.page.playMusic(UTF8ToString(path), !!loop),
	Web_JS_StopMusic: () => Module.page.stopMusic(),
	Web_JS_PauseMusic: (pause) => Module.page.pauseMusic(!!pause),
	Web_JS_SetMusicVolume: (volume) => Module.page.setMusicVolume(volume),
});
