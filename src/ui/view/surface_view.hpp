#ifndef __UI_VIEW_SURFACE_VIEW_HPP__
#define __UI_VIEW_SURFACE_VIEW_HPP__

#include <functional>

#include <SDL2/SDL.h>

#include "ui/view/ui_view.hpp"

/**
 * A view whose content is drawn directly into its surface by a caller-supplied callback.
 */
class SurfaceView : public UiView {
public:
    SurfaceView() = default;

    /** Sets the callback that draws the view into `surface`. */
    void setOnDraw(std::function<void(SDL_Surface* surface)> callback);

    /** Marks the view dirty so it redraws on the next frame. */
    void invalidate();

    bool isDirty() const override { return dirty; }
    void draw(UiDrawContext& context) override;

private:
    std::function<void(SDL_Surface* surface)> onDraw;
    bool dirty = true;
};

#endif
