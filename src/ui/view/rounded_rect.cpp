#include "ui/view/rounded_rect.hpp"

#include <algorithm>
#include <map>
#include <memory>

namespace {

struct SurfaceDeleter {
    void operator()(SDL_Surface* surface) const { SDL_FreeSurface(surface); }
};

using SurfacePtr = std::unique_ptr<SDL_Surface, SurfaceDeleter>;

/** The count of samples along each side of a pixel, for the coverage of the edge */
constexpr int kSamples = 4;

/** Returns the part of the pixel at `x`, `y` that is inside a circle of `radius` at its center. */
float getCoverage(int x, int y, int radius) {
    int inside = 0;
    for (int sy = 0; sy < kSamples; sy++) {
        for (int sx = 0; sx < kSamples; sx++) {
            const float dx = static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSamples - radius;
            const float dy = static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSamples - radius;
            if (dx * dx + dy * dy <= static_cast<float>(radius * radius)) inside++;
        }
    }
    return static_cast<float>(inside) / (kSamples * kSamples);
}

/** Returns a white circle of `radius` whose alpha is the coverage of each pixel. The cache keeps it. */
SDL_Surface* getCircleMask(int radius) {
    static std::map<int, SurfacePtr> masks;
    if (auto found = masks.find(radius); found != masks.end()) return found->second.get();

    const int size = radius * 2;
    SurfacePtr mask{SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888)};
    if (!mask) return nullptr;
    SDL_LockSurface(mask.get());
    for (int y = 0; y < size; y++) {
        auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(mask->pixels) + y * mask->pitch);
        for (int x = 0; x < size; x++) {
            const auto alpha = static_cast<uint32_t>(getCoverage(x, y, radius) * 255.0f + 0.5f);
            row[x]           = (alpha << 24) | 0x00FFFFFF;
        }
    }
    SDL_UnlockSurface(mask.get());
    SDL_SetSurfaceBlendMode(mask.get(), SDL_BLENDMODE_BLEND);
    return masks.emplace(radius, std::move(mask)).first->second.get();
}

}  // namespace

void fillRoundedRect(SDL_Surface* surface, const SDL_Rect& rect, int radius, uint32_t color) {
    if (!surface || rect.w <= 0 || rect.h <= 0) return;
    radius = std::min({radius, rect.w / 2, rect.h / 2});
    SDL_Surface* mask = radius > 0 ? getCircleMask(radius) : nullptr;
    if (!mask) {
        SDL_Rect whole = rect;
        SDL_FillRect(surface, &whole, color);
        return;
    }

    // The middle band takes the whole width, and the bands above and below it end at the corners
    SDL_Rect middle = {rect.x, rect.y + radius, rect.w, rect.h - radius * 2};
    SDL_Rect top    = {rect.x + radius, rect.y, rect.w - radius * 2, radius};
    SDL_Rect bottom = {rect.x + radius, rect.y + rect.h - radius, rect.w - radius * 2, radius};
    if (middle.h > 0) SDL_FillRect(surface, &middle, color);
    if (top.w > 0) {
        SDL_FillRect(surface, &top, color);
        SDL_FillRect(surface, &bottom, color);
    }

    uint8_t red, green, blue, alpha;
    SDL_GetRGBA(color, surface->format, &red, &green, &blue, &alpha);
    SDL_SetSurfaceColorMod(mask, red, green, blue);
    SDL_SetSurfaceAlphaMod(mask, alpha);
    const int right  = rect.x + rect.w - radius;
    const int lower  = rect.y + rect.h - radius;
    const int left   = rect.x;
    const int upper  = rect.y;
    const SDL_Rect corners[4][2] = {
        {{0, 0, radius, radius}, {left, upper, radius, radius}},
        {{radius, 0, radius, radius}, {right, upper, radius, radius}},
        {{0, radius, radius, radius}, {left, lower, radius, radius}},
        {{radius, radius, radius, radius}, {right, lower, radius, radius}},
    };
    for (const auto& corner : corners) {
        SDL_Rect source = corner[0];
        SDL_Rect target = corner[1];
        SDL_BlitSurface(mask, &source, surface, &target);
    }
}
