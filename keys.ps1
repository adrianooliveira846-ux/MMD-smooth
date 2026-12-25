# Adds Blender-style timeline keys to MikuDanceStudio and rebuilds it.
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
diff --git a/src/app/key_ladder.cpp b/src/app/key_ladder.cpp
index c50a9bb..dd441c1 100644
--- a/src/app/key_ladder.cpp
+++ b/src/app/key_ladder.cpp
@@ -42,6 +42,15 @@ void SetBoneTool(MMDApp& app, ViewportEditMode mode) {
     app.EditMode() = mode;
 }
 
+// True unless the user is typing in a box or list, or another window is active.
+bool TimelineKeysAllowed(MMDApp& app, const KeyboardInputContext& input) {
+    if (!input.HasFocus(app))
+        return false;
+    char name[32] = {};
+    GetClassNameA(input.focus, name, sizeof(name));
+    return lstrcmpiA(name, "Edit") != 0 && lstrcmpiA(name, "ComboBox") != 0;
+}
+
 } // namespace
 
 void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
@@ -82,7 +91,7 @@ void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
     if (input.focus == main && input.focusNotInPanelEdit) {
         if (pressed(LetterKey::H) && !app->CameraMode() && !app->PlaybackActive())
             command(MDS_CMD_REGISTER_ALL_MORPH_FRAMES);
-        if (pressed(LetterKey::I) && !app->PlaybackActive())
+        if (pressed(LetterKey::I) && app->ShiftModifierActive() && !app->PlaybackActive())
             InsertBoneCameraFrameLine(app);
         if (pressed(LetterKey::K) && !app->PlaybackActive())
             DeleteBoneCameraFrameLine(app);
@@ -91,6 +100,18 @@ void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
         if (pressed(LetterKey::J) && !app->PlaybackActive())
             DeleteFacialLightFrameLine(app);
     }
+    // I keys the selected bones.
+    if (pressed(LetterKey::I) && !app->ShiftModifierActive() && !app->CtrlModifierActive() &&
+        !app->CameraMode() && !app->PlaybackActive() && TimelineKeysAllowed(*app, input))
+        command(panel::kRegisterFrameButton);
+    // Space plays and pauses.
+    if (state.spaceKeyState == key::Pressed && !app->FrameStepPlayback() &&
+        TimelineKeysAllowed(*app, input)) {
+        CheckDlgButton(main, panel::kPlayButton,
+                       app->PlaybackActive() ? BST_UNCHECKED : BST_CHECKED);
+        command(panel::kPlayButton);
+        SetFocus(main);
+    }
     PumpTabCycle(app, input);
     PumpFullscreenKeys(app, input);
 
@@ -138,11 +159,11 @@ void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
         }
         if (state.enterKeyState == key::Pressed && state.menuKeyState != key::Held)
             command(panel::kRegisterFrameButton);
-        if (pressed(LetterKey::A))
+        if (pressed(LetterKey::A) && app->ShiftModifierActive())
             command(panel::kSelectAllBonesButton);
-        if (pressed(LetterKey::S) && !app->CtrlModifierActive())
+        if (pressed(LetterKey::S) && app->ShiftModifierActive() && !app->CtrlModifierActive())
             command(panel::kSelectUnregisteredBonesButton);
-        if (pressed(LetterKey::D))
+        if (pressed(LetterKey::D) && app->ShiftModifierActive())
             command(MDS_CMD_CENTER_POSITION_BIAS);
     }
     PumpEscStop(app, input);
diff --git a/src/app/pump_navigation.cpp b/src/app/pump_navigation.cpp
index af7888f..ae68637 100644
--- a/src/app/pump_navigation.cpp
+++ b/src/app/pump_navigation.cpp
@@ -165,9 +165,30 @@ void SetCameraFollowHintHighlighted(MMDApp* app, bool highlighted) {
 }
 
 void ConsumeArrowKeyNavigation(MMDApp* app, const KeyboardInputContext& input) {
-    if (!input.AllowsShortcuts(*app) || app->PlaybackActive())
-        return;
     auto& state = app->state;
+    // W and S have no state of their own in MMD, so track them here.
+    static bool wWasDown = false, sWasDown = false;
+    const bool wDown = (GetKeyState('W') & 0x80) != 0;
+    const bool sDown = (GetKeyState('S') & 0x80) != 0;
+    const bool wHit = wDown && !wWasDown;
+    const bool sHit = sDown && !sWasDown;
+    wWasDown = wDown;
+    sWasDown = sDown;
+
+    char name[32] = {};
+    GetClassNameA(input.focus, name, sizeof(name));
+    const bool typing = lstrcmpiA(name, "Edit") == 0 || lstrcmpiA(name, "ComboBox") == 0;
+    if (!input.HasFocus(*app) || typing || app->PlaybackActive())
+        return;
+    const bool shift = app->ShiftModifierActive();
+    const bool ctrl = app->CtrlModifierActive();
+    // A and D act like the left and right arrows. Shift/Ctrl keeps their other jobs.
+    const auto either = [&](int arrow, LetterKey letter) -> int {
+        const int other = shift || ctrl ? int(key::Up) : int(app->LetterKeyState(letter));
+        if (arrow == key::Pressed || other == key::Pressed)
+            return key::Pressed;
+        return arrow == key::Held || other == key::Held ? int(key::Held) : int(key::Up);
+    };
     // All directions share the initial delay. After it expires the action
     // repeats on every frame until a new direction is pressed.
     const auto repeatDue = [&](int button) {
@@ -193,10 +214,20 @@ void ConsumeArrowKeyNavigation(MMDApp* app, const KeyboardInputContext& input) {
             StepFrame(app, forward);
         }
     };
-    step(state.rightKeyState, true);
-    if (state.rightKeyState == key::Released)
+    step(either(state.rightKeyState, LetterKey::D), true);
+    if (state.rightKeyState == key::Released ||
+        app->LetterKeyState(LetterKey::D) == key::Released)
         app->WindowLayoutReady() = 1;
-    step(state.leftKeyState, false);
+    step(either(state.leftKeyState, LetterKey::A), false);
+
+    // Up/W: next key. Down/S: previous key. Shift+Up/Down still changes bone.
+    if (!shift) {
+        if (state.upKeyState == key::Pressed || (wHit && !ctrl))
+            JumpNextKeyframe(app);
+        if (state.downKeyState == key::Pressed || (sHit && !ctrl))
+            JumpPrevKeyframe(app);
+        return;
+    }
 
     const auto cycle = [&](int button, auto camera, auto bone) {
         if (button != key::Pressed && !repeatDue(button))
diff --git a/src/main/winmain.cpp b/src/main/winmain.cpp
index ae978bb..57663c4 100644
--- a/src/main/winmain.cpp
+++ b/src/main/winmain.cpp
@@ -73,6 +73,13 @@ int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine
 #endif
     while (msg.message != WM_QUIT) { // 18
         if (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
+            if ((msg.message == WM_KEYDOWN || msg.message == WM_KEYUP) && msg.wParam == VK_SPACE) {
+                char name[16] = {};
+                GetClassNameA(msg.hwnd, name, sizeof(name));
+                if (lstrcmpiA(name, "Button") == 0 &&
+                    GetAncestor(msg.hwnd, GA_ROOT) == app->MainWindow())
+                    continue;
+            }
             TranslateMessage(&msg);
             DispatchMessageA(&msg);
 #ifdef MIKUDANCESTUDIO_DIAG
diff --git a/src/model/model_keyframe.cpp b/src/model/model_keyframe.cpp
index 7da6856..07454a4 100644
--- a/src/model/model_keyframe.cpp
+++ b/src/model/model_keyframe.cpp
@@ -496,6 +496,7 @@ static LRESULT CALLBACK GraphProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
     case WM_MOUSEMOVE: if (g_drag && (w & MK_LBUTTON)) Drag(h, mx, my); return 0;
     case WM_LBUTTONUP:
         if (g_drag) { g_drag = 0; ReleaseCapture(); Save(); Redraw(h); }
+        SetFocus(GetWindow(h, GW_OWNER));  // give the keyboard back to the main window
         return 0;
     case WM_CAPTURECHANGED: g_drag = 0; return 0;
     case WM_MOUSEWHEEL: {  // zoom the frames around the pointer
'@
$file = "$root\keys.patch"
[IO.File]::WriteAllText($file, ($patch -replace "`r", '') + "`n")

$ErrorActionPreference = 'Continue'   # git and cmake print normal messages as errors
& $git -C $src apply --reverse --check --ignore-whitespace $file 2>$null
if ($LASTEXITCODE -ne 0) {
    & $git -C $src apply --ignore-whitespace $file
    if ($LASTEXITCODE -ne 0) { Stop-Here 'The change does not fit your source. Nothing was changed.' }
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
if (-not (Test-Path "$($old.FullName).before-keys")) { Copy-Item $old.FullName "$($old.FullName).before-keys" }
Copy-Item $new $old.FullName -Force

& $git -C $src commit -q -m 'Blender-style timeline keys' -- src/app/key_ladder.cpp src/app/pump_navigation.cpp src/main/winmain.cpp src/model/model_keyframe.cpp 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
