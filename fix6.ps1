# Undoes fix5: the green line is as it was originally. The frame numbers stay draggable.
# Run after fix.ps1.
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

$sources = 'src\window\timeline_drag.cpp', 'src\model\smooth_graph.inl', 'src\model\smooth_hooks.h'
foreach ($n in $sources) {
    if (-not (Test-Path "$PSScriptRoot\$n")) { Stop-Here "Missing $PSScriptRoot\$n  (extract the whole zip first)." }
}
if (-not (Select-String -Path "$src\src\window\timeline_drag.cpp" -Pattern "Clicking a bone's diamond" -Quiet)) { Stop-Here 'Run fix.ps1 first.' }
$ErrorActionPreference = 'Continue'   # git and cmake print normal messages as errors
foreach ($n in $sources) { Copy-Item "$PSScriptRoot\$n" "$src\$n" -Force -ErrorAction Stop
    (Get-Item "$src\$n").LastWriteTime = Get-Date }   # makes sure it gets rebuilt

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
if (-not (Test-Path "$($old.FullName).before-fix6")) { Copy-Item $old.FullName "$($old.FullName).before-fix6" }
Copy-Item $exe $old.FullName -Force

& $git -C $src commit -q -m 'Green line back to original; frame numbers stay draggable' -- src/window/timeline_drag.cpp src/model/smooth_graph.inl src/model/smooth_hooks.h 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
