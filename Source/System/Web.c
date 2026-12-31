// WEB PLATFORM LAYER
// This file is part of Cro-Mag Rally. https://github.com/jorio/cromagrally
//
// The functions named Web_JS_* are in web/library.js, which forwards them to web/page.js.

#if __EMSCRIPTEN__

#include "game.h"
#include "web.h"
#include "benchmark.h"
#include <emscripten.h>
#include <emscripten/html5.h>

extern void Web_JS_SetLayout(int layout);
extern void Web_JS_GameEnded(const char* errorMessage);
extern void Web_JS_LoadTrack(int trackNum);
extern int  Web_JS_IsTrackLoaded(int trackNum);
extern int  Web_JS_ReadStorage(const char* key, void* buffer, int bufferSize);
extern int  Web_JS_WriteStorage(const char* key, const void* data, int size);
extern void Web_JS_PlayMusic(const char* path, int loop);
extern void Web_JS_StopMusic(void);
extern void Web_JS_PauseMusic(int pause);
extern void Web_JS_SetMusicVolume(float volume);

enum							// keep in sync with web/touch.js
{
	LAYOUT_MENU,
	LAYOUT_CAR,
	LAYOUT_SUBMARINE,
};

static const int8_t kTouchButtonNeeds[] =		// bit numbers in Web_Touch's first parameter. Keep in sync with web/touch.js
{
	kNeed_UIUp,
	kNeed_UIDown,
	kNeed_UILeft,
	kNeed_UIRight,
	kNeed_UIConfirm,
	kNeed_UIBack,
	kNeed_UIPause,
	kNeed_Forward,
	kNeed_Backward,
	kNeed_Brakes,
	kNeed_ThrowForward,
	kNeed_ThrowBackward,
	kNeed_CameraMode,
};

static uint32_t		gTouchedNow = 0;			// need bits
static uint32_t		gTouchedSinceLastFrame = 0;	// so that we don't miss a tap that's shorter than a frame
static uint32_t		gTouchedThisFrame = 0;
static float		gTouchSteerX = 0;
static float		gTouchSteerY = 0;
static Boolean		gPauseRequested = false;


#pragma mark - Display

/******************** GET CANVAS SIZE ************************/
//
// The page decides how many pixels we get.
//

void Web_GetCanvasSize(int* width, int* height)
{
	emscripten_get_canvas_element_size("#canvas", width, height);
	*width = SDL_max(1, *width);
	*height = SDL_max(1, *height);
}

/******************** END FRAME ************************/

void Web_EndFrame(void)
{
	static int previousLayout = -1;

	int layout = LAYOUT_MENU;
	if (gIsInGame && !gGamePaused && !gIsSelfRunningDemo)
		layout = gTrackNum == TRACK_NUM_ATLANTIS ? LAYOUT_SUBMARINE : LAYOUT_CAR;

	if (layout != previousLayout)
	{
		Web_JS_SetLayout(layout);
		previousLayout = layout;
	}
}

void Web_GameEnded(const char* errorMessage)
{
	emscripten_cancel_main_loop();
	Web_JS_GameEnded(errorMessage);
}

/******************** PAGE HIDDEN ************************/
//
// Called by the page when the player switches to another tab or app.
// We may never get another chance to save.
//

EMSCRIPTEN_KEEPALIVE void Web_PageHidden(void)
{
	SavePrefs();

	if (gIsInGame && !gGamePaused && !gIsSelfRunningDemo && !IsBenchmarkRunning() && !IsInputScriptRunning())
		gPauseRequested = true;
}


#pragma mark - Touch controls

/******************** TOUCH ************************/
//
// Called by the page whenever a finger moves. Steering is -1...1, positive is right/up.
//

EMSCRIPTEN_KEEPALIVE void Web_Touch(uint32_t buttons, float steerX, float steerY)
{
	uint32_t needs = 0;
	for (size_t i = 0; i < sizeof(kTouchButtonNeeds); i++)
	{
		if (buttons & (1u << i))
			needs |= 1u << kTouchButtonNeeds[i];
	}

	gTouchedSinceLastFrame |= needs;
	gTouchedNow = needs;
	gTouchSteerX = SDL_clamp(steerX, -1.0f, 1.0f);
	gTouchSteerY = SDL_clamp(steerY, -1.0f, 1.0f);
}

void Web_UpdateTouch(void)
{
	_Static_assert(NUM_CONTROL_NEEDS <= 32, "needs don't fit in the bit mask");

	gTouchedThisFrame = gTouchedNow | gTouchedSinceLastFrame;
	gTouchedSinceLastFrame = 0;

	if (gPauseRequested)
	{
		gTouchedThisFrame |= 1u << kNeed_UIPause;
		gPauseRequested = false;
	}
}

Boolean Web_IsNeedDown(int needID)
{
	return 0 != (gTouchedThisFrame & (1u << needID));
}

float Web_GetAnalogNeed(int needID)
{
	switch (needID)
	{
		case kNeed_Left:		return SDL_max(0, -gTouchSteerX);
		case kNeed_Right:		return SDL_max(0, gTouchSteerX);
		case kNeed_Forward:		return SDL_max(0, -gTouchSteerY);		// submarine: nose down
		case kNeed_Backward:	return SDL_max(0, gTouchSteerY);		// submarine: nose up
		default:				return 0;
	}
}


#pragma mark - Data

/******************** LOAD TRACK DATA ************************/
//
// The page shows progress, and lets the player retry if the download fails.
//

CO_FUNC Web_LoadTrackData(int trackNum)
{
	CO_BEGIN;

	Web_JS_LoadTrack(trackNum);
	while (!Web_JS_IsTrackLoaded(trackNum))
	{
		CO_YIELD();
	}

	CO_END;
}


#pragma mark - Saved files

int Web_ReadStorage(const char* key, void* buffer, int bufferSize)
{
	return Web_JS_ReadStorage(key, buffer, bufferSize);
}

Boolean Web_WriteStorage(const char* key, const void* data, int size)
{
	return Web_JS_WriteStorage(key, data, size);
}


#pragma mark - Music

void Web_PlayMusic(const char* path, Boolean loop)	{ Web_JS_PlayMusic(path, loop); }
void Web_StopMusic(void)							{ Web_JS_StopMusic(); }
void Web_PauseMusic(Boolean pause)					{ Web_JS_PauseMusic(pause); }
void Web_SetMusicVolume(float volume)				{ Web_JS_SetMusicVolume(volume); }

#else

typedef int WebIsEmptyOnOtherPlatforms;		// ISO C forbids an empty translation unit

#endif
