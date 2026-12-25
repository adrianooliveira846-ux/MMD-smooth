# Timeline diamonds pick their bone; the 3D view updates while dragging in the graph.
# Run after pose.ps1.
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
diff --git a/src/main/winmain.cpp b/src/main/winmain.cpp
index 57663c4..cf2ca6e 100644
--- a/src/main/winmain.cpp
+++ b/src/main/winmain.cpp
@@ -71,8 +71,11 @@ int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine
     std::uint64_t statsLoops = 0, statsMsgs = 0, statsPumps = 0;
     double statsSleepMs = 0.0, statsPumpMs = 0.0;
 #endif
+    DWORD lastFrameEnd = timeGetTime();
     while (msg.message != WM_QUIT) { // 18
-        if (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
+        // A steady stream of mouse moves (dragging in the graph) must not stop the 3D view.
+        const bool overdue = timeGetTime() - lastFrameEnd >= 30 && IsWindow(app->MainWindow());
+        if (!overdue && PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
             if ((msg.message == WM_KEYDOWN || msg.message == WM_KEYUP) && msg.wParam == VK_SPACE) {
                 char name[16] = {};
                 GetClassNameA(msg.hwnd, name, sizeof(name));
@@ -115,6 +118,7 @@ int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine
             DWORD pumpT0 = pumpStats != nullptr ? timeGetTime() : 0;
 #endif
             FrameDriver(g_Block); // 0x46B090
+            lastFrameEnd = timeGetTime();
 #ifdef MIKUDANCESTUDIO_DIAG
             if (pumpStats != nullptr) {
                 statsPumpMs += timeGetTime() - pumpT0;
diff --git a/src/window/timeline_drag.cpp b/src/window/timeline_drag.cpp
index 1870eac..7e728b0 100644
--- a/src/window/timeline_drag.cpp
+++ b/src/window/timeline_drag.cpp
@@ -69,6 +69,24 @@ void ClickModelCell(MMDApp& app, mdl::ModelRecord& model, int column, int row) {
     click(model.displayKeys, display, false);
     click(model.morphKeys, morph, true);
     click(model.boneKeys, bone, true);
+
+    // Clicking a bone's diamond also picks that bone, so the graph shows it.
+    if (bone > 0 || bone == kTimelineRootHit) {
+        const int slot = bone == kTimelineRootHit ? 0 : bone;
+        int index = slot;
+        for (int n = 0; index >= static_cast<int>(model.boneCount) && n < 100000; ++n)
+            index = static_cast<int>(model.boneKeys[index].previous);
+        if (model.boneKeys[slot].allocated && index < static_cast<int>(model.boneCount)) {
+            if (!(model.boneSelection[index] & 1)) {
+                if (!app.ShiftModifierActive())
+                    std::fill_n(model.boneSelection, model.boneCount, static_cast<unsigned char>(0));
+                model.boneSelection[index] = 1;
+            }
+            model.selectedBone = index;
+            RebuildTimelineTrackPanel(&app);
+            InvalidateSelectionReadouts(&app);
+        }
+    }
     if (!display && !morph && !bone && !app.ShiftModifierActive())
         ClearModelTimelineKeySelection(app);
 }
'@
$file = "$root\fix.patch"
[IO.File]::WriteAllText($file, ($patch -replace "`r", '') + "`n")

$sources = @('src\model\smooth_graph.inl')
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
if (-not (Test-Path "$($old.FullName).before-fix")) { Copy-Item $old.FullName "$($old.FullName).before-fix" }
Copy-Item $exe $old.FullName -Force

$files = 'src/model/smooth_graph.inl', 'src/main/winmain.cpp', 'src/window/timeline_drag.cpp'
& $git -C $src commit -q -m 'Diamonds pick bones; live view while dragging' -- $files 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
