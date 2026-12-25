#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <commctrl.h>

#include <cstring>

#include "mikudancestudio/accessory_layout.hpp"
#include "mikudancestudio/font_names.hpp"
#include "mikudancestudio/mmd_app.hpp"
#include "mikudancestudio/model.hpp"
#include "mikudancestudio/panel_controls.hpp"
#include "mikudancestudio/ported_funcs.hpp"
#include "panel_input.hpp"

namespace mikudancestudio {
namespace {

bool IsControlActive(MMDApp& app, UINT_PTR id) {
    switch (id) {
    case panel::kPlayButton:
        return app.PlaybackActive() & 1;
    case panel::kPerspectiveCheckbox:
        return !app.CameraPerspective();
    case panel::kFollowCameraCheckbox:
        return app.state.followCameraEnabled & 1;
    case panel::kInfoCheckbox:
        return app.FpsOverlayEnabled() & 1;
    case panel::kCoordAxisCheckbox:
        return app.GroundGridEnabled() & 1;
    case panel::kFrameVolumeCheckbox:
        return app.FrameVolumeControlEnabled() & 1;
    case panel::kBoneSelectRadio:
        return app.EditMode() == ViewportEditMode::Bone;
    case panel::kBoxSelectRadio:
        return app.EditMode() == ViewportEditMode::BoneBox;
    case panel::kBoneMoveRadio:
        return app.EditMode() == ViewportEditMode::Move;
    case panel::kBoneRotateRadio:
        return app.EditMode() == ViewportEditMode::Rotate;
    case panel::kEditOffCheckbox:
    case panel::kEditMode1Checkbox:
    case panel::kEditMode2Checkbox:
        return app.SelfShadowMode() == static_cast<int>(id) - panel::kEditOffCheckbox;
    case panel::kSelfShadowCheckbox:
        return IsDlgButtonChecked(app.MainWindow(), panel::kSelfShadowCheckbox) == BST_CHECKED ||
               IsDlgButtonChecked(app.FloatingWindow(), panel::kSelfShadowCheckbox) == BST_CHECKED;
    case panel::kPhysicsCheckbox:
        return IsDlgButtonChecked(app.MainWindow(), panel::kPhysicsCheckbox) == BST_CHECKED;
    case panel::kShadowCheckbox:
    case panel::kAddBlendCheckbox: {
        const auto* model = app.CameraMode() ? nullptr : app.SelectedModel();
        return model &&
               (id == panel::kShadowCheckbox ? model->shadowEnabled : model->additiveBlend);
    }
    case panel::kAccessoryAddBlendCheckbox: {
        const auto* accessory = app.AccessorySlot(app.SelectedAccessorySlot());
        return accessory && accessory->additiveBlend;
    }
    default:
        return false;
    }
}

COLORREF ControlTextColor(MMDApp& app, UINT_PTR id) {
    if (IsControlActive(app, id))
        return RGB(0, 100, 200);
    if (id == panel::kCameraDistanceButton)
        return RGB(0, 0, 0);
    if (app.PlaybackActive())
        return CLR_INVALID;

    switch (id) {
    case panel::kResetPositionXButton:
    case panel::kResetRotationXButton:
        return RGB(150, 0, 0);
    case panel::kResetPositionYButton:
    case panel::kResetRotationYButton:
        return RGB(0, 100, 0);
    case panel::kResetPositionZButton:
    case panel::kResetRotationZButton:
        return RGB(0, 0, 150);
    default:
        return CLR_INVALID;
    }
}

void DrawControlText(MMDApp& app, const NMCUSTOMDRAW& draw, COLORREF color) {
    SetTextColor(draw.hdc, color);
    char text[256]{};
    GetWindowTextA(draw.hdr.hwndFrom, text, sizeof text);
    SetBkMode(draw.hdc, TRANSPARENT);

    LOGFONTA description{};
    description.lfHeight = app.EnglishUI() ? 13 : 12;
    description.lfWeight = FW_BOLD;
    description.lfCharSet = SHIFTJIS_CHARSET;
    strcpy_s(description.lfFaceName, app.EnglishUI() ? "Tahoma" : kMsPGothicSjis);
    const HFONT font = CreateFontIndirectA(&description);
    const auto previous = SelectObject(draw.hdc, font);
    RECT bounds = draw.rc;
    DrawTextA(draw.hdc, text, -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(draw.hdc, previous);
    DeleteObject(font);
}

// Dark push buttons with simple icons (looks only, no behaviour change).
void DrawIcon(HDC dc, const char* t, int x, int y, COLORREF c) {
    HPEN pen = CreatePen(PS_SOLID, 1, c);
    HBRUSH fill = CreateSolidBrush(c);
    HGDIOBJ oldPen = SelectObject(dc, pen), oldBrush = SelectObject(dc, fill);
    auto tri = [&](int px, int dir) { // triangle centred at x+px, pointing dir
        POINT p[3] = {{x + px - 3 * dir, y - 5}, {x + px + 3 * dir, y}, {x + px - 3 * dir, y + 5}};
        Polygon(dc, p, 3);
    };
    auto box = [&](int l, int u, int r, int d) { Rectangle(dc, x + l, y + u, x + r, y + d); };
    auto hollow = [&](int l, int u, int r, int d) {
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        box(l, u, r, d);
        SelectObject(dc, fill);
    };
    if (!strcmp(t, "|<")) { box(-5, -5, -3, 6); tri(2, -1); }
    else if (!strcmp(t, ">|")) { box(4, -5, 6, 6); tri(-1, 1); }
    else if (!strcmp(t, ".<")) { tri(-1, -1); box(4, 2, 7, 5); }
    else if (!strcmp(t, ">.")) { tri(1, 1); box(-6, 2, -3, 5); }
    else if (!strcmp(t, "<")) tri(0, -1);
    else if (!strcmp(t, ">") || !_stricmp(t, "play")) tri(0, 1);
    else if (!_stricmp(t, "stop")) box(-4, -4, 5, 5);
    else if (!_stricmp(t, "undo") || !_stricmp(t, "redo")) {
        const int d = _stricmp(t, "undo") ? -1 : 1;
        POINT line[4] = {{x - 3 * d, y - 2}, {x + 5 * d, y - 2}, {x + 5 * d, y + 4}, {x - 2 * d, y + 4}};
        Polyline(dc, line, 4);
        tri(-5 * d, -d);
    } else if (!_stricmp(t, "copy")) { hollow(-6, -6, 3, 4); hollow(-2, -2, 7, 8); }
    else if (!_stricmp(t, "paste")) { hollow(-5, -5, 6, 8); box(-2, -7, 3, -3); }
    else if (!_stricmp(t, "delete")) { hollow(-4, -3, 5, 8); box(-6, -5, 7, -3); box(-2, -7, 3, -5); }
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(fill);
}

bool DrawDarkButton(MMDApp& app, const NMCUSTOMDRAW& draw, UINT_PTR id) {
    const HWND button = draw.hdr.hwndFrom;
    char name[16]{};
    GetClassNameA(button, name, sizeof name);
    const LONG style = GetWindowLongA(button, GWL_STYLE);
    const LONG type = style & BS_TYPEMASK;
    if (_stricmp(name, "Button") ||
        !(type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON || (style & BS_PUSHLIKE)))
        return false; // tick boxes, group boxes, sliders stay as they are

    const bool active = IsControlActive(app, id);
    const bool off = (draw.uItemState & CDIS_DISABLED) != 0;
    const bool down = (draw.uItemState & CDIS_SELECTED) != 0;
    const bool hot = (draw.uItemState & CDIS_HOT) != 0;

    COLORREF text = off ? RGB(105, 112, 130) : RGB(225, 230, 240);
    if (active) text = RGB(90, 220, 210);
    else if (!off && (id == panel::kResetPositionXButton || id == panel::kResetRotationXButton))
        text = RGB(255, 110, 110);
    else if (!off && (id == panel::kResetPositionYButton || id == panel::kResetRotationYButton))
        text = RGB(120, 220, 110);
    else if (!off && (id == panel::kResetPositionZButton || id == panel::kResetRotationZButton))
        text = RGB(120, 160, 255);

    HBRUSH back = CreateSolidBrush(down ? RGB(28, 32, 44) : hot ? RGB(66, 74, 96) : RGB(46, 52, 70));
    HBRUSH edge = CreateSolidBrush(active ? RGB(57, 197, 187) : RGB(82, 92, 118));
    FillRect(draw.hdc, &draw.rc, back);
    FrameRect(draw.hdc, &draw.rc, edge);
    DeleteObject(back);
    DeleteObject(edge);

    char caption[256]{};
    GetWindowTextA(button, caption, sizeof caption);
    static const char* const icons[] = {"|<", ">|", ".<", ">.", "<", ">", "play", "stop",
                                        "undo", "redo", "copy", "paste", "delete"};
    for (const char* icon : icons) {
        if (!_stricmp(caption, icon)) {
            DrawIcon(draw.hdc, caption, (draw.rc.left + draw.rc.right) / 2,
                     (draw.rc.top + draw.rc.bottom) / 2, text);
            return true;
        }
    }
    DrawControlText(app, draw, text);
    return true;
}

} // namespace

HBRUSH ControlBackgroundBrush(HWND control) {
    if (!control)
        return nullptr;
    const int id = GetDlgCtrlID(control);
    const auto* binding = panel::FindSlider(id);
    if (!binding || binding->slider != id || GetDlgItem(g_Block->MainWindow(), id) != control)
        return nullptr;
    return g_Block->UiBrush(binding->brush);
}

LRESULT HandleNotify(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    const auto* header = reinterpret_cast<const NMHDR*>(lParam);
    if (header && header->code == NM_CUSTOMDRAW) {
        const auto& draw = *reinterpret_cast<const NMCUSTOMDRAW*>(lParam);
        if (draw.dwDrawStage == CDDS_PREPAINT) {
            if (DrawDarkButton(*g_Block, draw, header->idFrom))
                return CDRF_SKIPDEFAULT;
            const COLORREF color = ControlTextColor(*g_Block, header->idFrom);
            if (color != CLR_INVALID) {
                DrawControlText(*g_Block, draw, color);
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    return DefWindowProcA(hwnd, message, wParam, lParam);
}

} // namespace mikudancestudio
