//
// web.h
//
// What the web version does differently: see Web.c, and web/page.js for the browser's side.
//

#pragma once

#if __EMSCRIPTEN__

#include "coop.h"

		/* DISPLAY */

void Web_GetCanvasSize(int* width, int* height);
void Web_EndFrame(void);							// call once per frame, tells the page which touch controls to show
void Web_GameEnded(const char* errorMessage);		// NULL if the player quit

		/* TOUCH CONTROLS */

void Web_UpdateTouch(void);							// call once per frame, before querying needs
Boolean Web_IsNeedDown(int needID);
float Web_GetAnalogNeed(int needID);				// 0...1

		/* DATA */

CO_FUNC Web_LoadTrackData(int trackNum);			// finished once the track's files are available

		/* SAVED FILES (LOCALSTORAGE) */

int Web_ReadStorage(const char* key, void* buffer, int bufferSize);		// returns # of bytes, or -1 if there's no such key
Boolean Web_WriteStorage(const char* key, const void* data, int size);

		/* MUSIC */

void Web_PlayMusic(const char* path, Boolean loop);
void Web_StopMusic(void);
void Web_PauseMusic(Boolean pause);
void Web_SetMusicVolume(float volume);

#endif
