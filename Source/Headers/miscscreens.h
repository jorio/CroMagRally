//
// miscscreens.h
//

#include "coop.h"
#include "menu.h"

// Set by those screens that the user can back out of
extern Boolean gScreenBailed;

CO_FUNC DoWarmUpScreen(void);
CO_FUNC DisplayPicture(const char* picturePath, float timeout);
CO_FUNC DoPaused(void);
CO_FUNC ShowAgePicture(int age);
CO_FUNC ShowLoadingPicture(void);

CO_FUNC DoMainMenuScreen(void);

CO_FUNC DoFailedMenu(const char* headerString);
CO_FUNC DoTitleScreen(void);
CO_FUNC DoAgeConqueredScreen(void);

CO_FUNC DoCharacterSelectScreen(short whichPlayer, Boolean allowAborting);
CO_FUNC DoCreditsScreen(void);
CO_FUNC DoTournamentWinScreen(void);

CO_FUNC DoHelpScreen(void);
CO_FUNC SelectSingleTrack(void);

CO_FUNC DoMultiPlayerVehicleSelections(void);
CO_FUNC DoVehicleSelectScreen(short whichPlayer, Boolean allowAborting);

CO_FUNC DoLocalGatherScreen(void);

CO_FUNC DoPhysicsEditor(void);

void RegisterSettingsMenu(const MenuItem* junk);

