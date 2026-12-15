#pragma once
// A picture file as an SDL surface (RGBA). SDL itself loads only PNG and BMP; GitHub serves its profile pictures as JPEG whatever the file name says.
#include <SDL3/SDL.h>

#include <string>

namespace mkmanager {
SDL_Surface* loadPicture(const std::string& file); // PNG or JPEG; nullptr if the file is missing or isn't a picture. Free with SDL_DestroySurface
}
