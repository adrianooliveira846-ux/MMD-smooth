# Upgrades the graph editor, then rebuilds. Run after keys.ps1 and keys2.ps1.
# Keep the "src" folder next to this script.
$ErrorActionPreference = 'Stop'
$root = 'D:\MikuSmooth'; $src = "$root\source"; $env:CONAN_HOME = "$root\conan"

function Stop-Here($text) { Write-Host "`nSTOPPED: $text" -ForegroundColor Red; exit 1 }
function Find-Tool($name) {
    # Looks in D:\Tools, skipping the DeepSeek project's conan-home
    $hit = Get-ChildItem 'D:\Tools' -Directory | Where-Object Name -ne 'conan-home' |
        ForEach-Object { Get-ChildItem $_.FullName -Recurse -Filter $name -ErrorAction SilentlyContinue } |
        Select-Object -First 1
    if ($hit) { return $hit.FullName }
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    Stop-Here "$name was not found."
}
$git = Find-Tool 'git.exe'; $cmake = Find-Tool 'cmake.exe'

if (Get-Process MikuDanceStudio -ErrorAction SilentlyContinue) { Stop-Here 'Close MikuDanceStudio first.' }
if ((& $git -C $src branch --show-current) -ne 'smooth') { Stop-Here "$src is not on branch smooth." }

$patch = @'
diff --git a/src/app/pump_navigation.cpp b/src/app/pump_navigation.cpp
index ae68637..867bf6f 100644
--- a/src/app/pump_navigation.cpp
+++ b/src/app/pump_navigation.cpp
@@ -145,6 +145,10 @@ bool ViewportInputEnabled(const MMDApp& app) {
 }
 
 bool KeyboardInputContext::HasFocus(const MMDApp& app) const {
+    // Keys typed in the graph editor belong to the graph editor only.
+    char name[16] = {};
+    if (focus && GetClassNameA(focus, name, sizeof(name)) && lstrcmpA(name, "SmoothGraph") == 0)
+        return false;
     return focus == app.state.hwnd || ViewportInputEnabled(app);
 }
 
diff --git a/src/model/model_keyframe.cpp b/src/model/model_keyframe.cpp
index 07454a4..88a00a1 100644
--- a/src/model/model_keyframe.cpp
+++ b/src/model/model_keyframe.cpp
@@ -4,6 +4,7 @@
 
 #include <cmath>
 #include <cstdint>
+#include <cstdlib>
 #include <cstring>
 
 #include "mikudancestudio/ported_funcs.hpp"
@@ -26,6 +27,9 @@
 #include "mikudancestudio/mmd_app.hpp"
 #include "mikudancestudio/ported_funcs.hpp"
 #include "smooth_math.h"
+#include "smooth_hooks.h"
+#include "bone_edit_history.hpp"
+#include "../window/edit_history.hpp"
 
 namespace mikudancestudio {
 namespace timeline {
@@ -113,466 +117,7 @@ void CapturePhysicsPose(mdl::BoneRecord& bone, std::uint32_t frame) {
 
 } // namespace
 
-// Graph editor and per-bone Smooth switch. Included inside namespace timeline.
-static std::set<std::string> g_smoothBones;
-static std::map<std::string, Handle> g_handles;  // "model<tab>bone<tab>frame"
-static std::unordered_map<const void*, bool> g_enabled;
-static HWND g_wnd = nullptr;
-static std::string FixedName(const char* s, size_t max) {
-    size_t n = 0;
-    while (n < max && s[n]) ++n;
-    return std::string(s, n);
-}
-static std::string BoneId(const mdl::ModelRecord& m, int bone) {
-    return FixedName(m.name, sizeof(m.name)) + "\t" +
-           FixedName(m.boneTable[bone].name, sizeof(m.boneTable[bone].name));
-}
-static std::string FilePath(const char* name) {
-    char path[MAX_PATH] = {};
-    GetModuleFileNameA(nullptr, path, MAX_PATH);
-    const std::string s(path);
-    return s.substr(0, s.find_last_of('\\') + 1) + name;
-}
-static void Load() {
-    std::ifstream in(FilePath("smooth_bones.txt").c_str(), std::ios::binary);
-    for (std::string line; std::getline(in, line);)
-        if (!line.empty()) g_smoothBones.insert(line);
-    std::ifstream curves(FilePath("smooth_curves.txt").c_str(), std::ios::binary);
-    for (std::string line; std::getline(curves, line);) {
-        const auto bar = line.rfind('|');
-        if (bar == std::string::npos) continue;
-        std::istringstream v(line.substr(bar + 1));
-        Handle h;
-        for (float* a : {h.l, h.r, h.a, h.b})
-            for (int i = 0; i < 6; ++i) v >> a[i];
-        if (v) g_handles[line.substr(0, bar)] = h;
-    }
-}
-static void Save() {
-    std::ofstream out(FilePath("smooth_bones.txt").c_str(), std::ios::binary);
-    for (const auto& b : g_smoothBones) out << b << '\n';
-    std::ofstream curves(FilePath("smooth_curves.txt").c_str(), std::ios::binary);
-    curves.precision(9);
-    for (const auto& e : g_handles) {
-        curves << e.first << '|';
-        for (const float* a : {e.second.l, e.second.r, e.second.a, e.second.b})
-            for (int i = 0; i < 6; ++i) curves << a[i] << ' ';
-        curves << '\n';
-    }
-}
-// All keys of a bone, in order, with continuous angles and the hand-set handles
-static std::vector<Key> Keys(const mdl::ModelRecord& m, int bone, std::vector<std::uint32_t>* indices) {
-    std::vector<Key> out;
-    const std::string id = g_handles.empty() ? std::string() : BoneId(m, bone);
-    std::uint32_t i = static_cast<std::uint32_t>(bone);
-    for (int n = 0; n < 100000; ++n) {
-        const auto& b = m.boneKeys[i];
-        Key k = {static_cast<double>(b.frame), {b.position[0], b.position[1], b.position[2], 0, 0, 0}, Handle()};
-        ToEuler(b.rotation, k.v + 3);
-        if (!out.empty()) Continue(out.back().v + 3, k.v + 3);
-        if (!g_handles.empty()) {
-            const auto found = g_handles.find(id + "\t" + std::to_string(b.frame));
-            if (found != g_handles.end()) k.h = found->second;
-        }
-        out.push_back(k);
-        if (indices) indices->push_back(i);
-        if (!b.next || m.boneKeys[b.next].frame <= b.frame) break;
-        i = b.next;
-    }
-    return out;
-}
-
-// ---- window ----
-static const COLORREF kColors[6] = {RGB(255, 100, 100), RGB(140, 220, 80), RGB(90, 150, 255),
-                                    RGB(255, 100, 100), RGB(140, 220, 80), RGB(90, 150, 255)};
-static const wchar_t* kNames[6] = {L"Pos X", L"Pos Y", L"Pos Z", L"Rot X", L"Rot Y", L"Rot Z"};
-struct Button { RECT r; int id; };  // 0-5 channel, 6 smooth, 7 auto, 8 flat, 9 sharp
-static std::vector<Button> g_buttons;
-static std::vector<Key> g_keys;
-static std::string g_bone;
-static bool g_on = false;
-static int g_channel = 5, g_sel = 1, g_drag = 0, g_frame = -1;
-static double g_x0 = 0, g_x1 = 30, g_y0 = -1, g_y1 = 1;  // visible frames and values
-static RECT g_plot = {};
-static unsigned long long g_signature = 0;
-static HDC g_dc = nullptr;
-static HBITMAP g_bmp = nullptr;
-
-static mdl::ModelRecord* CurrentModel() {
-    if (!g_Block) return nullptr;
-    auto* m = g_Block->SelectedModel();
-    if (!m || m->selectedBone < 0 || m->selectedBone >= static_cast<int>(m->boneCount)) return nullptr;
-    return m;
-}
-static int PX(double f) { return g_plot.left + int((f - g_x0) / (g_x1 - g_x0) * (g_plot.right - g_plot.left)); }
-static int PY(double v) {
-    const double y = g_plot.bottom - (v - g_y0) / (g_y1 - g_y0) * (g_plot.bottom - g_plot.top);
-    return int(y < -4000 ? -4000 : (y > 4000 ? 4000 : y));
-}
-static void Line(HDC dc, int x0, int y0, int x1, int y1, COLORREF c, int width = 1) {
-    HPEN pen = CreatePen(PS_SOLID, width, c);
-    HGDIOBJ old = SelectObject(dc, pen);
-    MoveToEx(dc, x0, y0, nullptr);
-    LineTo(dc, x1, y1);
-    SelectObject(dc, old);
-    DeleteObject(pen);
-}
-static void Shape(HDC dc, int x, int y, int size, COLORREF c, bool diamond) {
-    HBRUSH brush = CreateSolidBrush(c);
-    HGDIOBJ oldBrush = SelectObject(dc, brush);
-    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
-    if (diamond) {
-        const POINT p[4] = {{x, y - size}, {x + size, y}, {x, y + size}, {x - size, y}};
-        Polygon(dc, p, 4);
-    } else {
-        Ellipse(dc, x - size, y - size, x + size + 1, y + size + 1);
-    }
-    SelectObject(dc, oldPen);
-    SelectObject(dc, oldBrush);
-    DeleteObject(brush);
-}
-static int AddButton(HDC dc, int x, int y, int id, const wchar_t* text, bool active, COLORREF tag) {
-    SIZE size = {};
-    GetTextExtentPoint32W(dc, text, int(wcslen(text)), &size);
-    const RECT r = {x, y, x + size.cx + 16, y + 22};
-    HBRUSH brush = CreateSolidBrush(active ? RGB(71, 114, 179) : RGB(84, 84, 84));
-    FillRect(dc, &r, brush);
-    DeleteObject(brush);
-    if (tag) Line(dc, x + 2, y + 1, x + 2, y + 21, tag, 4);
-    TextOutW(dc, x + 9, y + 3, text, int(wcslen(text)));
-    g_buttons.push_back({r, id});
-    return r.right + 4;
-}
-static void FitValues() {
-    g_y0 = 1e30; g_y1 = -1e30;
-    for (size_t i = 0; i < g_keys.size(); ++i) {
-        for (int side = -1; side <= 1; ++side) {
-            double x = g_keys[i].frame, y = g_keys[i].v[g_channel];
-            if (side) HandlePoint(g_keys, i, g_channel, side, x, y);
-            g_y0 = y < g_y0 ? y : g_y0;
-            g_y1 = y > g_y1 ? y : g_y1;
-        }
-    }
-    double pad = (g_y1 - g_y0) * 0.15;
-    if (pad < (g_channel < 3 ? 0.5 : 10)) pad = g_channel < 3 ? 0.5 : 10;
-    g_y0 -= pad; g_y1 += pad;
-}
-static void Render(HWND h) {
-    RECT r;
-    GetClientRect(h, &r);
-    if (r.right <= 0 || r.bottom <= 0) return;
-    HDC screen = GetDC(h);
-    if (!g_dc) g_dc = CreateCompatibleDC(screen);
-    HBITMAP bmp = CreateCompatibleBitmap(screen, r.right, r.bottom);
-    SelectObject(g_dc, bmp);
-    if (g_bmp) DeleteObject(g_bmp);
-    g_bmp = bmp;
-    ReleaseDC(h, screen);
-    HDC dc = g_dc;
-    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
-    HBRUSH back = CreateSolidBrush(RGB(48, 48, 48));
-    FillRect(dc, &r, back);
-    DeleteObject(back);
-    SetBkMode(dc, TRANSPARENT);
-    SetTextColor(dc, RGB(230, 230, 230));
-    g_buttons.clear();
-    g_plot = {40, 62, r.right - 14, r.bottom - 20};
-    auto* m = CurrentModel();
-    std::vector<std::uint32_t> indices;
-    g_keys.clear();
-    if (!m) { TextOutW(dc, 10, 10, L"Click a bone.", 13); return; }
-    const std::string bone = BoneId(*m, m->selectedBone);
-    g_keys = Keys(*m, m->selectedBone, &indices);
-    const bool newBone = bone != g_bone;
-    g_bone = bone;
-    g_on = g_smoothBones.count(bone) != 0;
-    int x = AddButton(dc, 6, 6, 6, g_on ? L"Smooth is ON" : L"Smooth is OFF", g_on, 0);
-    wchar_t name[32] = {};
-    const std::string raw = FixedName(m->boneTable[m->selectedBone].name, sizeof(m->boneTable[0].name));
-    MultiByteToWideChar(932, 0, raw.c_str(), -1, name, 31);
-    TextOutW(dc, x + 6, 9, name, int(wcslen(name)));
-    x = 6;
-    for (int c = 0; c < 6; ++c) x = AddButton(dc, x, 32, c, kNames[c], c == g_channel, kColors[c]);
-    if (g_keys.size() < 2) { TextOutW(dc, 10, 70, L"This bone needs at least 2 keys.", 32); return; }
-    x = r.right - 190;
-    x = AddButton(dc, x, 6, 7, L"Auto", false, 0);
-    x = AddButton(dc, x, 6, 8, L"Flat", false, 0);
-    AddButton(dc, x, 6, 9, L"Sharp", false, 0);
-    const double first = g_keys.front().frame, last = g_keys.back().frame;
-    if (newBone) { g_x0 = first - 2; g_x1 = last + 2; g_sel = g_keys.size() > 2 ? 1 : 0; }
-    if (g_sel >= int(g_keys.size())) g_sel = int(g_keys.size()) - 1;
-    if (!g_drag) FitValues();
-    if (g_plot.right - g_plot.left < 50 || g_plot.bottom - g_plot.top < 40) return;
-
-    HBRUSH graph = CreateSolidBrush(RGB(31, 31, 31));
-    FillRect(dc, &g_plot, graph);
-    DeleteObject(graph);
-    for (int i = 0; i <= 4; ++i) {
-        const double v = g_y0 + (g_y1 - g_y0) * i / 4;
-        wchar_t t[24];
-        swprintf_s(t, g_channel < 3 ? L"%.1f" : L"%.0f", v);
-        Line(dc, g_plot.left, PY(v), g_plot.right, PY(v), RGB(55, 55, 55));
-        TextOutW(dc, 4, PY(v) - 7, t, int(wcslen(t)));
-    }
-    double step = 1;
-    while ((g_x1 - g_x0) / step > 10) step *= step == 2 ? 2.5 : 2;
-    for (double f = std::ceil(g_x0 / step) * step; f <= g_x1; f += step) {
-        wchar_t t[24];
-        swprintf_s(t, L"%.0f", f);
-        Line(dc, PX(f), g_plot.top, PX(f), g_plot.bottom, RGB(55, 55, 55));
-        TextOutW(dc, PX(f) - 6, g_plot.bottom + 3, t, int(wcslen(t)));
-    }
-    const int saved = SaveDC(dc);
-    IntersectClipRect(dc, g_plot.left, g_plot.top, g_plot.right, g_plot.bottom);
-    const int c = g_channel;
-    size_t seg = 0;
-    int lastY = 0;
-    bool started = false;
-    for (int px = g_plot.left; px <= g_plot.right; ++px) {
-        const double f = g_x0 + (g_x1 - g_x0) * (px - g_plot.left) / (g_plot.right - g_plot.left);
-        if (f < first || f > last) continue;
-        while (seg + 2 < g_keys.size() && f > g_keys[seg + 1].frame) ++seg;
-        double v;
-        if (g_on) {
-            v = Value(g_keys, seg, c, f);
-        } else {  // MMD's own motion
-            const Key &a = g_keys[seg], &b = g_keys[seg + 1];
-            const float t = float((f - a.frame) / (b.frame - a.frame));
-            const int key = int(indices[seg + 1]);
-            if (c < 3) {
-                v = a.v[c] + BoneEase(m, c, key, t) * (b.v[c] - a.v[c]);
-            } else {
-                double e[3];
-                float q[4];
-                InterpolateRotation(q, m->boneKeys[indices[seg]].rotation, m->boneKeys[key].rotation,
-                                    BoneEase(m, 3, key, t), Evaluation::Playback);
-                ToEuler(q, e);
-                Continue(a.v + 3, e);
-                v = e[c - 3];
-            }
-        }
-        const int y = PY(v);
-        if (started) Line(dc, px - 1, lastY, px, y, kColors[c], 2);
-        lastY = y;
-        started = true;
-    }
-    for (size_t i = 0; i < g_keys.size(); ++i) {
-        const int kx = PX(g_keys[i].frame), ky = PY(g_keys[i].v[c]);
-        if (g_on && int(i) == g_sel) {
-            for (int side = -1; side <= 1; side += 2) {
-                if ((side < 0 && i == 0) || (side > 0 && i + 1 == g_keys.size())) continue;
-                double hx, hy;
-                HandlePoint(g_keys, i, c, side, hx, hy);
-                Line(dc, kx, ky, PX(hx), PY(hy), RGB(245, 166, 35), 2);
-                Shape(dc, PX(hx), PY(hy), 6, RGB(245, 166, 35), false);
-            }
-        }
-        Shape(dc, kx, ky, 7, int(i) == g_sel ? RGB(255, 255, 255) : RGB(160, 160, 160), true);
-    }
-    RestoreDC(dc, saved);
-}
-static unsigned long long Signature(HWND h) {
-    unsigned long long s = 1469598103934665603ULL;
-    const auto mix = [&](const void* p, size_t n) {
-        for (size_t i = 0; i < n; ++i) s = (s ^ static_cast<const unsigned char*>(p)[i]) * 1099511628211ULL;
-    };
-    RECT r;
-    GetClientRect(h, &r);
-    mix(&r, sizeof(r));
-    if (auto* m = CurrentModel()) {
-        const int bone = m->selectedBone;
-        mix(&m, sizeof(m));
-        mix(&bone, sizeof(bone));
-        std::uint32_t i = static_cast<std::uint32_t>(bone);
-        for (int n = 0; n < 100000; ++n) {
-            const auto& k = m->boneKeys[i];
-            mix(&k.frame, sizeof(k.frame));
-            mix(k.interpolation, sizeof(k.interpolation));
-            mix(k.position, sizeof(k.position));
-            mix(k.rotation, sizeof(k.rotation));
-            if (!k.next || m->boneKeys[k.next].frame <= k.frame) break;
-            i = k.next;
-        }
-    }
-    return s;
-}
-// Redraws immediately instead of waiting for the program to get round to it
-static void Redraw(HWND h) {
-    Render(h);
-    RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
-}
-static void Refresh(HWND h) {
-    const auto signature = Signature(h);
-    const int frame = g_Block->CurrentFrame();
-    if (signature != g_signature) { g_signature = signature; g_frame = frame; Redraw(h); }
-    else if (frame != g_frame) { g_frame = frame; InvalidateRect(h, nullptr, FALSE); }
-}
-static void Changed(HWND h) {
-    g_enabled.clear();
-    UpdateBoneFrames(g_Block);  // show the change on the model
-    Redraw(h);
-}
-static Handle& Edited() {
-    return g_handles[g_bone + "\t" + std::to_string(std::uint32_t(g_keys[g_sel].frame))];
-}
-static void Press(HWND h, int mx, int my) {
-    for (const auto& b : g_buttons) {
-        if (mx < b.r.left || mx >= b.r.right || my < b.r.top || my >= b.r.bottom) continue;
-        if (b.id < 6) { g_channel = b.id; Redraw(h); return; }
-        if (b.id == 6) {
-            if (!g_smoothBones.erase(g_bone)) g_smoothBones.insert(g_bone);
-        } else {
-            if (!g_on || g_sel >= int(g_keys.size())) return;
-            Handle& e = Edited();
-            const int c = g_channel;
-            e.a[c] = e.b[c] = kAuto;
-            if (b.id == 7) e.l[c] = e.r[c] = kAuto;
-            if (b.id == 8) e.l[c] = e.r[c] = 0;
-            if (b.id == 9) {
-                const auto slope = [&](int i, int j) {
-                    return float((g_keys[j].v[c] - g_keys[i].v[c]) / (g_keys[j].frame - g_keys[i].frame));
-                };
-                if (g_sel > 0) e.l[c] = slope(g_sel - 1, g_sel);
-                if (g_sel + 1 < int(g_keys.size())) e.r[c] = slope(g_sel, g_sel + 1);
-            }
-        }
-        Save();
-        Changed(h);
-        return;
-    }
-    if (g_keys.size() < 2) return;
-    const auto hit = [&](double f, double v) {
-        const int dx = mx - PX(f), dy = my - PY(v);
-        return dx * dx + dy * dy <= 144;
-    };
-    if (g_on && g_sel < int(g_keys.size())) {
-        for (int side = -1; side <= 1; side += 2) {
-            if ((side < 0 && g_sel == 0) || (side > 0 && g_sel + 1 == int(g_keys.size()))) continue;
-            double x, y;
-            HandlePoint(g_keys, g_sel, g_channel, side, x, y);
-            if (hit(x, y)) { g_drag = side; SetCapture(h); return; }
-        }
-    }
-    for (size_t i = 0; i < g_keys.size(); ++i)
-        if (hit(g_keys[i].frame, g_keys[i].v[g_channel])) { g_sel = int(i); Redraw(h); return; }
-}
-static void Drag(HWND h, int mx, int my) {
-    if (!g_drag || g_sel >= int(g_keys.size())) return;
-    const int c = g_channel, other = g_sel + g_drag;
-    if (other < 0 || other >= int(g_keys.size())) return;
-    const double f = g_x0 + (g_x1 - g_x0) * (mx - g_plot.left) / (g_plot.right - g_plot.left);
-    const double v = g_y0 + (g_y1 - g_y0) * (g_plot.bottom - my) / (g_plot.bottom - g_plot.top);
-    const double gap = std::fabs(g_keys[other].frame - g_keys[g_sel].frame);
-    double len = g_drag * (f - g_keys[g_sel].frame);
-    len = len < 0.5 ? 0.5 : (len > gap ? gap : len);
-    const float speed = float((v - g_keys[g_sel].v[c]) / (g_drag * len));
-    Handle& e = Edited();
-    const bool broken = e.l[c] != e.r[c];  // a Sharp corner keeps its sides apart
-    if (g_drag < 0) { e.a[c] = float(len); e.l[c] = speed; if (!broken) e.r[c] = speed; }
-    else { e.b[c] = float(len); e.r[c] = speed; if (!broken) e.l[c] = speed; }
-    Changed(h);
-}
-static LRESULT CALLBACK GraphProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
-    const int mx = static_cast<short>(LOWORD(l)), my = static_cast<short>(HIWORD(l));
-    switch (msg) {
-    case WM_SIZE:  // no work while minimized
-        if (w == SIZE_MINIMIZED) KillTimer(h, 1);
-        else if (g_wnd) { g_signature = 0; SetTimer(h, 1, 200, nullptr); Refresh(h); }
-        return 0;
-    case WM_TIMER: g_enabled.clear(); if (!g_drag) Refresh(h); return 0;
-    case WM_ERASEBKGND: return 1;
-    case WM_PAINT: {
-        PAINTSTRUCT ps;
-        HDC dc = BeginPaint(h, &ps);
-        RECT r;
-        GetClientRect(h, &r);
-        if (g_dc) BitBlt(dc, 0, 0, r.right, r.bottom, g_dc, 0, 0, SRCCOPY);
-        if (g_keys.size() > 1 && g_frame >= g_x0 && g_frame <= g_x1)
-            Line(dc, PX(g_frame), g_plot.top, PX(g_frame), g_plot.bottom, RGB(74, 144, 255), 2);
-        EndPaint(h, &ps);
-        return 0;
-    }
-    case WM_LBUTTONDOWN: Refresh(h); Press(h, mx, my); return 0;
-    case WM_MOUSEMOVE: if (g_drag && (w & MK_LBUTTON)) Drag(h, mx, my); return 0;
-    case WM_LBUTTONUP:
-        if (g_drag) { g_drag = 0; ReleaseCapture(); Save(); Redraw(h); }
-        SetFocus(GetWindow(h, GW_OWNER));  // give the keyboard back to the main window
-        return 0;
-    case WM_CAPTURECHANGED: g_drag = 0; return 0;
-    case WM_MOUSEWHEEL: {  // zoom the frames around the pointer
-        POINT p = {mx, my};
-        ScreenToClient(h, &p);
-        const double width = g_plot.right - g_plot.left;
-        if (width <= 0) return 0;
-        const double at = g_x0 + (g_x1 - g_x0) * (p.x - g_plot.left) / width;
-        const double k = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 0.8 : 1.25;
-        if ((g_x1 - g_x0) * k < 4) return 0;
-        g_x0 = at + (g_x0 - at) * k;
-        g_x1 = at + (g_x1 - at) * k;
-        Redraw(h);
-        return 0;
-    }
-    case WM_CLOSE: KillTimer(h, 1); ShowWindow(h, SW_HIDE); return 0;
-    }
-    return DefWindowProcW(h, msg, w, l);
-}
-static void OpenGraph(HWND owner) {
-    if (!g_wnd) {
-        WNDCLASSW wc = {};
-        wc.lpfnWndProc = GraphProc;
-        wc.hInstance = GetModuleHandleW(nullptr);
-        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
-        wc.lpszClassName = L"SmoothGraph";
-        RegisterClassW(&wc);
-        g_wnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Graph editor",
-                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME,
-                                80, 80, 560, 380, owner, nullptr, wc.hInstance, nullptr);
-        if (!g_wnd) return;
-    }
-    ShowWindow(g_wnd, IsIconic(g_wnd) ? SW_RESTORE : SW_SHOW);
-    g_signature = 0;
-    Refresh(g_wnd);
-    SetTimer(g_wnd, 1, 200, nullptr);
-}
-static LRESULT CALLBACK MenuProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
-    if (msg == WM_COMMAND && !l && LOWORD(w) == 0x7A11) { OpenGraph(h); return 0; }
-    return DefSubclassProc(h, msg, w, l);
-}
-static void EnsureCurveWindow() {
-    static bool done = false;
-    if (done || !g_Block) return;
-    HWND main = static_cast<HWND>(g_Block->MainWindow());
-    if (!main || !GetMenu(main)) return;
-    done = true;
-    Load();
-    HMENU sub = CreatePopupMenu();
-    AppendMenuW(sub, MF_STRING, 0x7A11, L"Graph editor");
-    AppendMenuW(GetMenu(main), MF_POPUP, reinterpret_cast<UINT_PTR>(sub), L"Smooth");
-    DrawMenuBar(main);
-    SetWindowSubclass(main, MenuProc, 1, 0);
-    OpenGraph(main);
-}
-
-// ---- playback ----
-static bool SmoothBone(mdl::ModelRecord& model, int boneIndex, std::uint32_t keyIndex, double frame, bool move) {
-    if (g_smoothBones.empty()) return false;
-    auto& bone = model.boneTable[boneIndex];
-    auto found = g_enabled.find(&bone);
-    if (found == g_enabled.end())
-        found = g_enabled.emplace(&bone, g_smoothBones.count(BoneId(model, boneIndex)) != 0).first;
-    if (!found->second) return false;
-    const auto keys = Keys(model, boneIndex, nullptr);
-    const double end = model.boneKeys[keyIndex].frame;
-    size_t i = 0;
-    while (i + 1 < keys.size() && keys[i + 1].frame < end) ++i;
-    if (i + 1 >= keys.size()) return false;
-    double e[3];
-    for (int c = 0; c < 3; ++c) e[c] = Value(keys, i, c + 3, frame);
-    ToQuat(e, bone.rotQuat);
-    if (move)
-        for (int c = 0; c < 3; ++c) bone.trans[c] = float(Value(keys, i, c, frame));
-    return true;
-}
+#include "smooth_graph.inl"
 
 void EvaluateBone(mdl::ModelRecord& model, int boneIndex, std::uint32_t keyIndex, double frame,
                   int physicsMode, Evaluation evaluation) {
diff --git a/src/model/model_keyframe_edit.cpp b/src/model/model_keyframe_edit.cpp
index 2c44743..f735aa0 100644
--- a/src/model/model_keyframe_edit.cpp
+++ b/src/model/model_keyframe_edit.cpp
@@ -22,8 +22,13 @@
 #include "key_links.hpp"
 #include "../window/edit_history.hpp"
 #include "../window/editor_state.hpp"
+#include "smooth_hooks.h"
 
 namespace mikudancestudio {
+
+// Set by the graph editor so its curve handles follow undo and redo.
+void (*g_smoothHistoryHook)(mdl::ModelRecord*, int, SmoothHistory) = nullptr;
+
 namespace {
 
 using mdl::BoneKeyUndoEntry;
@@ -77,6 +82,8 @@ mdl::UndoRecord& AdvanceUndo(mdl::ModelRecord& model) {
     model.redoDirty = 0;
     model.UndoCursor() = NextSlot(model.UndoCursor());
     model.LatestUndoCursor() = model.UndoCursor();
+    if (g_smoothHistoryHook)
+        g_smoothHistoryHook(&model, model.UndoCursor(), SmoothHistory::New);
     return CurrentUndo(&model);
 }
 
@@ -490,6 +497,9 @@ void UndoModelEdit(mdl::ModelRecord* model, std::int32_t& frame) {
             return;
         }
 
+        if (g_smoothHistoryHook)
+            g_smoothHistoryHook(model, cursor, SmoothHistory::Undo);
+
         auto& redo = RedoAt(model, cursor);
         const int count = undo.recordCount;
         redo.recordCount = count;
@@ -539,6 +549,8 @@ void RedoModelEdit(mdl::ModelRecord* model, std::int32_t& frame) {
             model->redoDirty = 0;
             return;
         }
+        if (g_smoothHistoryHook)
+            g_smoothHistoryHook(model, cursor, SmoothHistory::Redo);
         if (redo.operation == Op::BonePose) {
             RestorePose(*model, redo.bonePose, redo.recordCount);
         } else if (redo.operation == Op::BoneKeys || redo.operation == Op::ChainedBoneKeys) {
'@
$file = "$root\graph.patch"
[IO.File]::WriteAllText($file, ($patch -replace "`r", '') + "`n")

$new = 'smooth_graph.inl', 'smooth_hooks.h', 'smooth_math.h'
foreach ($n in $new) {
    if (-not (Test-Path "$PSScriptRoot\src\model\$n")) { Stop-Here "Missing $PSScriptRoot\src\model\$n  (extract the whole zip first)." }
}

$ErrorActionPreference = 'Continue'   # git and cmake print normal messages as errors
& $git -C $src apply --reverse --check --ignore-whitespace $file 2>$null
$applied = $LASTEXITCODE -eq 0
if (-not $applied) {
    & $git -C $src apply --check --ignore-whitespace $file
    if ($LASTEXITCODE -ne 0) { Stop-Here 'The change does not fit your source. Nothing was changed.' }
}
foreach ($n in $new) { Copy-Item "$PSScriptRoot\src\model\$n" "$src\src\model\$n" -Force -ErrorAction Stop }
if (-not $applied) {
    & $git -C $src apply --ignore-whitespace $file
    if ($LASTEXITCODE -ne 0) { Stop-Here 'Could not apply the change.' }
}

# Find the build folder you already use
$cache = Get-ChildItem $root -Directory | Where-Object Name -notin 'conan','venv','app' |
    Get-ChildItem -Recurse -Filter CMakeCache.txt -ErrorAction SilentlyContinue |
    Where-Object { Select-String -Path $_.FullName -Pattern '^CMAKE_PROJECT_NAME:.*=MikuDanceStudio' -Quiet } |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $cache) { Stop-Here 'Build folder not found.' }
$build = $cache.DirectoryName

& $cmake --build $build --config Release --target MikuDanceStudio --parallel 4
if ($LASTEXITCODE -ne 0) { Stop-Here 'The build failed. Send me the lines that say "error".' }

$new = "$build\Release\MikuDanceStudio.exe"
$old = Get-ChildItem "$root\app" -Recurse -Filter MikuDanceStudio.exe | Select-Object -First 1
if (-not $old) { Stop-Here "No MikuDanceStudio.exe in $root\app." }
if (-not (Test-Path "$($old.FullName).before-graph")) { Copy-Item $old.FullName "$($old.FullName).before-graph" }
Copy-Item $new $old.FullName -Force

$files = @($new | ForEach-Object { "src/model/$_" }) +
    'src/model/model_keyframe.cpp', 'src/model/model_keyframe_edit.cpp', 'src/app/pump_navigation.cpp'
& $git -C $src add -- $files 2>$null
& $git -C $src commit -q -m 'Graph editor: move, scale, box select, handle types, undo' -- $files 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
