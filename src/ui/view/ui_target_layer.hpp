#ifndef __UI_VIEW_UI_TARGET_LAYER_HPP__
#define __UI_VIEW_UI_TARGET_LAYER_HPP__

#include <cstdint>

/** The target that the compositor composes an entry on, from the bottom of the display to the top. */
enum class UiTargetLayer {
    BackgroundLayer,
    SelectionLayer,
    MainSurface,
    StatusLayer,
    AnimationLayer,
    ToastLayer,
};

constexpr int kUiTargetLayerCount = 6;

/** The targets that a layout can use. An entry for a target outside the set goes on the regular surface. */
enum class UiLayerMode : uint8_t {
    /** Each target. A full-screen page alone. */
    AllLayers,
    /** The regular surface and the layers above it. A dialog over a page. */
    AboveSurface,
    /** The regular surface only. The snapshot of the page under a dialog. */
    SurfaceOnly,
};

#endif
