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

void Benchmark_TakeScreenshotIfNeeded(void)
{
	if (!gCommandLine.screenshotPath || gBenchFrame != gCommandLine.screenshotFrame)
		return;

	int w = gGameWindowWidth;
	int h = gGameWindowHeight;
	SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
	if (!surface)
		return;

	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
	SDL_FlipSurface(surface, SDL_FLIP_VERTICAL);
	SDL_SaveBMP(surface, gCommandLine.screenshotPath);
	SDL_DestroySurface(surface);
}
