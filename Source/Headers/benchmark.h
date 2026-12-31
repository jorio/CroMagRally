//
// benchmark.h
//
// Repeatable benchmark & screenshot mode (see --benchmark and --screenshot in Boot.cpp).
//

#pragma once

#include "main.h"

#define IsBenchmarkRunning() (gCommandLine.benchmarkFrames > 0)
#define IsInputScriptRunning() (gCommandLine.script != NULL)

void Benchmark_BeginFrame(void);
void Benchmark_MoveDone(void);
Boolean Benchmark_EndFrame(void);			// returns true when the benchmark is over
void Benchmark_TakeScreenshotIfNeeded(void);	// call right before swapping buffers

void InputScript_EndFrame(void);			// call right before swapping buffers
Boolean InputScript_IsKeyDown(int scancode);
Boolean InputScript_WantsQuit(void);
