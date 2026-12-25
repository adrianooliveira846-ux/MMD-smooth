# Makes I key every moved bone, then rebuilds. Run after keys.ps1.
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
index dd441c1..61a72a4 100644
--- a/src/app/key_ladder.cpp
+++ b/src/app/key_ladder.cpp
@@ -3,7 +3,9 @@
 #include "mikudancestudio/menu_commands.h"
 #include <Windows.h>
 
+#include <algorithm>
 #include <cstdint>
+#include <vector>
 
 #include "mikudancestudio/mmd_app.hpp"
 #include "mikudancestudio/model.hpp"
@@ -51,6 +53,35 @@ bool TimelineKeysAllowed(MMDApp& app, const KeyboardInputContext& input) {
     return lstrcmpiA(name, "Edit") != 0 && lstrcmpiA(name, "ComboBox") != 0;
 }
 
+// Keys every bone posed since it was last keyed. If none was moved, keys the
+// selected bones. The selection is left as it was.
+void KeyPosedBones(MMDApp& app) {
+    auto* model = app.SelectedModel();
+    if (!model || !model->boneSelection || !model->bonePhysicsState)
+        return;
+    unsigned char* const selection = model->boneSelection;
+    const unsigned char* const moved = model->bonePhysicsState;
+    const std::vector<unsigned char> before(selection, selection + model->boneCount);
+    bool anyMoved = false, anySelected = false;
+    for (std::size_t i = 0; i < before.size(); ++i) {
+        anyMoved = anyMoved || moved[i] != 0;
+        anySelected = anySelected || before[i] != 0;
+    }
+    if (!anyMoved && !anySelected)
+        return;
+    if (anyMoved) {
+        for (std::size_t i = 0; i < before.size(); ++i)
+            selection[i] = moved[i] != 0;
+    }
+    app.SceneModified() = 1;
+    RegisterSelectedBoneKeys(model, app.CurrentFrame(), app.PlaybackPhysicsMode());
+    std::copy(before.begin(), before.end(), selection);
+    if (app.LastRegisteredFrame() < model->maxFrame)
+        app.LastRegisteredFrame() = model->maxFrame;
+    PanelPaint(&app);
+    SelectionReeval(&app);
+}
+
 } // namespace
 
 void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
@@ -100,10 +131,10 @@ void ConsumeKeyboardInput(MMDApp* app, const KeyboardInputContext& input) {
         if (pressed(LetterKey::J) && !app->PlaybackActive())
             DeleteFacialLightFrameLine(app);
     }
-    // I keys the selected bones.
+    // I keys the pose.
     if (pressed(LetterKey::I) && !app->ShiftModifierActive() && !app->CtrlModifierActive() &&
         !app->CameraMode() && !app->PlaybackActive() && TimelineKeysAllowed(*app, input))
-        command(panel::kRegisterFrameButton);
+        KeyPosedBones(*app);
     // Space plays and pauses.
     if (state.spaceKeyState == key::Pressed && !app->FrameStepPlayback() &&
         TimelineKeysAllowed(*app, input)) {
'@
$file = "$root\keys2.patch"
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
if (-not (Test-Path "$($old.FullName).before-keys2")) { Copy-Item $old.FullName "$($old.FullName).before-keys2" }
Copy-Item $new $old.FullName -Force

& $git -C $src commit -q -m 'I keys every moved bone' -- src/app/key_ladder.cpp 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
