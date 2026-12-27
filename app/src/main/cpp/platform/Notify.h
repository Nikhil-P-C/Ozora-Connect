// platform/Notify.h - the one hook the Painter needs from the platform (system emoji). Unused here: the bundled font draws them.
#pragma once
#include <SDL3/SDL.h>
#include <string>
namespace om { namespace platform { inline SDL_Surface* renderEmoji(const std::string&, int) { return nullptr; } } }
