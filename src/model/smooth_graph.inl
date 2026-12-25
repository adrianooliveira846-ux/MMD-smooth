// Graph editor and per-bone Smooth switch.
// Included by model_keyframe.cpp inside namespace mikudancestudio::timeline.
//
// Keys:  G move   S scale   X / Y lock to time / value   Enter or left click accept
//        Esc or right click cancel   B box select   A all   Alt+A none   V handle type
//        F fit view   Ctrl+Z undo   Ctrl+X redo   Space play
// Mouse: drag the blue playhead or the frame numbers to change frame, drag a key or handle, drag empty space to box select, middle or right drag
//        pans, wheel zooms (Ctrl = time only, Shift = value only)

using HandleMap = std::map<std::string, Handle>;  // "model<tab>bone<tab>frame"
static std::set<std::string> g_smoothBones;
static HandleMap g_handles;
static std::unordered_map<const void*, bool> g_enabled;
static HWND g_wnd = nullptr;
static std::string FixedName(const char* s, size_t max) {
    size_t n = 0;
    while (n < max && s[n]) ++n;
    return std::string(s, n);
}
static std::string BoneId(const mdl::ModelRecord& m, int bone) {
    return FixedName(m.name, sizeof(m.name)) + "\t" +
           FixedName(m.boneTable[bone].name, sizeof(m.boneTable[bone].name));
}
static std::string FilePath(const char* name) {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    const std::string s(path);
    return s.substr(0, s.find_last_of('\\') + 1) + name;
}
static void Load() {
    std::ifstream in(FilePath("smooth_bones.txt").c_str(), std::ios::binary);
    for (std::string line; std::getline(in, line);)
        if (!line.empty()) g_smoothBones.insert(line);
    std::ifstream curves(FilePath("smooth_curves.txt").c_str(), std::ios::binary);
    for (std::string line; std::getline(curves, line);) {
        const auto bar = line.rfind('|');
        if (bar == std::string::npos) continue;
        std::istringstream v(line.substr(bar + 1));
        Handle h;
        for (float* a : {h.l, h.r, h.a, h.b})
            for (int i = 0; i < 6; ++i) v >> a[i];
        if (!v) continue;
        for (int i = 0; i < 6; ++i)
            if (!(v >> h.mode[i])) {  // file from before handle types existed
                const bool automatic = h.l[i] == kAuto && h.r[i] == kAuto && h.a[i] == kAuto && h.b[i] == kAuto;
                h.mode[i] = automatic ? kModeAuto : (h.l[i] != h.r[i] ? kModeFree : kModeAligned);
            }
        g_handles[line.substr(0, bar)] = h;
    }
}
static void Save() {
    std::ofstream out(FilePath("smooth_bones.txt").c_str(), std::ios::binary);
    for (const auto& b : g_smoothBones) out << b << '\n';
    std::ofstream curves(FilePath("smooth_curves.txt").c_str(), std::ios::binary);
    curves.precision(9);
    for (const auto& e : g_handles) {
        curves << e.first << '|';
        for (const float* a : {e.second.l, e.second.r, e.second.a, e.second.b})
            for (int i = 0; i < 6; ++i) curves << a[i] << ' ';
        for (int i = 0; i < 6; ++i) curves << e.second.mode[i] << ' ';
        curves << '\n';
    }
}
// All keys of a bone, in order, with continuous angles and the hand-set handles
static std::vector<Key> Keys(const mdl::ModelRecord& m, int bone, std::vector<std::uint32_t>* indices) {
    std::vector<Key> out;
    const std::string id = g_handles.empty() ? std::string() : BoneId(m, bone);
    std::uint32_t i = static_cast<std::uint32_t>(bone);
    for (int n = 0; n < 100000; ++n) {
        const auto& b = m.boneKeys[i];
        Key k = {static_cast<double>(b.frame), {b.position[0], b.position[1], b.position[2], 0, 0, 0}, Handle()};
        ToEuler(b.rotation, k.v + 3);
        if (!out.empty()) Continue(out.back().v + 3, k.v + 3);
        if (!g_handles.empty()) {
            const auto found = g_handles.find(id + "\t" + std::to_string(b.frame));
            if (found != g_handles.end()) k.h = found->second;
        }
        out.push_back(k);
        if (indices) indices->push_back(i);
        if (!b.next || m.boneKeys[b.next].frame <= b.frame) break;
        i = b.next;
    }
    return out;
}

// ---- window ----
static const COLORREF kColors[6] = {RGB(255, 100, 100), RGB(140, 220, 80), RGB(90, 150, 255),
                                    RGB(255, 100, 100), RGB(140, 220, 80), RGB(90, 150, 255)};
static const wchar_t* kNames[6] = {L"Pos X", L"Pos Y", L"Pos Z", L"Rot X", L"Rot Y", L"Rot Z"};
// Button ids: 0-5 channel, 6 smooth, then the handle types
enum { kSmooth = 6, kAutoType, kAlignedType, kFreeType, kVectorType, kFlatType, kStepType };
static const wchar_t* kTypes[6] = {L"Auto", L"Aligned", L"Free", L"Vector", L"Flat", L"Step"};
struct Button { RECT r; int id; };
static std::vector<Button> g_buttons;
static std::vector<Key> g_keys;
static std::vector<std::uint32_t> g_slots;  // where each of g_keys lives in the model
static std::set<std::uint32_t> g_selected;  // frames of the selected keys
static std::string g_bone;
static bool g_on = false, g_fit = true, g_boxArmed = false, g_tracking = false;
static int g_channel = 5, g_frame = -1;
static double g_x0 = 0, g_x1 = 30, g_y0 = -1, g_y1 = 1;  // visible frames and values
static RECT g_plot = {};
static unsigned long long g_signature = 0;
static HDC g_dc = nullptr;
static HBITMAP g_bmp = nullptr;

// What the mouse is doing
enum class Op { None, Press, Grab, Scale, Handle, Box, Pan, Playhead };
static Op g_op = Op::None;
static POINT g_start = {}, g_mouse = {};
static bool g_holding = false;  // Grab started by dragging: ends when the button is let go
static int g_axis = 0;          // 0 both, 1 time only, 2 value only
static int g_side = 0;          // handle being dragged
static std::uint32_t g_active = 0;  // its key's frame

// One change to the current bone, from start to accept or cancel
struct Edit {
    mdl::ModelRecord* model = nullptr;
    int bone = 0;
    std::vector<Key> keys;
    std::vector<std::uint32_t> slots;
    std::vector<mdl::BoneKey> original;
    HandleMap handles;
    std::set<std::uint32_t> selected;
    float position[3] = {}, rotation[4] = {};  // the bone's pose before the edit
    unsigned char moved = 0;
};
static Edit g_edit;

// Curve handles before and after each of our steps in the program's undo history
struct HandleStep { std::string bone; HandleMap before, after; };
static std::map<std::pair<const mdl::ModelRecord*, int>, HandleStep> g_history;

static HandleMap BoneHandles(const std::string& bone) {
    HandleMap out;
    const std::string prefix = bone + "\t";
    for (auto i = g_handles.lower_bound(prefix); i != g_handles.end() && !i->first.compare(0, prefix.size(), prefix); ++i)
        out.insert(*i);
    return out;
}
static void SetBoneHandles(const std::string& bone, const HandleMap& handles) {
    for (const auto& e : BoneHandles(bone)) g_handles.erase(e.first);
    for (const auto& e : handles) g_handles[e.first] = e.second;
}
static void OnHistory(mdl::ModelRecord* model, int slot, SmoothHistory what) {
    const auto id = std::make_pair(static_cast<const mdl::ModelRecord*>(model), slot);
    if (what == SmoothHistory::New) { g_history.erase(id); return; }
    const auto found = g_history.find(id);
    if (found == g_history.end()) return;
    SetBoneHandles(found->second.bone, what == SmoothHistory::Undo ? found->second.before : found->second.after);
    g_enabled.clear();
    g_signature = 0;
    Save();
}

static mdl::ModelRecord* CurrentModel() {
    if (!g_Block) return nullptr;
    auto* m = g_Block->SelectedModel();
    if (!m || m->selectedBone < 0 || m->selectedBone >= static_cast<int>(m->boneCount)) return nullptr;
    return m;
}
static int PX(double f) { return g_plot.left + int((f - g_x0) / (g_x1 - g_x0) * (g_plot.right - g_plot.left)); }
static int PY(double v) {
    const double y = g_plot.bottom - (v - g_y0) / (g_y1 - g_y0) * (g_plot.bottom - g_plot.top);
    return int(y < -4000 ? -4000 : (y > 4000 ? 4000 : y));
}
static double FrameAt(int x) { return g_x0 + (g_x1 - g_x0) * (x - g_plot.left) / (g_plot.right - g_plot.left); }
static double ValueAt(int y) { return g_y0 + (g_y1 - g_y0) * (g_plot.bottom - y) / (g_plot.bottom - g_plot.top); }
static bool Selected(size_t i) { return g_selected.count(std::uint32_t(g_keys[i].frame)) != 0; }
static void Line(HDC dc, int x0, int y0, int x1, int y1, COLORREF c, int width = 1) {
    HPEN pen = CreatePen(PS_SOLID, width, c);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, x0, y0, nullptr);
    LineTo(dc, x1, y1);
    SelectObject(dc, old);
    DeleteObject(pen);
}
static void Shape(HDC dc, int x, int y, int size, COLORREF c, bool diamond) {
    HBRUSH brush = CreateSolidBrush(c);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
    if (diamond) {
        const POINT p[4] = {{x, y - size}, {x + size, y}, {x, y + size}, {x - size, y}};
        Polygon(dc, p, 4);
    } else {
        Ellipse(dc, x - size, y - size, x + size + 1, y + size + 1);
    }
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}
static int AddButton(HDC dc, int x, int y, int id, const wchar_t* text, bool active, COLORREF tag) {
    SIZE size = {};
    GetTextExtentPoint32W(dc, text, int(wcslen(text)), &size);
    const RECT r = {x, y, x + size.cx + 16, y + 22};
    HBRUSH brush = CreateSolidBrush(active ? RGB(71, 114, 179) : RGB(84, 84, 84));
    FillRect(dc, &r, brush);
    DeleteObject(brush);
    if (tag) Line(dc, x + 2, y + 1, x + 2, y + 21, tag, 4);
    TextOutW(dc, x + 9, y + 3, text, int(wcslen(text)));
    g_buttons.push_back({r, id});
    return r.right + 4;
}
static void FitView() {
    g_x0 = g_keys.front().frame - 2;
    g_x1 = g_keys.back().frame + 2;
    g_y0 = 1e30; g_y1 = -1e30;
    for (size_t i = 0; i < g_keys.size(); ++i) {
        for (int side = -1; side <= 1; ++side) {
            double x = g_keys[i].frame, y = g_keys[i].v[g_channel];
            if (side) HandlePoint(g_keys, i, g_channel, side, x, y);
            g_y0 = y < g_y0 ? y : g_y0;
            g_y1 = y > g_y1 ? y : g_y1;
        }
    }
    double pad = (g_y1 - g_y0) * 0.15;
    if (pad < (g_channel < 3 ? 0.5 : 10)) pad = g_channel < 3 ? 0.5 : 10;
    g_y0 -= pad; g_y1 += pad;
}
static bool HasHandle(size_t i, int side) {
    if ((side < 0 && i == 0) || (side > 0 && i + 1 >= g_keys.size())) return false;
    return !(side > 0 && g_keys[i].h.mode[g_channel] == kModeStep);
}
static void Render(HWND h) {
    RECT r;
    GetClientRect(h, &r);
    if (r.right <= 0 || r.bottom <= 0) return;
    HDC screen = GetDC(h);
    if (!g_dc) g_dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, r.right, r.bottom);
    SelectObject(g_dc, bmp);
    if (g_bmp) DeleteObject(g_bmp);
    g_bmp = bmp;
    ReleaseDC(h, screen);
    HDC dc = g_dc;
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    HBRUSH back = CreateSolidBrush(RGB(48, 48, 48));
    FillRect(dc, &r, back);
    DeleteObject(back);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(230, 230, 230));
    g_buttons.clear();
    g_plot = {40, 88, r.right - 14, r.bottom - 38};
    auto* m = CurrentModel();
    g_keys.clear();
    g_slots.clear();
    if (!m) { TextOutW(dc, 10, 10, L"Click a bone.", 13); return; }
    const std::string bone = BoneId(*m, m->selectedBone);
    g_keys = Keys(*m, m->selectedBone, &g_slots);
    if (bone != g_bone) { g_selected.clear(); g_fit = true; }
    g_bone = bone;
    g_on = g_smoothBones.count(bone) != 0;
    int x = AddButton(dc, 6, 6, kSmooth, g_on ? L"Smooth is ON" : L"Smooth is OFF", g_on, 0);
    wchar_t name[32] = {};
    const std::string raw = FixedName(m->boneTable[m->selectedBone].name, sizeof(m->boneTable[0].name));
    MultiByteToWideChar(932, 0, raw.c_str(), -1, name, 31);
    TextOutW(dc, x + 6, 9, name, int(wcslen(name)));
    x = 6;
    for (int c = 0; c < 6; ++c) x = AddButton(dc, x, 32, c, kNames[c], c == g_channel, kColors[c]);
    if (g_keys.size() < 2) { TextOutW(dc, 10, 70, L"This bone needs at least 2 keys.", 32); return; }
    x = 6;
    for (int t = 0; t < 6; ++t) x = AddButton(dc, x, 58, kAutoType + t, kTypes[t], false, 0);
    const wchar_t* help = L"G move  S scale  X/Y lock  B box  A all  V handles  F fit";
    if (!g_on) help = L"Turn Smooth ON to use handle types.  G move  S scale  F fit";
    if (g_boxArmed) help = L"Box select: drag over the keys";
    if (g_op == Op::Grab || g_op == Op::Scale)
        help = g_axis == 1 ? L"Time only. Click = accept, Esc = cancel"
             : g_axis == 2 ? L"Value only. Click = accept, Esc = cancel"
                           : L"X = time only, Y = value only. Click = accept, Esc = cancel";
    TextOutW(dc, 6, r.bottom - 18, help, int(wcslen(help)));
    if (g_plot.right - g_plot.left < 50 || g_plot.bottom - g_plot.top < 40) return;
    if (g_fit) { FitView(); g_fit = false; }

    HBRUSH graph = CreateSolidBrush(RGB(31, 31, 31));
    FillRect(dc, &g_plot, graph);
    DeleteObject(graph);
    for (int i = 0; i <= 4; ++i) {
        const double v = g_y0 + (g_y1 - g_y0) * i / 4;
        wchar_t t[24];
        swprintf_s(t, g_channel < 3 ? L"%.1f" : L"%.0f", v);
        Line(dc, g_plot.left, PY(v), g_plot.right, PY(v), RGB(55, 55, 55));
        TextOutW(dc, 4, PY(v) - 7, t, int(wcslen(t)));
    }
    double step = 1;
    while ((g_x1 - g_x0) / step > 10) step *= step == 2 ? 2.5 : 2;
    for (double f = std::ceil(g_x0 / step) * step; f <= g_x1; f += step) {
        wchar_t t[24];
        swprintf_s(t, L"%.0f", f + 0.0);  // no "-0"
        Line(dc, PX(f), g_plot.top, PX(f), g_plot.bottom, RGB(55, 55, 55));
        TextOutW(dc, PX(f) - 6, g_plot.bottom + 3, t, int(wcslen(t)));
    }
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, g_plot.left, g_plot.top, g_plot.right, g_plot.bottom);
    const int c = g_channel;
    const double first = g_keys.front().frame, last = g_keys.back().frame;
    size_t seg = 0;
    int lastY = 0;
    bool started = false;
    for (int px = g_plot.left; px <= g_plot.right; ++px) {
        const double f = FrameAt(px);
        if (f < first || f > last) continue;
        while (seg + 2 < g_keys.size() && f > g_keys[seg + 1].frame) ++seg;
        double v;
        if (g_on) {
            v = Value(g_keys, seg, c, f);
        } else {  // MMD's own motion
            const Key &a = g_keys[seg], &b = g_keys[seg + 1];
            const float t = float((f - a.frame) / (b.frame - a.frame));
            const int key = int(g_slots[seg + 1]);
            if (c < 3) {
                v = a.v[c] + BoneEase(m, c, key, t) * (b.v[c] - a.v[c]);
            } else {
                double e[3];
                float q[4];
                InterpolateRotation(q, m->boneKeys[g_slots[seg]].rotation, m->boneKeys[key].rotation,
                                    BoneEase(m, 3, key, t), Evaluation::Playback);
                ToEuler(q, e);
                Continue(a.v + 3, e);
                v = e[c - 3];
            }
        }
        const int y = PY(v);
        if (started) Line(dc, px - 1, lastY, px, y, kColors[c], 2);
        lastY = y;
        started = true;
    }
    for (size_t i = 0; i < g_keys.size(); ++i) {
        const int kx = PX(g_keys[i].frame), ky = PY(g_keys[i].v[c]);
        if (g_on && Selected(i)) {
            for (int side = -1; side <= 1; side += 2) {
                if (!HasHandle(i, side)) continue;
                double hx, hy;
                HandlePoint(g_keys, i, c, side, hx, hy);
                Line(dc, kx, ky, PX(hx), PY(hy), RGB(245, 166, 35), 2);
                Shape(dc, PX(hx), PY(hy), 6, RGB(245, 166, 35), false);
            }
        }
        Shape(dc, kx, ky, 7, Selected(i) ? RGB(255, 255, 255) : RGB(130, 130, 130), true);
    }
    if (g_op == Op::Box) {
        const int x0 = g_start.x, y0 = g_start.y, x1 = g_mouse.x, y1 = g_mouse.y;
        Line(dc, x0, y0, x1, y0, RGB(200, 200, 200));
        Line(dc, x1, y0, x1, y1, RGB(200, 200, 200));
        Line(dc, x1, y1, x0, y1, RGB(200, 200, 200));
        Line(dc, x0, y1, x0, y0, RGB(200, 200, 200));
    }
    RestoreDC(dc, saved);
}
static unsigned long long Signature(HWND h) {
    unsigned long long s = 1469598103934665603ULL;
    const auto mix = [&](const void* p, size_t n) {
        for (size_t i = 0; i < n; ++i) s = (s ^ static_cast<const unsigned char*>(p)[i]) * 1099511628211ULL;
    };
    RECT r;
    GetClientRect(h, &r);
    mix(&r, sizeof(r));
    if (auto* m = CurrentModel()) {
        const int bone = m->selectedBone;
        mix(&m, sizeof(m));
        mix(&bone, sizeof(bone));
        std::uint32_t i = static_cast<std::uint32_t>(bone);
        for (int n = 0; n < 100000; ++n) {
            const auto& k = m->boneKeys[i];
            mix(&k.frame, sizeof(k.frame));
            mix(k.interpolation, sizeof(k.interpolation));
            mix(k.position, sizeof(k.position));
            mix(k.rotation, sizeof(k.rotation));
            if (!k.next || m->boneKeys[k.next].frame <= k.frame) break;
            i = k.next;
        }
    }
    return s;
}
// Redraws immediately instead of waiting for the program to get round to it
static void Redraw(HWND h) {
    // The 3D view only redraws after it has been told something happened
    if (g_Block) g_Block->MessageSeen() = 1;
    Render(h);
    RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}
static void Refresh(HWND h) {
    const auto signature = Signature(h);
    const int frame = g_Block->CurrentFrame();
    if (signature != g_signature) { g_signature = signature; g_frame = frame; Redraw(h); }
    else if (frame != g_frame) { g_frame = frame; InvalidateRect(h, nullptr, FALSE); }
}

// ---- editing ----
// Puts the current bone where its curves say, at the current frame, the same way the
// bone manipulation window does. Other bones keep any pose not keyed yet.
static void ShowPose() {
    g_enabled.clear();
    auto* m = CurrentModel();
    if (!m || g_Block->PlaybackActive() || g_Block->CameraMode()) return;
    const int bone = m->selectedBone;
    if (SupportsTranslation(m->boneTable[bone])) {
        const auto frame = std::uint32_t(g_Block->CurrentFrame());
        auto cursor = std::uint32_t(bone);
        AdvanceTrack(m->boneKeys, cursor, frame);
        EvaluateBone(*m, bone, cursor, frame, g_Block->PlaybackPhysicsMode(), Evaluation::Seek);
        if (m->bonePhysicsState) m->bonePhysicsState[bone] = 0;
    }
    PostViewRefresh(g_Block);  // the numbers in the bone window
}
static void Changed(HWND h) {
    ShowPose();
    Redraw(h);
}
static bool CanEdit() {
    return CurrentModel() && g_keys.size() > 1 && !g_Block->PlaybackActive() && !g_Block->CameraMode();
}
static bool EditStillValid() {
    return g_edit.model && CurrentModel() == g_edit.model && g_edit.model->selectedBone == g_edit.bone;
}
static bool BeginEdit() {
    if (!CanEdit()) return false;
    auto* m = CurrentModel();
    g_edit = Edit();
    g_edit.model = m;
    g_edit.bone = m->selectedBone;
    g_edit.keys = g_keys;
    g_edit.slots = g_slots;
    for (const auto slot : g_slots) g_edit.original.push_back(m->boneKeys[slot]);
    g_edit.handles = BoneHandles(g_bone);
    g_edit.selected = g_selected;
    const auto& pose = m->boneTable[g_edit.bone];
    memcpy(g_edit.position, pose.trans, sizeof g_edit.position);
    memcpy(g_edit.rotation, pose.rotQuat, sizeof g_edit.rotation);
    g_edit.moved = m->bonePhysicsState ? m->bonePhysicsState[g_edit.bone] : 0;
    return true;
}
static void RestoreEdit() {
    for (size_t i = 0; i < g_edit.slots.size(); ++i) g_edit.model->boneKeys[g_edit.slots[i]] = g_edit.original[i];
    SetBoneHandles(g_bone, g_edit.handles);
    g_selected = g_edit.selected;
}
static void RestoreEditPose() {
    auto& pose = g_edit.model->boneTable[g_edit.bone];
    memcpy(pose.trans, g_edit.position, sizeof g_edit.position);
    memcpy(pose.rotQuat, g_edit.rotation, sizeof g_edit.rotation);
    if (g_edit.model->bonePhysicsState) g_edit.model->bonePhysicsState[g_edit.bone] = g_edit.moved;
    PostViewRefresh(g_Block);
}
static void CancelEdit(HWND h) {
    if (EditStillValid()) { RestoreEdit(); g_enabled.clear(); RestoreEditPose(); PanelPaint(g_Block); }
    g_edit = Edit();
    g_op = Op::None;
    if (GetCapture() == h) ReleaseCapture();
    Redraw(h);
}
// Makes the change one step in the program's own undo history
static void CommitEdit(HWND h) {
    g_op = Op::None;
    if (GetCapture() == h) ReleaseCapture();
    if (!EditStillValid()) { g_edit = Edit(); Redraw(h); return; }
    auto* m = g_edit.model;
    std::vector<mdl::BoneKey> result;
    for (const auto slot : g_edit.slots) result.push_back(m->boneKeys[slot]);
    const HandleMap handles = BoneHandles(g_bone);
    const auto selected = g_selected;
    bool changed = handles.size() != g_edit.handles.size();
    for (size_t i = 0; i < result.size(); ++i)
        changed = changed || memcmp(&result[i], &g_edit.original[i], sizeof(mdl::BoneKey)) != 0;
    for (auto a = handles.cbegin(), b = g_edit.handles.cbegin(); !changed && a != handles.cend(); ++a, ++b)
        changed = a->first != b->first || memcmp(&a->second, &b->second, sizeof(Handle)) != 0;
    if (changed) {
        RestoreEdit();
        g_enabled.clear();
        RestoreEditPose();  // so undo brings back the pose from before the edit
        SnapshotBoneKeys(*m, g_Block->CurrentFrame(), g_edit.slots, static_cast<HWND>(g_Block->MainWindow()));
        g_history[std::make_pair(static_cast<const mdl::ModelRecord*>(m), int(m->UndoCursor()))] =
            {g_bone, g_edit.handles, handles};
        for (size_t i = 0; i < result.size(); ++i) {
            m->boneKeys[g_edit.slots[i]] = result[i];
            if (result[i].frame > m->maxFrame) m->maxFrame = result[i].frame;
        }
        if (g_Block->LastRegisteredFrame() < m->maxFrame)
            g_Block->LastRegisteredFrame() = m->maxFrame;
        SetBoneHandles(g_bone, handles);
        g_selected = selected;
        g_Block->SceneModified() = 1;
        Save();
        Changed(h);
        PanelPaint(g_Block);
    } else {
        g_enabled.clear();
        RestoreEditPose();
    }
    g_edit = Edit();
    Redraw(h);
}
// Moves the selected keys: new = pivot + (old - pivot) * scale + shift
static void Transform(HWND h, double px, double py, double sx, double sy, double dx, double dy) {
    if (!EditStillValid()) { CancelEdit(h); return; }
    RestoreEdit();
    auto* m = g_edit.model;
    const int c = g_channel;
    const size_t count = g_edit.keys.size();
    std::vector<std::uint32_t> frames(count);
    std::set<std::uint32_t> used;
    std::vector<std::pair<double, size_t>> moving;
    for (size_t i = 0; i < count; ++i) {
        const Key& k = g_edit.keys[i];
        frames[i] = std::uint32_t(k.frame);
        const bool selected = g_edit.selected.count(frames[i]) != 0;
        const double f = px + (k.frame - px) * sx + dx;
        if (selected && i > 0 && f != k.frame) moving.push_back({f, i});  // the first key stays at its frame
        else used.insert(frames[i]);
        if (!selected) continue;
        const double v = py + (k.v[c] - py) * sy + dy;
        if (std::fabs(v - k.v[c]) < 1e-9) continue;
        auto& key = m->boneKeys[g_edit.slots[i]];
        if (c < 3) {
            key.position[c] = float(v);
        } else {
            double e[3] = {k.v[3], k.v[4], k.v[5]};
            e[c - 3] = v;
            ToQuat(e, key.rotation);
        }
    }
    std::sort(moving.begin(), moving.end());
    for (const auto& item : moving) {  // two keys never share a frame: take the nearest free one
        const long wanted = item.first < 1 ? 1 : long(item.first + 0.5);
        long f = wanted;
        for (long n = 1; f < 1 || used.count(std::uint32_t(f)); ++n) f = wanted + (n % 2 ? (n + 1) / 2 : -(n / 2));
        frames[item.second] = std::uint32_t(f);
        used.insert(std::uint32_t(f));
    }
    // Handles go with their keys
    HandleMap handles = g_edit.handles;
    for (size_t i = 0; i < count; ++i) handles.erase(g_bone + "\t" + std::to_string(std::uint32_t(g_edit.keys[i].frame)));
    for (const auto f : frames) handles.erase(g_bone + "\t" + std::to_string(f));
    g_selected.clear();
    for (size_t i = 0; i < count; ++i) {
        const auto old = g_edit.handles.find(g_bone + "\t" + std::to_string(std::uint32_t(g_edit.keys[i].frame)));
        if (old != g_edit.handles.end()) handles[g_bone + "\t" + std::to_string(frames[i])] = old->second;
        if (g_edit.selected.count(std::uint32_t(g_edit.keys[i].frame))) g_selected.insert(frames[i]);
    }
    SetBoneHandles(g_bone, handles);
    // Put the bone's key chain back in frame order
    std::vector<std::pair<std::uint32_t, std::uint32_t>> order;
    for (size_t i = 0; i < count; ++i) {
        m->boneKeys[g_edit.slots[i]].frame = frames[i];
        order.push_back({frames[i], g_edit.slots[i]});
    }
    std::sort(order.begin(), order.end());
    for (size_t i = 0; i < count; ++i) {
        auto& key = m->boneKeys[order[i].second];
        if (i) key.previous = order[i - 1].second;
        key.next = i + 1 < count ? order[i + 1].second : 0;
    }
    Changed(h);
    PanelPaint(g_Block);  // timeline diamonds follow while dragging
}
static void Modal(HWND h) {
    const double unitX = (g_x1 - g_x0) / (g_plot.right - g_plot.left);
    const double unitY = (g_y1 - g_y0) / (g_plot.bottom - g_plot.top);
    if (g_op == Op::Grab) {
        const double dx = g_axis == 2 ? 0 : std::floor((g_mouse.x - g_start.x) * unitX + 0.5);
        const double dy = g_axis == 1 ? 0 : (g_start.y - g_mouse.y) * unitY;
        Transform(h, 0, 0, 1, 1, dx, dy);
        return;
    }
    // Scale around the middle of the selection
    double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
    for (const Key& k : g_edit.keys) {
        if (!g_edit.selected.count(std::uint32_t(k.frame))) continue;
        x0 = (std::min)(x0, k.frame); x1 = (std::max)(x1, k.frame);
        y0 = (std::min)(y0, k.v[g_channel]); y1 = (std::max)(y1, k.v[g_channel]);
    }
    const double px = (x0 + x1) / 2, py = (y0 + y1) / 2;
    const double ax = g_start.x - PX(px), ay = g_start.y - PY(py);
    const double bx = g_mouse.x - PX(px), by = g_mouse.y - PY(py);
    const auto ratio = [](double now, double then) { return now / (std::fabs(then) < 20 ? (then < 0 ? -20 : 20) : then); };
    double sx = std::sqrt(bx * bx + by * by) / (std::max)(20.0, std::sqrt(ax * ax + ay * ay)), sy = sx;
    if (g_axis == 1) { sx = ratio(bx, ax); sy = 1; }
    if (g_axis == 2) { sy = ratio(by, ay); sx = 1; }
    Transform(h, px, py, sx, sy, 0, 0);
}
static void StartModal(HWND h, Op op, bool holding) {
    if (g_selected.empty() || !BeginEdit()) return;
    g_op = op;
    g_axis = 0;
    g_holding = holding;
    if (!holding) g_start = g_mouse;  // keyboard G/S measure from where the pointer is
    SetCapture(h);
    Redraw(h);
}
static Handle& HandleAt(std::uint32_t frame) { return g_handles[g_bone + "\t" + std::to_string(frame)]; }
static void SetType(HWND h, int id) {
    if (!g_on || g_selected.empty() || !BeginEdit()) return;
    const int c = g_channel;
    for (size_t i = 0; i < g_keys.size(); ++i) {
        if (!Selected(i)) continue;
        double speed[2] = {0, 0}, length[2] = {kAuto, kAuto};  // the handles as they look now
        for (int n = 0; n < 2; ++n) {
            const int side = n ? 1 : -1;
            if ((side < 0 && i == 0) || (side > 0 && i + 1 == g_keys.size())) continue;
            double x, y;
            HandlePoint(g_keys, i, c, side, x, y);
            const double len = std::fabs(x - g_keys[i].frame);
            if (len > 0) { speed[n] = (y - g_keys[i].v[c]) / (side * len); length[n] = len; }
        }
        Handle& e = HandleAt(std::uint32_t(g_keys[i].frame));
        e.a[c] = e.b[c] = kAuto;
        e.l[c] = e.r[c] = kAuto;
        if (id == kAutoType) e.mode[c] = kModeAuto;
        if (id == kVectorType) e.mode[c] = kModeVector;
        if (id == kStepType) e.mode[c] = kModeStep;
        if (id == kFlatType) { e.mode[c] = kModeAligned; e.l[c] = e.r[c] = 0; }
        if (id == kAlignedType || id == kFreeType) {
            e.mode[c] = id == kFreeType ? kModeFree : kModeAligned;
            e.a[c] = float(length[0]); e.b[c] = float(length[1]);
            e.l[c] = float(speed[0]); e.r[c] = float(speed[1]);
            if (i == 0) e.l[c] = e.r[c];
            if (i + 1 == g_keys.size()) e.r[c] = e.l[c];
            if (id == kAlignedType) e.l[c] = e.r[c] = (e.l[c] + e.r[c]) / 2;
        }
    }
    CommitEdit(h);
}
static void DragHandle(HWND h) {
    if (!EditStillValid()) { CancelEdit(h); return; }
    size_t i = 0;
    while (i < g_keys.size() && std::uint32_t(g_keys[i].frame) != g_active) ++i;
    if (i >= g_keys.size()) return;
    const int c = g_channel, other = int(i) + g_side;
    if (other < 0 || other >= int(g_keys.size())) return;
    const double gap = std::fabs(g_keys[other].frame - g_keys[i].frame);
    double len = g_side * (FrameAt(g_mouse.x) - g_keys[i].frame);
    len = len < 0.5 ? 0.5 : (len > gap ? gap : len);
    const float speed = float((ValueAt(g_mouse.y) - g_keys[i].v[c]) / (g_side * len));
    Handle& e = HandleAt(g_active);
    if (e.mode[c] == kModeAuto) { e.mode[c] = kModeAligned; e.l[c] = e.r[c] = speed; e.a[c] = e.b[c] = kAuto; }
    if (e.mode[c] == kModeVector) {  // keep the other side pointing at its key
        double x, y;
        HandlePoint(g_keys, i, c, -g_side, x, y);
        const double n = std::fabs(x - g_keys[i].frame);
        if (n > 0) (g_side < 0 ? e.r[c] : e.l[c]) = float((y - g_keys[i].v[c]) / (-g_side * n));
        e.mode[c] = kModeFree;
    }
    if (g_side < 0) { e.a[c] = float(len); e.l[c] = speed; if (e.mode[c] == kModeAligned) e.r[c] = speed; }
    else { e.b[c] = float(len); e.r[c] = speed; if (e.mode[c] == kModeAligned) e.l[c] = speed; }
    Changed(h);
}
static void History(HWND h, int button) {
    if (g_Block->PlaybackActive()) return;
    editor::ApplyHistory(*g_Block, static_cast<HWND>(g_Block->MainWindow()), button, editor::HistorySource::Shortcut);
    g_enabled.clear();
    PostViewRefresh(g_Block);  // undo / redo already set the pose
    Redraw(h);
}
static void TypeMenu(HWND h) {
    HMENU menu = CreatePopupMenu();
    for (int t = 0; t < 6; ++t) AppendMenuW(menu, MF_STRING, kAutoType + t, kTypes[t]);
    POINT p = g_mouse;
    ClientToScreen(h, &p);
    const int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, h, nullptr);
    DestroyMenu(menu);
    if (id) SetType(h, id);
}

// ---- mouse and keyboard ----
// Moves the program to the frame under the mouse
static void Scrub(HWND h, int mx) {
    if (g_Block->PlaybackActive() || g_plot.right <= g_plot.left) return;
    const double at = FrameAt(mx);
    const int frame = at < 0 ? 0 : int(at + 0.5);
    if (frame == g_Block->CurrentFrame()) return;
    JumpToFrame(*g_Block, frame);
    g_Block->MessageSeen() = 1;
    g_enabled.clear();
    g_frame = frame;
    RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}
static void StartScrub(HWND h, int mx) {
    g_op = Op::Playhead;
    SetCapture(h);
    Scrub(h, mx);
}
static bool Hit(int mx, int my, double f, double v) {
    const int dx = mx - PX(f), dy = my - PY(v);
    return dx * dx + dy * dy <= 144;
}
static void Press(HWND h, int mx, int my, bool shift) {
    if (g_op == Op::Grab || g_op == Op::Scale) { CommitEdit(h); return; }
    if (g_op != Op::None) return;
    for (const auto& b : g_buttons) {
        if (mx < b.r.left || mx >= b.r.right || my < b.r.top || my >= b.r.bottom) continue;
        if (b.id < 6) { g_channel = b.id; g_fit = true; Redraw(h); }
        else if (b.id == kSmooth) {
            if (!g_smoothBones.erase(g_bone)) g_smoothBones.insert(g_bone);
            Save();
            Changed(h);
        } else SetType(h, b.id);
        return;
    }
    if (g_keys.size() < 2) return;
    g_start = g_mouse = {mx, my};
    // The frame numbers under the graph work like a timeline
    if (my >= g_plot.bottom && my < g_plot.bottom + 20) { StartScrub(h, mx); return; }
    if (!g_boxArmed) {
        for (size_t i = 0; g_on && i < g_keys.size(); ++i) {
            if (!Selected(i)) continue;
            for (int side = -1; side <= 1; side += 2) {
                if (!HasHandle(i, side)) continue;
                double x, y;
                HandlePoint(g_keys, i, g_channel, side, x, y);
                if (!Hit(mx, my, x, y) || !BeginEdit()) continue;
                g_op = Op::Handle;
                g_side = side;
                g_active = std::uint32_t(g_keys[i].frame);
                SetCapture(h);
                return;
            }
        }
        for (size_t i = 0; i < g_keys.size(); ++i) {
            if (!Hit(mx, my, g_keys[i].frame, g_keys[i].v[g_channel])) continue;
            const auto frame = std::uint32_t(g_keys[i].frame);
            if (shift) {
                if (!g_selected.erase(frame)) g_selected.insert(frame);
            } else {
                if (!Selected(i)) { g_selected.clear(); g_selected.insert(frame); }
                g_op = Op::Press;  // becomes a move once the mouse travels
                SetCapture(h);
            }
            Redraw(h);
            return;
        }
    }
    if (!g_boxArmed && my >= g_plot.top && std::abs(mx - PX(g_Block->CurrentFrame())) <= 5) {
        StartScrub(h, mx);  // grabbed the blue line
        return;
    }
    g_boxArmed = false;
    if (!shift) g_selected.clear();
    g_op = Op::Box;
    SetCapture(h);
    Redraw(h);
}
static void Move(HWND h, int mx, int my) {
    const POINT last = g_mouse;
    g_mouse = {mx, my};
    if (g_op == Op::Press && (std::abs(mx - g_start.x) > 3 || std::abs(my - g_start.y) > 3)) {
        g_op = Op::None;
        ReleaseCapture();
        StartModal(h, Op::Grab, true);
    }
    if (g_op == Op::Grab || g_op == Op::Scale) Modal(h);
    else if (g_op == Op::Handle) DragHandle(h);
    else if (g_op == Op::Box) Redraw(h);
    else if (g_op == Op::Playhead) Scrub(h, mx);
    else if (g_op == Op::Pan && g_plot.right > g_plot.left && g_plot.bottom > g_plot.top) {
        const double dx = (mx - last.x) * (g_x1 - g_x0) / (g_plot.right - g_plot.left);
        const double dy = (my - last.y) * (g_y1 - g_y0) / (g_plot.bottom - g_plot.top);
        g_x0 -= dx; g_x1 -= dx;
        g_y0 += dy; g_y1 += dy;
        Redraw(h);
    }
}
static void Release(HWND h) {
    if (g_op == Op::Handle || (g_op == Op::Grab && g_holding)) CommitEdit(h);
    else if (g_op == Op::Press || g_op == Op::Playhead) { g_op = Op::None; ReleaseCapture(); }
    else if (g_op == Op::Box) {
        const int x0 = (std::min)(g_start.x, g_mouse.x), x1 = (std::max)(g_start.x, g_mouse.x);
        const int y0 = (std::min)(g_start.y, g_mouse.y), y1 = (std::max)(g_start.y, g_mouse.y);
        for (const Key& k : g_keys) {
            const int x = PX(k.frame), y = PY(k.v[g_channel]);
            if (x >= x0 - 3 && x <= x1 + 3 && y >= y0 - 3 && y <= y1 + 3) g_selected.insert(std::uint32_t(k.frame));
        }
        g_op = Op::None;
        ReleaseCapture();
        Redraw(h);
    }
}
static void KeyPress(HWND h, WPARAM key) {
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    const bool alt = GetKeyState(VK_MENU) < 0;
    if (g_op == Op::Grab || g_op == Op::Scale) {
        if (key == VK_ESCAPE) CancelEdit(h);
        else if (key == VK_RETURN || key == VK_SPACE) CommitEdit(h);
        else if (key == 'X' || key == 'Y') { const int axis = key == 'X' ? 1 : 2; g_axis = g_axis == axis ? 0 : axis; Modal(h); }
        else if (key == 'G' || key == 'S') { g_op = key == 'G' ? Op::Grab : Op::Scale; Modal(h); }
        return;
    }
    if (g_op != Op::None) { if (key == VK_ESCAPE && g_op == Op::Handle) CancelEdit(h); return; }
    if (ctrl) {
        if (key == 'Z' && !shift) History(h, panel::kUndoButton);
        else if (key == 'X' || key == 'Y' || (key == 'Z' && shift)) History(h, panel::kRedoButton);
        return;
    }
    if (key == VK_SPACE) {
        HWND main = static_cast<HWND>(g_Block->MainWindow());
        CheckDlgButton(main, panel::kPlayButton, g_Block->PlaybackActive() ? BST_UNCHECKED : BST_CHECKED);
        SendMessageA(main, WM_COMMAND, panel::kPlayButton, reinterpret_cast<LPARAM>(GetDlgItem(main, panel::kPlayButton)));
        SetFocus(h);
    }
    else if (key == 'G') StartModal(h, Op::Grab, false);
    else if (key == 'S') StartModal(h, Op::Scale, false);
    else if (key == 'B') { g_boxArmed = true; Redraw(h); }
    else if (key == VK_ESCAPE) { g_boxArmed = false; Redraw(h); }
    else if (key == 'A') {
        g_selected.clear();
        if (!alt) for (const Key& k : g_keys) g_selected.insert(std::uint32_t(k.frame));
        Redraw(h);
    }
    else if (key == 'V') TypeMenu(h);
    else if (key == 'F' || key == VK_HOME) { g_fit = true; Redraw(h); }
}
static LRESULT CALLBACK GraphProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    const int mx = static_cast<short>(LOWORD(l)), my = static_cast<short>(HIWORD(l));
    switch (msg) {
    case WM_SIZE:  // no work while minimized
        if (w == SIZE_MINIMIZED) KillTimer(h, 1);
        else if (g_wnd) { g_signature = 0; SetTimer(h, 1, 200, nullptr); Refresh(h); }
        return 0;
    case WM_TIMER: g_enabled.clear(); if (g_op == Op::None) Refresh(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        if (g_dc) BitBlt(dc, 0, 0, r.right, r.bottom, g_dc, 0, 0, SRCCOPY);
        if (g_keys.size() > 1 && g_frame >= g_x0 && g_frame <= g_x1)
            Line(dc, PX(g_frame), g_plot.top, PX(g_frame), g_plot.bottom, RGB(74, 144, 255), 2);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: if (g_op == Op::None) Refresh(h); SetFocus(h); Press(h, mx, my, (w & MK_SHIFT) != 0); return 0;
    case WM_LBUTTONUP: Release(h); return 0;
    case WM_MBUTTONDOWN:
    case WM_RBUTTONDOWN:
        SetFocus(h);
        if (g_op == Op::Grab || g_op == Op::Scale || g_op == Op::Handle) { if (msg == WM_RBUTTONDOWN) CancelEdit(h); }
        else if (g_op == Op::None) { g_op = Op::Pan; g_mouse = {mx, my}; SetCapture(h); }
        return 0;
    case WM_MBUTTONUP:
    case WM_RBUTTONUP: if (g_op == Op::Pan) { g_op = Op::None; ReleaseCapture(); } return 0;
    case WM_MOUSEMOVE: {
        // Keys act on the window under the mouse, as in Blender
        if (GetFocus() != h && GetActiveWindow() && IsWindowEnabled(GetWindow(h, GW_OWNER))) {
            char name[16] = {};
            GetClassNameA(GetFocus(), name, sizeof(name));
            if (lstrcmpiA(name, "Edit") && lstrcmpiA(name, "ComboBox")) SetFocus(h);
        }
        if (!g_tracking) {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, h, 0};
            g_tracking = TrackMouseEvent(&track) != 0;
        }
        Move(h, mx, my);
        return 0;
    }
    case WM_MOUSELEAVE:
        g_tracking = false;
        if (g_op == Op::None && GetFocus() == h) SetFocus(GetWindow(h, GW_OWNER));
        return 0;
    case WM_CAPTURECHANGED:  // another window took the mouse away
        if (reinterpret_cast<HWND>(l) != h && g_op != Op::None) {
            if (g_op == Op::Grab || g_op == Op::Scale || g_op == Op::Handle) CancelEdit(h);
            else g_op = Op::None;
        }
        return 0;
    case WM_KEYDOWN: Refresh(h); KeyPress(h, w); return 0;
    case WM_SYSKEYDOWN:
        if (w == 'A') { KeyPress(h, w); return 0; }
        break;
    case WM_SYSCOMMAND:  // Alt on its own would otherwise grab the keyboard for the window menu
        if ((w & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_SYSCHAR:
        if (w == 'a' || w == 'A') return 0;  // no beep for Alt+A
        break;
    case WM_MOUSEWHEEL: {
        POINT p = {mx, my};
        ScreenToClient(h, &p);
        const double width = g_plot.right - g_plot.left, height = g_plot.bottom - g_plot.top;
        if (width <= 0 || height <= 0 || g_op != Op::None) return 0;
        const double k = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 0.8 : 1.25;
        if (!(GET_KEYSTATE_WPARAM(w) & MK_SHIFT) && (g_x1 - g_x0) * k >= 4) {
            const double at = FrameAt(p.x);
            g_x0 = at + (g_x0 - at) * k;
            g_x1 = at + (g_x1 - at) * k;
        }
        if (!(GET_KEYSTATE_WPARAM(w) & MK_CONTROL) && (g_y1 - g_y0) * k >= 0.01) {
            const double at = ValueAt(p.y);
            g_y0 = at + (g_y0 - at) * k;
            g_y1 = at + (g_y1 - at) * k;
        }
        Redraw(h);
        return 0;
    }
    case WM_CLOSE:
        if (g_op == Op::Grab || g_op == Op::Scale || g_op == Op::Handle) CancelEdit(h);
        KillTimer(h, 1);
        ShowWindow(h, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
static void OpenGraph(HWND owner) {
    if (!g_wnd) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = GraphProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"SmoothGraph";
        RegisterClassW(&wc);
        g_wnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Graph editor",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME,
                                80, 80, 640, 440, owner, nullptr, wc.hInstance, nullptr);
        if (!g_wnd) return;
    }
    ShowWindow(g_wnd, IsIconic(g_wnd) ? SW_RESTORE : SW_SHOW);
    g_signature = 0;
    Refresh(g_wnd);
    SetTimer(g_wnd, 1, 200, nullptr);
    SetFocus(owner);
}
static LRESULT CALLBACK MenuProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_COMMAND && !l && LOWORD(w) == 0x7A11) { OpenGraph(h); return 0; }
    if (msg == WM_TIMER && w == 0x7A12) { if (g_Block) SmoothRuler(*g_Block); return 0; }
    return DefSubclassProc(h, msg, w, l);
}
static void EnsureCurveWindow() {
    static bool done = false;
    if (done || !g_Block) return;
    HWND main = static_cast<HWND>(g_Block->MainWindow());
    if (!main || !GetMenu(main)) return;
    done = true;
    Load();
    g_smoothHistoryHook = OnHistory;
    HMENU sub = CreatePopupMenu();
    AppendMenuW(sub, MF_STRING, 0x7A11, L"Graph editor");
    AppendMenuW(GetMenu(main), MF_POPUP, reinterpret_cast<UINT_PTR>(sub), L"Smooth");
    DrawMenuBar(main);
    SetWindowSubclass(main, MenuProc, 1, 0);
    SetTimer(main, 0x7A12, 15, nullptr);  // dragging the frame numbers
    OpenGraph(main);
}

// ---- playback ----
static bool SmoothBone(mdl::ModelRecord& model, int boneIndex, std::uint32_t keyIndex, double frame, bool move) {
    if (g_smoothBones.empty()) return false;
    auto& bone = model.boneTable[boneIndex];
    auto found = g_enabled.find(&bone);
    if (found == g_enabled.end())
        found = g_enabled.emplace(&bone, g_smoothBones.count(BoneId(model, boneIndex)) != 0).first;
    if (!found->second) return false;
    const auto keys = Keys(model, boneIndex, nullptr);
    const double end = model.boneKeys[keyIndex].frame;
    size_t i = 0;
    while (i + 1 < keys.size() && keys[i + 1].frame < end) ++i;
    if (i + 1 >= keys.size()) return false;
    double e[3];
    for (int c = 0; c < 3; ++c) e[c] = Value(keys, i, c + 3, frame);
    ToQuat(e, bone.rotQuat);
    if (move)
        for (int c = 0; c < 3; ++c) bone.trans[c] = float(Value(keys, i, c, frame));
    return true;
}
