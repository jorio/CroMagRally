// BENCHMARK.C
// This file is part of Cro-Mag Rally. https://github.com/jorio/cromagrally
//
// Runs a fixed number of frames of an autopiloted race with a fixed timestep
// and a fixed random seed, then prints timings. Frame N always shows the same
// scene, so renderers can be compared by screenshot.

#include "game.h"
#include "benchmark.h"
#include <SDL3/SDL.h>

#define WARMUP_FRAMES 60

static Uint64	gBenchFrameStart;
static Uint64	gBenchMoveEnd;
static int		gBenchFrame;
static float*	gBenchFrameTimes;
static double	gBenchMoveTotal;
static double	gBenchDrawTotal;

static int CompareFloats(const void* a, const void* b)
{
	float x = *(const float*) a;
	float y = *(const float*) b;
	return (x > y) - (x < y);
}

void Benchmark_BeginFrame(void)
{
	gBenchFrameStart = SDL_GetPerformanceCounter();
}

void Benchmark_MoveDone(void)
{
	gBenchMoveEnd = SDL_GetPerformanceCounter();
}

static void PrintReport(int n)
{
	double total = 0;
	for (int i = 0; i < n; i++)
		total += gBenchFrameTimes[i];

	SDL_qsort(gBenchFrameTimes, n, sizeof(float), CompareFloats);

	int numSlow = SDL_max(1, n / 100);
	double slow = 0;
	for (int i = n - numSlow; i < n; i++)
		slow += gBenchFrameTimes[i];

	SDL_Log("BENCHMARK track=%d players=%d size=%dx%d frames=%d fps=%.1f low1%%=%.1f frame=%.2fms median=%.2fms move=%.2fms draw=%.2fms",
		gTrackNum + 1, gNumRealPlayers, gGameWindowWidth, gGameWindowHeight, n,
		1000.0 * n / total,
		1000.0 * numSlow / slow,
		total / n,
		gBenchFrameTimes[n / 2],
		gBenchMoveTotal / n,
		gBenchDrawTotal / n);
}

Boolean Benchmark_EndFrame(void)
{
	Uint64 now = SDL_GetPerformanceCounter();
	double toMS = 1000.0 / SDL_GetPerformanceFrequency();

	if (!gBenchFrameTimes)
		gBenchFrameTimes = (float*) SDL_calloc(gCommandLine.benchmarkFrames, sizeof(float));

	int sample = gBenchFrame - WARMUP_FRAMES;
	gBenchFrame++;

	if (sample >= 0)
	{
		gBenchFrameTimes[sample] = (now - gBenchFrameStart) * toMS;
		gBenchMoveTotal += (gBenchMoveEnd - gBenchFrameStart) * toMS;
		gBenchDrawTotal += (now - gBenchMoveEnd) * toMS;
	}

	if (sample + 1 < gCommandLine.benchmarkFrames)
		return false;

	PrintReport(gCommandLine.benchmarkFrames);
	SDL_free(gBenchFrameTimes);
	gBenchFrameTimes = NULL;
	return true;
}

static void SaveScreenshot(const char* path)
{
	int w = gGameWindowWidth;
	int h = gGameWindowHeight;
	SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
	if (!surface)
		return;

	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
	SDL_FlipSurface(surface, SDL_FLIP_VERTICAL);
	SDL_SaveBMP(surface, path);
	SDL_DestroySurface(surface);
}

void Benchmark_TakeScreenshotIfNeeded(void)
{
	if (gCommandLine.screenshotPath && gBenchFrame == gCommandLine.screenshotFrame)
		SaveScreenshot(gCommandLine.screenshotPath);
}

/********************** INPUT SCRIPT ************************/
//
// Presses keys at given frames, so that menus can be tested without a user.
// The game runs with a fixed timestep of 1/60 s meanwhile.
//
// Usage: --script "60:Return 120:Down 130:B+R+I:10 200:shot=menu.bmp 210:autopilot 300:quit"
//
// Each item is FRAME:ACTION. Keys go by their SDL names, with '_' for spaces
// (e.g. Left_Shift), are joined with '+', and may be followed by :DURATION in frames.
//

#define DEFAULT_KEY_DURATION 4

static int		gScriptFrame;
static Boolean	gScriptKeys[SDL_SCANCODE_COUNT];

static void RunScriptCommands(void)
{
	const char* cursor = gCommandLine.script;
	char action[256];
	int frame;
	int n;

	while (SDL_sscanf(cursor, " %d:%255s%n", &frame, action, &n) == 2)
	{
		cursor += n;

		if (frame != gScriptFrame)
			continue;

		if (0 == SDL_strncmp(action, "shot=", 5))
			SaveScreenshot(action + 5);
		else if (0 == SDL_strcmp(action, "autopilot"))
			gAutoPilot = !gAutoPilot;

		SDL_Log("SCRIPT frame=%d %s (ingame=%d paused=%d track=%d objs=%d ptrs=%d)", frame, action,
			gIsInGame, gGamePaused, gTrackNum, gNumObjectNodes, gNumPointers);
	}
}

void InputScript_EndFrame(void)
{
	if (!IsInputScriptRunning())
		return;

	RunScriptCommands();
	gScriptFrame++;
}

static void UpdateScriptKeys(void)
{
	const char* cursor = gCommandLine.script;
	char action[256];
	int frame;
	int n;

	SDL_memset(gScriptKeys, 0, sizeof(gScriptKeys));

	while (SDL_sscanf(cursor, " %d:%255s%n", &frame, action, &n) == 2)
	{
		cursor += n;

		int duration = DEFAULT_KEY_DURATION;
		char* colon = SDL_strchr(action, ':');
		if (colon)
		{
			*colon = '\0';
			duration = SDL_atoi(colon + 1);
		}

		if (gScriptFrame < frame || gScriptFrame >= frame + duration)
			continue;

		char* savePtr = NULL;
		for (char* key = SDL_strtok_r(action, "+", &savePtr); key; key = SDL_strtok_r(NULL, "+", &savePtr))
		{
			for (char* c = key; *c; c++)
			{
				if (*c == '_')
					*c = ' ';
			}

			gScriptKeys[SDL_GetScancodeFromName(key)] = true;
		}
	}
}

Boolean InputScript_IsKeyDown(int scancode)
{
	static int lastFrame = -1;

	if (lastFrame != gScriptFrame)
	{
		lastFrame = gScriptFrame;
		UpdateScriptKeys();
	}

	return gScriptKeys[scancode];
}

Boolean InputScript_WantsQuit(void)
{
	const char* cursor = gCommandLine.script;
	char action[256];
	int frame;
	int n;

	while (cursor && SDL_sscanf(cursor, " %d:%255s%n", &frame, action, &n) == 2)
	{
		cursor += n;
		if (gScriptFrame >= frame && 0 == SDL_strcmp(action, "quit"))
			return true;
	}

	return false;
}
