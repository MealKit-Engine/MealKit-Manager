#include "ImageFile.h"

// stb_image from SDL's own source tree (public domain, the same copy SDL decodes PNG with); static functions, so it doesn't clash with SDL's
#define STB_IMAGE_STATIC
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_GIF
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/SDL/src/video/stb_image.h"

namespace mkmanager {

SDL_Surface* loadPicture(const std::string& file) {
    size_t size = 0;
    void* data = SDL_LoadFile(file.c_str(), &size);
    if (!data) return nullptr;
    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(data), static_cast<int>(size), &width, &height, &channels, 4);
    SDL_free(data);
    if (!pixels) return nullptr;
    SDL_Surface* view = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels, width * 4);
    SDL_Surface* copy = view ? SDL_DuplicateSurface(view) : nullptr; // the surface owns its pixels, stb's buffer goes
    if (view) SDL_DestroySurface(view);
    stbi_image_free(pixels);
    return copy;
}

} // namespace mkmanager
