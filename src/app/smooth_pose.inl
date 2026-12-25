// Blender-style posing in the 3D view.
// Included at the end of frame_modes_bone.cpp, so it can use the program's own
// move and rotate maths.
//
// G move, R rotate (mouse over the 3D view, a bone selected)
// X / Y / Z = lock to the world axis, press again = bone's own axis, again = free
// Shift = slow.  Click, Enter or Space = accept and key.  Esc or right click = cancel.

namespace {

struct PoseSave {
    float trans[3], rot[4], matInit[16], matWorld[16];
    unsigned char moved;
};

struct PoseOp {
    mdl::ModelRecord* model = nullptr;  // null = not posing
    int bone = 0, frame = 0;
    bool rotate = false, local = false;
    int axis = -1;                  // -1 free, 0..2 = X, Y, Z
    std::vector<int> bones;         // the selected bones
    std::vector<PoseSave> start;    // how they were before, same order
    Vector right{}, up{}, view{};   // screen directions in the scene
    Vector scene[2][3]{};           // [world/local][axis] in the scene
    Vector spin[2][3]{}, spinView{};  // the same axes as the rotation code wants them
    float unitX = 0, unitY = 0;     // scene distance per pixel
    double x = 0, y = 0, angle = 0, lastAngle = 0;
    POINT last{};
    char title[512]{};
};

PoseOp g_pose;
bool g_poseDrain = false;  // wait for the mouse buttons after accept / cancel

bool Down(int key) { return (GetKeyState(key) & 0x8000) != 0; }
bool MouseDown() { return Down(VK_LBUTTON) || Down(VK_RBUTTON) || Down(VK_MBUTTON); }

HWND PoseWindow(MMDApp& app) {
    return app.FloatingWindow() ? app.FloatingWindow() : app.state.hwnd;
}

POINT PoseCursor(MMDApp& app) {
    POINT p{};
    GetCursorPos(&p);
    ScreenToClient(PoseWindow(app), &p);
    return p;
}

double PointerAngle(MMDApp& app, const POINT& p) {
    const auto& bone = g_pose.model->boneTable[g_pose.bone];
    return std::atan2(double(p.x - bone.screenX), double(p.y - bone.screenY));
}

void PoseTitle(MMDApp& app) {
    static const char* names[] = {"X", "Y", "Z"};
    std::string text = g_pose.rotate ? "ROTATE" : "MOVE";
    if (g_pose.axis >= 0)
        text += std::string(" - ") + names[g_pose.axis] + (g_pose.local ? " (bone axis)" : " (world axis)");
    text += "   |  X Y Z = lock axis, Shift = slow, click = accept + key, Esc = cancel";
    SetWindowTextA(PoseWindow(app), text.c_str());
}

void RestorePoseStart() {
    for (std::size_t n = 0; n < g_pose.bones.size(); ++n) {
        const int i = g_pose.bones[n];
        auto& bone = g_pose.model->boneTable[i];
        const auto& s = g_pose.start[n];
        std::memcpy(bone.trans, s.trans, sizeof s.trans);
        std::memcpy(bone.rotQuat, s.rot, sizeof s.rot);
        std::memcpy(bone.matInit, s.matInit, sizeof s.matInit);
        std::memcpy(bone.matWorld, s.matWorld, sizeof s.matWorld);
        if (g_pose.model->bonePhysicsState)
            g_pose.model->bonePhysicsState[i] = s.moved;
    }
}

// Always works from the starting pose, so moving the mouse back undoes the change.
void ApplyPose(MMDApp& app) {
    auto& model = *g_pose.model;
    RestorePoseStart();
    const int space = g_pose.local ? 1 : 0, axis = g_pose.axis;
    if (g_pose.rotate) {
        if (g_pose.angle != 0) {
            const auto& active = model.boneTable[g_pose.bone];
            Vector spin = g_pose.spinView;
            double sign = 1;
            float fixed[3];
            if (mdl::HasFixedRotationAxis(active)) {  // twist bones have only one axis
                if (!mdl::GetFixedRotationAxis(model, active, fixed))
                    return;
                spin = {fixed[0], fixed[1], fixed[2]};
            } else if (axis >= 0) {
                spin = g_pose.spin[space][axis];
                float facing = 0;  // turn the way the mouse turns, seen from the camera
                for (int i = 0; i < 3; ++i)
                    facing += g_pose.scene[space][axis][i] * g_pose.view[i];
                sign = facing < 0 ? -1 : 1;
            }
            // The program's rotation takes half the angle.
            RotateSelection(model, spin, static_cast<float>(sign * g_pose.angle * 0.5));
        }
    } else if (g_pose.x != 0 || g_pose.y != 0) {
        const float h = static_cast<float>(g_pose.x) * g_pose.unitX;
        const float v = static_cast<float>(-g_pose.y) * g_pose.unitY;
        Vector world{};
        if (axis < 0) {
            for (int i = 0; i < 3; ++i)
                world[i] = g_pose.right[i] * h + g_pose.up[i] * v;
        } else {
            const Vector& a = g_pose.scene[space][axis];
            float r = 0, u = 0;
            for (int i = 0; i < 3; ++i) {
                r += a[i] * g_pose.right[i];
                u += a[i] * g_pose.up[i];
            }
            const float length = r * r + u * u;
            // An axis pointing at the camera is moved with mouse up / down.
            const float distance = length > 0.1f ? (h * r + v * u) / length : v;
            for (int i = 0; i < 3; ++i)
                world[i] = a[i] * distance;
        }
        TranslateSelection(model, world);
    }
}

void EndPose(MMDApp& app) {
    SetWindowTextA(PoseWindow(app), g_pose.title);
    if (GetCapture() == PoseWindow(app))
        ReleaseCapture();
    g_pose = PoseOp();
    g_poseDrain = true;
    PostViewRefresh(&app);
}

void CancelPose(MMDApp& app) {
    RestorePoseStart();
    EndPose(app);
}

// Keys the bones that changed, as ONE undo step (Ctrl+Z undoes pose and key).
void AcceptPose(MMDApp& app) {
    auto* model = g_pose.model;
    std::vector<std::size_t> changed;
    for (std::size_t n = 0; n < g_pose.bones.size(); ++n) {
        const auto& bone = model->boneTable[g_pose.bones[n]];
        const auto& s = g_pose.start[n];
        if (std::memcmp(bone.trans, s.trans, sizeof s.trans) != 0 ||
            std::memcmp(bone.rotQuat, s.rot, sizeof s.rot) != 0)
            changed.push_back(n);
    }
    if (!changed.empty()) {
        unsigned char* const selection = model->boneSelection;
        const std::vector<unsigned char> before(selection, selection + model->boneCount);
        std::fill_n(selection, model->boneCount, static_cast<unsigned char>(0));
        for (const auto n : changed)
            selection[g_pose.bones[n]] = 1;
        app.SceneModified() = 1;
        RegisterSelectedBoneKeys(model, app.CurrentFrame(), app.PlaybackPhysicsMode());
        std::copy(before.begin(), before.end(), selection);
        for (const auto n : changed) {
            const auto& s = g_pose.start[n];
            SmoothSetUndoPose(*model, g_pose.bones[n], s.trans, s.rot, s.moved);
        }
        if (app.LastRegisteredFrame() < model->maxFrame)
            app.LastRegisteredFrame() = model->maxFrame;
        PanelPaint(&app);
        SelectionReeval(&app);
    }
    EndPose(app);
}

bool StartPose(MMDApp& app, bool rotate) {
    if (app.CameraMode() || app.PlaybackActive() || app.FrameStepPlayback() ||
        app.FrameCopyOrPhysicsDialog() || app.InteractionDragMode() != Drag::None || MouseDown() ||
        Down(VK_SHIFT) || Down(VK_CONTROL) || Down(VK_MENU))
        return false;
    KeyboardInputContext input{};
    input.focus = GetFocus();
    char name[32] = {};
    GetClassNameA(input.focus, name, sizeof(name));
    if (!input.HasFocus(app) || lstrcmpiA(name, "Edit") == 0 || lstrcmpiA(name, "ComboBox") == 0)
        return false;
    auto* model = app.SelectedModel();
    if (!HasActiveBone(model) || !model->boneSelection || !(model->boneSelection[model->selectedBone] & 1))
        return false;
    if (rotate ? !RotationEnabled(app.state.boneAxisRows) : !TranslationEnabled(app.state.boneAxisRows))
        return false;
    const auto* renderer = app.Renderer();
    if (!renderer || !renderer->screenWidth || !renderer->screenHeight || !app.RenderHeight() ||
        !renderer->viewScale)
        return false;

    PoseOp op;
    op.model = model;
    op.bone = model->selectedBone;
    op.frame = app.CurrentFrame();
    op.rotate = rotate;
    for (unsigned i = 0; i < model->boneCount; ++i) {
        if (!(model->boneSelection[i] & 1))
            continue;
        const auto& bone = model->boneTable[i];
        PoseSave s;
        std::memcpy(s.trans, bone.trans, sizeof s.trans);
        std::memcpy(s.rot, bone.rotQuat, sizeof s.rot);
        std::memcpy(s.matInit, bone.matInit, sizeof s.matInit);
        std::memcpy(s.matWorld, bone.matWorld, sizeof s.matWorld);
        s.moved = model->bonePhysicsState ? model->bonePhysicsState[i] : 0;
        op.bones.push_back(static_cast<int>(i));
        op.start.push_back(s);
    }

    const float pitch = -app.CameraPitch(), yaw = -app.CameraYaw();
    op.right = {Cos(app.CameraYaw()), 0, Sin(app.CameraYaw())};
    op.up = {Sin(yaw) * Sin(pitch), Cos(pitch), Cos(yaw) * Sin(pitch)};
    op.view = {Sin(yaw) * Cos(pitch), -Sin(pitch), Cos(yaw) * Cos(pitch)};

    const auto& active = model->boneTable[op.bone];
    op.spinView = ToBone(active, op.view);
    for (int a = 0; a < 3; ++a) {
        op.scene[0][a] = {};
        op.scene[0][a][a] = 1;
        op.spin[0][a] = {active.matWorld[a], active.matWorld[4 + a], active.matWorld[8 + a]};
        const Vector own = LocalAxisInWorld(*model, a, 1);
        op.scene[1][a] = Normalize(own);
        op.spin[1][a] = Normalize(ToBone(active, own));
    }

    // Same screen-to-scene scale as the program's own move handles.
    const bool perspective = app.CameraPerspective() != 0;
    const float depth = static_cast<float>(app.state.selectedClipW);
    float common = depth / renderer->viewScale;
    if (perspective)
        common *= -app.CameraDistance();
    op.unitX = common / renderer->screenWidth * app.RenderWidth() / app.RenderHeight() *
               (perspective ? 0.9f : 1.0f);
    op.unitY = common / renderer->screenHeight * (perspective ? 0.95f : 1.05f);

    GetWindowTextA(PoseWindow(app), op.title, sizeof(op.title));
    g_pose = op;
    g_pose.last = PoseCursor(app);
    g_pose.lastAngle = PointerAngle(app, g_pose.last);
    SetCapture(PoseWindow(app));  // keeps the graph editor from taking the keys
    PoseTitle(app);
    return true;
}

}  // namespace

// Called once per frame. True = posing has the mouse and keyboard.
bool SmoothPose(MMDApp* app) {
    static const int keys[] = {'G', 'R', 'X', 'Y', 'Z', VK_RETURN, VK_SPACE, VK_ESCAPE,
                               VK_LBUTTON, VK_RBUTTON};
    static bool was[10] = {};
    bool hit[10];
    for (int i = 0; i < 10; ++i) {
        const bool down = Down(keys[i]);
        hit[i] = down && !was[i];
        was[i] = down;
    }

    if (g_poseDrain) {
        if (MouseDown())
            return true;
        g_poseDrain = false;
    }
    if (!g_pose.model) {
        if (hit[0] || hit[1])
            return StartPose(*app, hit[1]);
        return false;
    }

    // Something else changed the scene: stop without touching it.
    if (app->SelectedModel() != g_pose.model || g_pose.model->selectedBone != g_pose.bone ||
        app->CurrentFrame() != g_pose.frame || app->CameraMode() || app->PlaybackActive()) {
        EndPose(*app);
        return true;
    }
    if (!GetActiveWindow() || hit[7] || hit[9]) {  // switched programs, Esc, right click
        CancelPose(*app);
        return true;
    }
    if (hit[5] || hit[6] || hit[8]) {  // Enter, Space, click
        AcceptPose(*app);
        return true;
    }

    bool changed = false;
    if (hit[0] || hit[1]) {  // switch between move and rotate
        const bool rotate = hit[1];
        if (rotate ? RotationEnabled(app->state.boneAxisRows) : TranslationEnabled(app->state.boneAxisRows)) {
            g_pose.rotate = rotate;
            g_pose.x = g_pose.y = g_pose.angle = 0;  // start over in the new mode
            changed = true;
        }
    }
    for (int a = 0; a < 3; ++a) {
        if (!hit[2 + a])
            continue;
        if (g_pose.axis != a) { g_pose.axis = a; g_pose.local = false; }
        else if (!g_pose.local) g_pose.local = true;
        else g_pose.axis = -1;
        changed = true;
    }

    if (GetCapture() != PoseWindow(*app) && !MouseDown())
        SetCapture(PoseWindow(*app));
    const POINT p = PoseCursor(*app);
    if (p.x != g_pose.last.x || p.y != g_pose.last.y) {
        const double slow = Down(VK_SHIFT) ? 0.1 : 1;
        g_pose.x += (p.x - g_pose.last.x) * slow;
        g_pose.y += (p.y - g_pose.last.y) * slow;
        const double angle = PointerAngle(*app, p);
        double step = angle - g_pose.lastAngle;
        const double turn = 6.283185307179586;
        step -= turn * std::floor((step + turn / 2) / turn);
        g_pose.angle += step * slow;
        g_pose.lastAngle = angle;
        g_pose.last = p;
        changed = true;
    }
    if (changed) {
        ApplyPose(*app);
        PoseTitle(*app);
        PostViewRefresh(app);
    }
    return true;
}
