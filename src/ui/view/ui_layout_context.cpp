#include "ui/view/ui_layout_context.hpp"

#include <algorithm>

#include "ui/view/ui_view.hpp"

namespace {

SDL_Rect intersect(const SDL_Rect& a, const SDL_Rect& b) {
    SDL_Rect result;
    if (!SDL_IntersectRect(&a, &b, &result)) return SDL_Rect{a.x, a.y, 0, 0};
    return result;
}

}  // namespace

UiLayoutContext UiLayoutContext::makeRoot(UiSize screenSize, UiLayerMode mode, UiContext& context) {
    UiLayoutContext root;
    root.uiContext   = &context;
    root.maxSize     = screenSize;
    root.size        = screenSize;
    root.clipRect    = SDL_Rect{0, 0, screenSize.w, screenSize.h};
    root.layerMode   = mode;
    return root;
}

UiLayoutContext& UiLayoutContext::layoutChild(UiView& childView, const SDL_Rect& rect) {
    return layoutChildIn(childView, rect, nullptr);
}

UiLayoutContext& UiLayoutContext::layoutChild(UiView& childView, const SDL_Rect& rect,
                                              const SDL_Rect& clip) {
    return layoutChildIn(childView, rect, &clip);
}

UiLayoutContext& UiLayoutContext::layoutChildIn(UiView& childView, const SDL_Rect& rect,
                                                const SDL_Rect* clip) {
    UiLayoutContext& child = children.emplace_back();
    child.view             = &childView;
    child.uiContext        = uiContext;
    child.origin           = SDL_Point{origin.x + rect.x, origin.y + rect.y};
    child.maxSize          = UiSize{rect.w, rect.h};
    child.size             = child.maxSize;
    child.targetLayer      = targetLayer;
    child.layerMode        = layerMode;
    child.clipRect         = intersect(clipRect, getScreenRect());
    if (clip) {
        const SDL_Rect screenClip = {origin.x + clip->x, origin.y + clip->y, clip->w, clip->h};
        child.clipRect            = intersect(child.clipRect, screenClip);
    }
    if (uiContext) childView.prepareLayout(*uiContext);
    childView.layout(child);
    childView.size = child.size;
    return child;
}

UiLayoutContext UiLayoutContext::createMeasuringContext() const {
    // The measuring context is not a child of this one, thus the compositor never reads it
    UiLayoutContext measuring;
    measuring.view        = view;
    measuring.uiContext   = uiContext;
    measuring.origin      = origin;
    measuring.maxSize     = maxSize;
    measuring.size        = size;
    measuring.clipRect    = clipRect;
    measuring.targetLayer = targetLayer;
    measuring.layerMode   = layerMode;
    return measuring;
}

void UiLayoutContext::setTargetLayer(UiTargetLayer target) {
    switch (layerMode) {
        case UiLayerMode::AllLayers:    targetLayer = target; break;
        case UiLayerMode::AboveSurface: targetLayer = std::max(target, UiTargetLayer::MainSurface); break;
        case UiLayerMode::SurfaceOnly:  targetLayer = UiTargetLayer::MainSurface; break;
    }
}

SDL_Point UiLayoutContext::viewToScreen(SDL_Point point) const {
    return SDL_Point{point.x + origin.x, point.y + origin.y};
}

SDL_Point UiLayoutContext::screenToView(SDL_Point point) const {
    return SDL_Point{point.x - origin.x, point.y - origin.y};
}

SDL_Rect UiLayoutContext::getScreenRect() const {
    return SDL_Rect{origin.x, origin.y, size.w, size.h};
}

void UiLayoutContext::collectViewIds(std::vector<int>& viewIds) const {
    if (view) viewIds.push_back(view->getId());
    for (const UiLayoutContext& child : children) child.collectViewIds(viewIds);
}
