# Adds G/R posing and makes the graph editor update the model, then rebuilds.
# Run after keys.ps1, keys2.ps1 and graph.ps1.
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
diff --git a/src/app/frame_modes.cpp b/src/app/frame_modes.cpp
index ecea6c7..b135331 100644
--- a/src/app/frame_modes.cpp
+++ b/src/app/frame_modes.cpp
@@ -15,6 +15,7 @@
 #include "bone_selection.hpp"
 #include "pump_input.hpp"
 #include "../window/panel_number.hpp"
+#include "../model/smooth_hooks.h"
 
 namespace mikudancestudio {
 
@@ -424,6 +425,9 @@ void PollFrameInput(MMDApp* app) {
 }
 
 void ConsumeFrameInput(MMDApp* app) {
+    if (SmoothPose(app))  // G / R posing has the mouse and keyboard
+        return;
+
     RECT client{};
     GetClientRect(ViewportWindow(app), &client);
     const ViewportToolAction operation = ViewportToolAtPoint(app, client.right);
diff --git a/src/app/frame_modes_bone.cpp b/src/app/frame_modes_bone.cpp
index dcee046..de2b381 100644
--- a/src/app/frame_modes_bone.cpp
+++ b/src/app/frame_modes_bone.cpp
@@ -12,7 +12,12 @@
 #include <array>
 #include <cmath>
 #include <cstring>
+#include <string>
 #include <string_view>
+#include <vector>
+
+#include "mikudancestudio/viewport.hpp"
+#include "../model/smooth_hooks.h"
 
 namespace mikudancestudio {
 namespace {
@@ -313,4 +318,6 @@ void BoneEditModes(MMDApp* app) {
     }
 }
 
+#include "smooth_pose.inl"
+
 } // namespace mikudancestudio
diff --git a/src/app/key_ladder.cpp b/src/app/key_ladder.cpp
index 61a72a4..8748883 100644
--- a/src/app/key_ladder.cpp
+++ b/src/app/key_ladder.cpp
@@ -151,7 +151,7 @@ void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
             app->SelfShadowCompositionEnabled() = !app->SelfShadowCompositionEnabled();
         else if (app->CtrlModifierActive())
             FineShadowModeNotice(app);
-        else
+        else if (app->CameraMode())  // in model mode G moves the bone
             GoToEnteredFrame(*app, app->FloatingWindow() ? app->FloatingWindow() : main);
     }
     if (pressed(LetterKey::L) && enabled())
@@ -199,7 +199,9 @@ void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
     }
     PumpEscStop(app, input);
     ConsumeNumpadViewPresets(app, input);
-    if (pressed(LetterKey::R) && enabled() && !app->CameraMode() && !app->FrameStepPlayback())
+    // Plain R rotates the bone, so this moved to Shift+R.
+    if (pressed(LetterKey::R) && app->ShiftModifierActive() && enabled() && !app->CameraMode() &&
+        !app->FrameStepPlayback())
         command(MDS_CMD_MULTIPLY_BONE_FRAMES);
 }
 
diff --git a/src/model/model_keyframe_edit.cpp b/src/model/model_keyframe_edit.cpp
index f735aa0..8c643b6 100644
--- a/src/model/model_keyframe_edit.cpp
+++ b/src/model/model_keyframe_edit.cpp
@@ -346,6 +346,16 @@ void RegisterSelectedBoneKeys(mdl::ModelRecord* model, int frame, int mode) {
     }
 }
 
+void SmoothSetUndoPose(mdl::ModelRecord& model, int bone, const float* position,
+                       const float* rotation, unsigned char moved) {
+    auto* pose = CurrentUndo(&model).bonePose;
+    if (!pose)
+        return;
+    std::memcpy(pose[bone].position, position, sizeof pose[bone].position);
+    std::memcpy(pose[bone].rotation, rotation, sizeof pose[bone].rotation);
+    pose[bone].poseEdited = moved;
+}
+
 static bool SnapshotPendingPose(mdl::ModelRecord& model, int frame) {
     const auto* edits = model.bonePhysicsState;
     if (!edits || std::none_of(edits, edits + model.boneCount, [](auto flag) { return flag != 0; }))
'@
$file = "$root\pose.patch"
[IO.File]::WriteAllText($file, ($patch -replace "`r", '') + "`n")

$sources = 'src\app\smooth_pose.inl', 'src\model\smooth_graph.inl', 'src\model\smooth_hooks.h', 'src\model\smooth_math.h'
foreach ($n in $sources) {
    if (-not (Test-Path "$PSScriptRoot\$n")) { Stop-Here "Missing $PSScriptRoot\$n  (extract the whole zip first)." }
}

$ErrorActionPreference = 'Continue'   # git and cmake print normal messages as errors
& $git -C $src apply --reverse --check --ignore-whitespace $file 2>$null
$applied = $LASTEXITCODE -eq 0
if (-not $applied) {
    & $git -C $src apply --check --ignore-whitespace $file
    if ($LASTEXITCODE -ne 0) { Stop-Here 'The change does not fit your source. Nothing was changed.' }
}
foreach ($n in $sources) { Copy-Item "$PSScriptRoot\$n" "$src\$n" -Force -ErrorAction Stop }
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

$exe = "$build\Release\MikuDanceStudio.exe"
$old = Get-ChildItem "$root\app" -Recurse -Filter MikuDanceStudio.exe | Select-Object -First 1
if (-not $old) { Stop-Here "No MikuDanceStudio.exe in $root\app." }
if (-not (Test-Path "$($old.FullName).before-pose")) { Copy-Item $old.FullName "$($old.FullName).before-pose" }
Copy-Item $exe $old.FullName -Force

# Also saves the graph editor files, which graph.ps1 failed to commit
$files = 'src/app/smooth_pose.inl', 'src/app/frame_modes.cpp', 'src/app/frame_modes_bone.cpp',
    'src/app/key_ladder.cpp', 'src/app/pump_navigation.cpp', 'src/model/smooth_graph.inl',
    'src/model/smooth_hooks.h', 'src/model/smooth_math.h', 'src/model/model_keyframe.cpp',
    'src/model/model_keyframe_edit.cpp'
& $git -C $src add -- $files 2>$null
& $git -C $src commit -q -m 'G/R posing with auto-key; graph updates the model' -- $files 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
