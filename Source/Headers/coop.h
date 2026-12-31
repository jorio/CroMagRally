//
// coop.h
//
// Minimal stackless coroutines, so that screens can be written top to bottom
// yet hand control back to the caller after every frame. A web page can't block
// in a loop, so nothing in the game may wait for a frame without yielding.
//
// Rules for a CO_FUNC:
// - Body goes between CO_BEGIN and CO_END.
// - It returns true when finished, false if it wants to be called again next frame.
//   Call it with CO_CALL from another CO_FUNC.
// - Local variables that are needed after a CO_YIELD or CO_CALL must be static, and
//   be assigned explicitly (an initializer would only run once per program!).
// - Parameters are passed anew for each frame.
// - Don't CO_YIELD or CO_CALL within a nested switch statement.
// - Not reentrant.
//

#pragma once

#include <stdbool.h>

#if defined(__GNUC__) || defined(__clang__)
	#define CO_FUNC			__attribute__((warn_unused_result)) bool
	#define CO_FALLTHROUGH	__attribute__((fallthrough))
#else
	#define CO_FUNC			bool
	#define CO_FALLTHROUGH	(void) 0
#endif

#define CO_BEGIN															\
	static int coResumePoint = 0;											\
	switch (coResumePoint)													\
	{																		\
		case 0:

#define CO_END																\
	}																		\
	coResumePoint = 0;														\
	return true

		/* END THIS FRAME */

#define CO_YIELD()															\
	do																		\
	{																		\
		coResumePoint = __LINE__;											\
		return false;														\
		case __LINE__:;														\
	} while (0)

		/* RUN ANOTHER CO_FUNC UNTIL IT IS FINISHED */

#define CO_CALL(call)														\
	do																		\
	{																		\
		coResumePoint = __LINE__;											\
		CO_FALLTHROUGH;														\
		case __LINE__:														\
		if (!(call))														\
			return false;													\
	} while (0)

		/* LEAVE EARLY */

#define CO_RETURN()															\
	do																		\
	{																		\
		coResumePoint = 0;													\
		return true;														\
	} while (0)
