#pragma once

#include <cstdint>

#include "mikudancestudio/mmd_app.hpp"

namespace mikudancestudio {

// Horizontal-collapse state shared by the bottom-panel background and its
// GDI labels. The original advances the offset only for collapsed panels.
// Right dock (one window): bone or camera panel on top, model panel below.
constexpr int kBoneDockWidth = 200;

inline int BoneDockWidth(const MMDApp* app) {
    const bool docked = app->state.floatingWindow == nullptr && app->state.fullscreenMode == 0;
    return docked ? kBoneDockWidth : 0;
}

// Add these to a control's old bottom-strip position to get its place in the dock.
// Bone/camera box: old corner (359+2, bottom-157), now at y 27.
inline int BoneDockDx(const MMDApp* app, int clientRight) {
    return BoneDockWidth(app) != 0 ? clientRight - kBoneDockWidth - 359 : 0;
}
inline int BoneDockDy(const MMDApp* app, int clientBottom) {
    return BoneDockWidth(app) != 0 ? 184 - clientBottom : 0;
}
// Model box: old corner (218, bottom-157), now centred at y 185.
inline int ModelDockDx(const MMDApp* app, int clientRight) {
    return BoneDockWidth(app) != 0 ? clientRight - 388 : 0;
}
inline int ModelDockDy(const MMDApp* app, int clientBottom) {
    return BoneDockWidth(app) != 0 ? 342 - clientBottom : 0;
}

struct BottomPanelLayout {
    int leading;
    int afterLightOrFace;
    int afterSelfShadow;
    int accessory;
    int final;
};

inline BottomPanelLayout ComputeBottomPanelLayout(const MMDApp* app) {
    const bool camera = app->CameraMode() != 0;
    const bool cameraExpanded = app->PanelExpanded(UiPanel::Camera) != 0;
    const bool lightExpanded = app->PanelExpanded(UiPanel::Light) != 0;
    const bool accessoryExpanded = app->PanelExpanded(UiPanel::Accessory) != 0;
    const bool boneExpanded = app->PanelExpanded(UiPanel::Bone) != 0;
    const bool facialExpanded = app->PanelExpanded(UiPanel::Morph) != 0;
    const bool shadowExpanded = app->PanelExpanded(UiPanel::SelfShadow) != 0;

    BottomPanelLayout result{};
    if (camera)
        result.leading = cameraExpanded ? -18 : 117;
    else
        result.leading = boneExpanded ? 35 : 214;
    // Docked: the remaining bottom panels start right after the curve panel.
    if (BoneDockWidth(app) != 0)
        result.leading = camera ? 281 : 378;

    result.afterLightOrFace = result.leading;
    if (camera) {
        if (!lightExpanded)
            result.afterLightOrFace += 162;
    } else if (!facialExpanded) {
        result.afterLightOrFace += 251;
    }

    result.afterSelfShadow = result.afterLightOrFace;
    if (camera && !shadowExpanded)
        result.afterSelfShadow += 159;

    result.accessory = camera ? result.afterSelfShadow - 180 : result.afterSelfShadow;
    result.final = result.accessory;
    if (camera && !accessoryExpanded)
        result.final += 178;
    if (!camera)
        result.final += 13;
    return result;
}

} // namespace mikudancestudio
