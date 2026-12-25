# Project: MikuDanceStudio that animates like Blender

## Rules for Claude
- Read this file first, and update it with each new feature.

## Goal
Smooth, quick, modern animating: pose, press I, jump ahead, play, adjust.
This is for MikuDanceStudio only, not the original MMD.

## About me
- Not a programmer: keep explanations simple and short.
- 60% keyboard. Free plan: avoid long back-and-forth.
- Do NOT touch my DeepSeek project (D:\mds10-build, D:\Tools\conan-home).

## Code and setup
- Source: https://github.com/jstzwj/MikuDanceStudio, commit 110aff38920e58fdef0fb069a517334b099f5d7c
- Graph editor: a patch inside .github/workflows/smooth.yml in this repository
- Current code = the commit above + patch in smooth.yml + patch in keys.ps1 + patch in keys2.ps1
  (both scripts are uploaded to this repository)
- Local source: D:\MikuSmooth\source (branch "smooth"). Program: D:\MikuSmooth\app
- CMake and Git: D:\Tools. Visual Studio 2022: D:\VS
- Conan: D:\MikuSmooth\venv, with CONAN_HOME=D:\MikuSmooth\conan

## Done and working
- Per-bone Smooth switch; graph editor with draggable handles (Auto, Flat, Sharp), zoom
- MME enabled; 120 FPS; local x64 build
- keys.ps1: I, A/D and left/right, W/S and up/down, Space. Old actions on those keys moved to Shift:
  select all (A), select unkeyed (S), center bias (D), insert frame (I), change bone (up/down)
- Ctrl+Z undo / Ctrl+X redo are the program's own (not confirmed yet); graph editor has no undo
- keys2.ps1: I keys every bone moved since its last key (else the selected bones); face sliders not included

## Plan (one step per chat)
1. DONE: timeline keys
2. Graph editor: drag and box-select keys, G/S, pan, zoom, more handle types, undo
3. Posing: G/R in the viewport with X/Y/Z axis lock, auto-keying
4. Modern dark docked UI (e.g. Dear ImGui) with a timeline, prototyped in the browser first
5. Motion paths, onion skinning, dope sheet

## Known limits
- A pose not keyed with I is lost when changing frame
- Custom handles reset when a key is moved to another frame
- Curves are saved beside the program (smooth_curves.txt), not in the project
- Changes to our code should become normal source files, not more patching in the .yml
