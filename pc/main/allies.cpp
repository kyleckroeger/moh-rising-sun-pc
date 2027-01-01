// The allies_stay setting, as the game asks for it (pc/allies.h).
#include "user_settings.hpp"

#include <pc/allies.h>

extern "C" BOOL pcAlliesStay(void) { return pc::userSettings().on("allies_stay"); }
