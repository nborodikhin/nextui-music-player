#include "ui/view/surface_view.hpp"

#include <utility>

void SurfaceView::setOnDraw(std::function<void(SDL_Surface* surface)> callback) {
    onDraw = std::move(callback);
    dirty  = true;
}

void SurfaceView::invalidate() { dirty = true; }

void SurfaceView::draw(UiDrawContext& context) {
    dirty = false;
    if (!onDraw) return;
    SDL_Surface* surface = context.getSurface();
    if (!surface) return;
    onDraw(surface);
}
