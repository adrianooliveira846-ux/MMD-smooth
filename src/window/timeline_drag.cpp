#include "timeline_selection.hpp"
#include "mikudancestudio/mmd_app.hpp"
#include "mikudancestudio/model.hpp"
#include "mikudancestudio/ported_funcs.hpp"
#include "mikudancestudio/timeline_selection_grid.hpp"
#include "../model/bone_edit_history.hpp"
#include "../model/smooth_hooks.h"

#include <algorithm>
#include <iterator>

namespace mikudancestudio {
namespace {
using Band = TimelineSelectionBand;

void ClickKey(MMDApp& app, std::uint8_t& selected) {
    if (app.ShiftModifierActive()) {
        selected = !selected;
    } else if (selected) {
        app.DraggingTimelineKeys() = 1;
    } else {
        if (app.CameraMode())
            ClearGlobalTimelineKeySelection(app);
        else
            ClearModelTimelineKeySelection(app);
        selected = 1;
    }
}

std::uint8_t* AccessorySelection(MMDApp& app, std::size_t cell, int row) {
    const int index = app.state.rowHitAcc[cell];
    const int slot = app.state.jointLineMap[row];
    if (index < 0 || slot < 0 || slot >= mdl::kAccessorySlotCount)
        return nullptr;
    auto* keys = app.AccessoryKeys(slot);
    return keys ? &keys[index].selected : nullptr;
}

std::uint8_t* GlobalSelection(MMDApp& app, int column, int row) {
    const auto selected = [column](const auto& hits, auto* keys) -> std::uint8_t* {
        const int index = hits[column];
        return index < 0 || !keys ? nullptr : &keys[index].selected;
    };
    switch (row) {
    case 0:
        return selected(app.state.rowHitBand0, app.CameraKeys());
    case 1:
        return selected(app.state.rowHitBand1, app.LightKeys());
    case 2:
        return selected(app.state.rowHitBand2, app.ShadowKeys());
    case 3:
        return selected(app.state.rowHitBand3, app.GravityKeys());
    default:
        return AccessorySelection(app, TimelineCell(column, row - kTimelineFixedTracks),
                                  row - kTimelineFixedTracks);
    }
}

void ClickModelCell(MMDApp& app, mdl::ModelRecord& model, int column, int row) {
    const auto cell = TimelineCell(column, row);
    const int display = app.state.rowHitIk[cell];
    const int morph = app.state.rowHitMorph[cell];
    const int bone = app.state.rowHitBone[cell];
    const auto click = [&](auto* keys, int hit, bool grouped) {
        if (hit > 0 || hit == kTimelineRootHit)
            ClickKey(app, keys[hit == kTimelineRootHit ? 0 : hit].allocated);
        else if (grouped && (hit == kTimelineSelectedGroup || hit == kTimelineUnselectedGroup))
            StageModelTimelineRangeCell(app, hit, column, row, app.ShiftModifierActive());
    };
    click(model.displayKeys, display, false);
    click(model.morphKeys, morph, true);
    click(model.boneKeys, bone, true);

    // Clicking a bone's diamond also picks that bone, so the graph shows it.
    if (bone > 0 || bone == kTimelineRootHit) {
        const int slot = bone == kTimelineRootHit ? 0 : bone;
        int index = slot;
        for (int n = 0; index >= static_cast<int>(model.boneCount) && n < 100000; ++n)
            index = static_cast<int>(model.boneKeys[index].previous);
        if (model.boneKeys[slot].allocated && index < static_cast<int>(model.boneCount)) {
            if (!(model.boneSelection[index] & 1)) {
                if (!app.ShiftModifierActive())
                    std::fill_n(model.boneSelection, model.boneCount, static_cast<unsigned char>(0));
                model.boneSelection[index] = 1;
            }
            model.selectedBone = index;
            RebuildTimelineTrackPanel(&app);
            InvalidateSelectionReadouts(&app);
        }
    }
    if (!display && !morph && !bone && !app.ShiftModifierActive())
        ClearModelTimelineKeySelection(app);
}

// The frame shown in the first column, worked out from any single key in view.
// Returns -1 if no key is in view.
int FirstShownFrame(MMDApp& app, mdl::ModelRecord& model) {
    for (int column = 0; column < kTimelineHitGridStride; ++column) {
        for (int row = 0; row < kTimelineHitGridStride; ++row) {
            const auto cell = TimelineCell(column, row);
            const auto first = [column](const auto* keys, int hit) {
                if (hit == kTimelineRootHit)
                    return static_cast<int>(keys[0].frame) - column;
                return hit > 0 ? static_cast<int>(keys[hit].frame) - column : -1;
            };
            int found = first(model.displayKeys, app.state.rowHitIk[cell]);
            if (found < 0)
                found = first(model.morphKeys, app.state.rowHitMorph[cell]);
            if (found < 0)
                found = first(model.boneKeys, app.state.rowHitBone[cell]);
            if (found >= 0)
                return found;
        }
    }
    return -1;
}

// Selection bounds use the midpoint of each cell. At an exact midpoint the
// lower edge includes the preceding cell and the upper edge stays exclusive.
struct CellRange {
    int first;
    int last;
};

CellRange SelectionBounds(int lo, int hi, int origin, int pitch) {
    const int half = pitch / 2;
    lo -= origin - half;
    hi -= origin - half;
    const int first = lo / pitch - (lo % pitch <= half);
    const int last = hi / pitch + (hi % pitch > half);
    return {std::max(0, first), std::min(kTimelineHitGridStride, last)};
}

void SelectGlobalBox(MMDApp& app, CellRange columns, int top, int bottom) {
    if (!app.ShiftModifierActive()) {
        // A shrinking box clears only the keys represented in the hit maps.
        for (int column = 0; column < kTimelineHitGridStride; ++column)
            for (int row = 0; row < kTimelineFixedTracks; ++row)
                if (auto* selected = GlobalSelection(app, column, row))
                    *selected = 0;
        VisitTimelineSelectionCells(0, kTimelineHitGridStride, 0, kTimelineHitGridStride,
                                    [&](std::size_t cell, int row) {
                                        if (auto* selected = AccessorySelection(app, cell, row))
                                            *selected = 0;
                                    });
    }

    const auto mark = static_cast<std::uint8_t>(!app.CtrlModifierActive());
    // The boundary between two fixed tracks belongs to both during box selection.
    for (int row = 0; row < kTimelineFixedTracks; ++row) {
        const int y = kTimelineFirstTrackY + row * kTimelineTrackRowHeight;
        if (bottom < y || top > y + kTimelineTrackRowHeight)
            continue;
        for (int column = columns.first; column < columns.last; ++column)
            if (auto* selected = GlobalSelection(app, column, row))
                *selected = mark;
    }
    const auto rows =
        SelectionBounds(top, bottom, kTimelineFirstAccessoryY, kTimelineTrackRowHeight);
    VisitTimelineSelectionCells(columns.first, columns.last, rows.first, rows.last,
                                [&](std::size_t cell, int row) {
                                    if (auto* selected = AccessorySelection(app, cell, row))
                                        *selected = mark;
                                });
}

void SelectModelBox(MMDApp& app, mdl::ModelRecord& model, CellRange columns, CellRange rows) {
    if (!app.ShiftModifierActive()) {
        // MMD resets the display and bone roots explicitly, leaving the morph root alone.
        model.displayKeys[0].allocated = 0;
        model.boneKeys[0].allocated = 0;
        for (std::size_t cell = 0; cell < std::size(app.state.rowHitBone); ++cell) {
            if (const int hit = app.state.rowHitIk[cell]; hit > 0)
                model.displayKeys[hit].allocated = 0;
            if (const int hit = app.state.rowHitMorph[cell]; hit > 0)
                model.morphKeys[hit].allocated = 0;
            if (const int hit = app.state.rowHitBone[cell]; hit > 0)
                model.boneKeys[hit].allocated = 0;
        }
    }
    const auto mark = static_cast<std::uint8_t>(!app.CtrlModifierActive());
    const auto select = [mark](auto* keys, int hit) {
        if (hit > 0 || hit == kTimelineRootHit)
            keys[hit == kTimelineRootHit ? 0 : hit].allocated = mark;
    };
    VisitTimelineSelectionCells(columns.first, columns.last, rows.first, rows.last,
                                [&](std::size_t cell, int) {
                                    select(model.displayKeys, app.state.rowHitIk[cell]);
                                    select(model.morphKeys, app.state.rowHitMorph[cell]);
                                    select(model.boneKeys, app.state.rowHitBone[cell]);
                                });

    // Collapsed rows represent multiple keys. PanelPaint visits their members.
    app.TimelineRangeFirstColumn() = columns.first;
    app.TimelineRangeLastColumn() = columns.last;
    app.TimelineRangeFirstRow() = rows.first;
    app.TimelineRangeLastRow() = rows.last;
}

void UpdateSelectionBox(MMDApp& app) {
    const int x = app.SelectionBoxAnchorX() + kTimelinePanelLeft;
    const int y = app.SelectionBoxAnchorY() + kTimelinePanelTop;
    const int top = std::min(y, app.MouseY());
    const int bottom = std::max(y, app.MouseY());
    auto columns = SelectionBounds(std::min(x, app.MouseX()), std::max(x, app.MouseX()),
                                   kTimelineFirstFrameX, kTimelineFrameColumnWidth);
    columns.last = std::min(columns.last, app.SidebarWidth() - 22);
    if (app.CameraMode())
        SelectGlobalBox(app, columns, top, bottom);
    else if (auto* model = app.SelectedModel())
        SelectModelBox(app, *model, columns,
                       SelectionBounds(top, bottom, kTimelineFirstTrackY, kTimelineTrackRowHeight));
    else
        return;
    PanelPaint(&app);
    app.ClearTimelineRange();
}

template <class Key>
void MoveKey(Key* keys, int index, int originalFrame, int delta, std::uint32_t& lastFrame) {
    auto& key = keys[index];
    const int target = static_cast<int>(static_cast<std::uint32_t>(originalFrame) + delta);
    if (delta == 0) {
        key.frame = originalFrame;
    } else if (delta < 0) {
        const int first = static_cast<int>(keys[key.previous].frame + 1);
        if (target <= first)
            key.frame = first;
        else if (target > 0)
            key.frame = target;
    } else {
        key.frame =
            key.next ? std::min(target, static_cast<int>(keys[key.next].frame - 1)) : target;
        lastFrame = std::max(lastFrame, key.frame);
    }
}

void MoveSelectedKeys(MMDApp& app) {
    const int delta =
        (app.MouseX() - app.SelectionBoxAnchorX() - kTimelinePanelLeft) / kTimelineFrameColumnWidth;
    app.SceneModified() = 1;

    // Move the leading key first so the following key sees its updated neighbour.
    const auto moveBand = [&](Band band, auto move) {
        const auto& records = app.TimelineSelectionRecords(band);
        if (delta > 0)
            std::for_each(records.rbegin(), records.rend(), move);
        else
            std::for_each(records.begin(), records.end(), move);
    };
    const auto moveTrack = [&](Band band, auto* keys, int roots, std::uint32_t& lastFrame) {
        moveBand(band, [&](const TimelineSelectionRecord& record) {
            if (record.keyIndex < roots)
                return;
            MoveKey(keys, record.keyIndex, record.originalFrame, delta, lastFrame);
            if (delta > 0)
                app.LastRegisteredFrame() = std::max(app.LastRegisteredFrame(), lastFrame);
        });
    };
    if (app.CameraMode()) {
        auto& last = app.LastRegisteredFrame();
        moveTrack(Band::Camera, app.CameraKeys(), 1, last);
        moveTrack(Band::Light, app.LightKeys(), 1, last);
        moveTrack(Band::SelfShadow, app.ShadowKeys(), 1, last);
        moveTrack(Band::Gravity, app.GravityKeys(), 1, last);
        moveBand(Band::Accessory, [&](const TimelineSelectionRecord& record) {
            if (record.accessoryKeyIndex > 0)
                MoveKey(app.AccessoryKeys(record.accessorySlot), record.accessoryKeyIndex,
                        record.originalFrame, delta, last);
        });
        PanelPaint(&app);
        RefreshGlobalTracks(&app);
    } else if (auto* model = app.SelectedModel()) {
        moveTrack(Band::ModelDisplay, model->displayKeys, 1, model->maxFrame);
        moveTrack(Band::ModelMorph, model->morphKeys, model->morphCount, model->maxFrame);
        moveTrack(Band::ModelBone, model->boneKeys, model->boneCount, model->maxFrame);
        PanelPaint(&app);
        SeekModelFrame(*model, app.CurrentFrame(), app.PlaybackPhysicsMode());
    }
}
// The timeline's horizontal scroll bar.
BOOL CALLBACK FindTimelineBar(HWND child, LPARAM result) {
    char name[16] = {};
    GetClassNameA(child, name, sizeof(name));
    if (lstrcmpiA(name, "ScrollBar") != 0 || !IsWindowVisible(child) ||
        (GetWindowLongA(child, GWL_STYLE) & SBS_VERT))
        return TRUE;
    RECT r{};
    GetWindowRect(child, &r);
    MapWindowPoints(nullptr, GetParent(child), reinterpret_cast<POINT*>(&r), 2);
    if (r.left > kTimelineFirstFrameX + 100 || r.top < kTimelineFirstTrackY + 100)
        return TRUE;
    *reinterpret_cast<HWND*>(result) = child;
    return FALSE;
}

// The first shown frame, from a key in view or else from the scroll bar.
int RulerFirstFrame(MMDApp& app, HWND main) {
    static int offset = 0;  // first frame minus scroll position
    HWND bar = nullptr;
    EnumChildWindows(main, FindTimelineBar, reinterpret_cast<LPARAM>(&bar));
    const int position = bar ? GetScrollPos(bar, SB_CTL) : 0;
    auto* model = app.CameraMode() ? nullptr : app.SelectedModel();
    const int found = model ? FirstShownFrame(app, *model) : -1;
    if (found >= 0) {
        offset = found - position;
        return found;
    }
    return bar ? std::max<int>(0, position + offset) : -1;
}
} // namespace

// Click or drag the frame numbers to change frame. Called by a timer.
void SmoothRuler(MMDApp& app) {
    static bool wasDown = false, dragging = false;
    static int first = 0;
    const bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool pressed = down && !wasDown;
    wasDown = down;
    const HWND main = static_cast<HWND>(app.Hwnd());
    if (!down || app.PlaybackActive() || GetForegroundWindow() != main) {
        dragging = false;
        return;
    }
    POINT screen{};
    GetCursorPos(&screen);
    POINT p = screen;
    ScreenToClient(main, &p);
    const int columns =
        std::min<int>(kTimelineHitGridStride, app.SidebarWidth() - 22);
    if (pressed) {
        const HWND under = WindowFromPoint(screen);
        if ((under != main && !IsChild(main, under)) || p.y >= kTimelineFirstTrackY ||
            p.y < kTimelineFirstTrackY - 20 || p.x < kTimelineFirstFrameX ||
            p.x >= kTimelineFirstFrameX + columns * kTimelineFrameColumnWidth)
            return;
        HWND bar = nullptr;  // the numbers end where the scroll bar below ends
        EnumChildWindows(main, FindTimelineBar, reinterpret_cast<LPARAM>(&bar));
        if (bar) {
            RECT r{};
            GetWindowRect(bar, &r);
            if (screen.x > r.right)
                return;
        }
        first = RulerFirstFrame(app, main);
        dragging = first >= 0;
    }
    if (!dragging)
        return;
    const int column = std::max<int>(0, (p.x - kTimelineFirstFrameX) / kTimelineFrameColumnWidth);
    const int frame = first + std::min<int>(column, columns - 1);
    if (frame != static_cast<int>(app.CurrentFrame())) {
        JumpToFrame(app, frame);
        app.MessageSeen() = 1;
    }
}

void BeginTimelineDrag(MMDApp& app) {
    // The frame numbers belong to SmoothRuler: no box from there.
    if (app.PlaybackActive() || app.MouseY() < kTimelineFirstTrackY)
        return;
    const int column = (app.MouseX() - kTimelineFirstFrameX) / kTimelineFrameColumnWidth;
    const int row = (app.MouseY() - kTimelineFirstTrackY) / kTimelineTrackRowHeight;
    if (column < 0 || column >= kTimelineHitGridStride || row < 0 ||
        row >= kTimelineHitGridStride + (app.CameraMode() ? kTimelineFixedTracks : 0))
        return;

    app.DraggingTimelineKeys() = 0;
    int clickedFrame = -1;
    if (app.CameraMode()) {
        if (auto* selected = GlobalSelection(app, column, row))
            ClickKey(app, *selected);
        else if (!app.ShiftModifierActive())
            ClearGlobalTimelineKeySelection(app);
    } else if (auto* model = app.SelectedModel()) {
        const auto cell = TimelineCell(column, row);
        const bool diamond = app.state.rowHitIk[cell] || app.state.rowHitMorph[cell] ||
                             app.state.rowHitBone[cell];
        const int first = FirstShownFrame(app, *model);
        const int frame = first < 0 ? -1 : first + column;
        if (diamond)
            clickedFrame = frame;
        ClickModelCell(app, *model, column, row);
    } else {
        return;
    }

    app.TimelineDragActive() = 1;
    app.SelectionBoxAnchorX() = app.MouseX() - kTimelinePanelLeft;
    app.SelectionBoxAnchorY() = app.MouseY() - kTimelinePanelTop;
    if (app.DraggingTimelineKeys()) {
        app.ReleaseTimelineSelectionRecords();
        if (app.CameraMode()) {
            CollectGlobalTimelineSelection(app);
        } else {
            auto& model = *app.SelectedModel();
            const mdl::ModelKeySelection selection(model);
            SnapshotBoneKeys(model, app.CurrentFrame(), selection.bones,
                             static_cast<HWND>(app.Hwnd()));
            CollectModelTimelineSelection(app, selection);
        }
    }
    PanelPaint(&app);
    app.ClearTimelineRange();
    SelectionReeval(&app);

    // Go to the diamond's frame, like moving the green line there.
    if (clickedFrame >= 0 && clickedFrame != static_cast<int>(app.CurrentFrame()) &&
        !app.ShiftModifierActive())
        JumpToFrame(app, clickedFrame);
}

void UpdateTimelineDrag(MMDApp& app) {
    if (app.DraggingTimelineKeys())
        MoveSelectedKeys(app);
    else if (app.TimelineDragActive())
        UpdateSelectionBox(app);
}

void EndTimelineDrag(MMDApp& app) {
    if (!app.TimelineDragActive())
        return;
    app.ReleaseTimelineSelectionRecords();
    app.TimelineDragActive() = 0;
    app.DraggingTimelineKeys() = 0;
    PanelPaint(&app);
    SelectionReeval(&app);
}

} // namespace mikudancestudio
