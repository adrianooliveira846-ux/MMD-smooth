# Step 4c part 2: model and camera panels in the right dock. Run after fix9.ps1.
# Keep the "src" and "include" folders next to this script.
$ErrorActionPreference = 'Stop'
$root = 'D:\MikuSmooth'; $src = "$root\source"; $env:CONAN_HOME = "$root\conan"

# Keep the window open and save everything it says
$log = "$root\fix10-log.txt"
try { Start-Transcript -Path $log -Force | Out-Null } catch { }
function Finish($code) {
    try { Stop-Transcript | Out-Null } catch { }
    Read-Host "`nPress Enter to close" | Out-Null
    exit $code
}
function Stop-Here($text) { Write-Host "`nSTOPPED: $text" -ForegroundColor Red; Finish 1 }
trap { Write-Host "`nSTOPPED: $_" -ForegroundColor Red; Finish 1 }

# Temporary build files go to D: (Windows puts them on C: by default)
$env:TEMP = "$root\tmp"; $env:TMP = "$root\tmp"
New-Item -ItemType Directory -Force $env:TEMP | Out-Null

foreach ($d in 'C', 'D') {
    $free = [math]::Round((Get-PSDrive $d).Free / 1GB, 1)
    Write-Host "Free space on ${d}: $free GB"
    if ($d -eq 'D' -and $free -lt 3) { Stop-Here 'D: needs at least 3 GB free.' }
}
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

$sources = @(
    'include\mikudancestudio\bottom_panel_layout.hpp',
    'src\window\ui_palette.cpp',
    'src\window\ui_windowsize.cpp',
    'src\window\wm_paint.cpp')
foreach ($n in $sources) {
    if (-not (Test-Path "$PSScriptRoot\$n")) { Stop-Here "Missing $PSScriptRoot\$n  (extract the whole zip first)." }
}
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

& $cmake --build $build --config Release --target MikuDanceStudio --parallel 4 -- /nodeReuse:false
if ($LASTEXITCODE -ne 0) { & $git -C $src checkout -q -- $sources
    Stop-Here 'The build failed. Send me the lines that say "error".' }

$exe = "$build\Release\MikuDanceStudio.exe"
$old = Get-ChildItem "$root\app" -Recurse -Filter MikuDanceStudio.exe | Select-Object -First 1
if (-not $old) { Stop-Here "No MikuDanceStudio.exe in $root\app." }
if (-not (Test-Path "$($old.FullName).before-fix10")) { Copy-Item $old.FullName "$($old.FullName).before-fix10" }
Copy-Item $exe $old.FullName -Force

& $git -C $src commit -q -m 'Model and camera panels in the right dock' -- $sources 2>$null
Write-Host "`nDONE. Start $($old.FullName)" -ForegroundColor Green
Finish 0
