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
- Current code = the commit above + patch in smooth.yml + keys.ps1 + keys2.ps1 + graph.ps1
  (run in that order; all scripts are in this repository)
- Graph editor source (normal files): src/model/smooth_graph.inl (window), smooth_math.h (curves),
  smooth_hooks.h (undo link). Edit these directly; they replace the graph code in smooth.yml
- smooth.yml (cloud build) still builds only the old version, without keys or the new graph
- Local source: D:\MikuSmooth\source (branch "smooth"). Program: D:\MikuSmooth\app
- CMake and Git: D:\Tools. Visual Studio 2022: D:\VS
- Conan: D:\MikuSmooth\venv, with CONAN_HOME=D:\MikuSmooth\conan

## Done and working
- Per-bone Smooth switch; graph editor with draggable handles (Auto, Flat, Sharp), zoom
- MME enabled; 120 FPS; local x64 build
- keys.ps1: I, A/D and left/right, W/S and up/down, Space. Old actions on those keys moved to Shift:
  select all (A), select unkeyed (S), center bias (D), insert frame (I), change bone (up/down)
- Ctrl+Z undo / Ctrl+X redo are the program's own (not confirmed yet)
- keys2.ps1: I keys every bone moved since its last key (else the selected bones); face sliders not included

## Graph editor keys (mouse over the graph)
- Drag the blue playhead, or the frame numbers under the graph, to change frame
- Click or drag a key; drag empty space or B = box select; Shift+click adds; A all, Alt+A none
- G move, S scale; X = time only, Y = value only; Enter/click accept, Esc/right click cancel
- V or the buttons: Auto, Aligned, Free, Vector, Flat, Step (Smooth must be ON)
- Middle or right drag = pan; wheel = zoom (Ctrl time only, Shift value only); F = fit
- Ctrl+Z / Ctrl+X = same undo history as the main window; Space = play
- Move the mouse off the graph to use the timeline keys again (I, A/D, W/S)

## Plan (one step per chat)
1. DONE: timeline keys
2. DONE (builds and runs on my PC): graph editor (drag, box select, G/S, pan, zoom, handle types, undo).
3. Posing: G/R in the viewport with X/Y/Z axis lock, auto-keying
4. Modern dark docked UI (e.g. Dear ImGui) with a timeline, prototyped in the browser first
5. Motion paths, onion skinning, dope sheet

## Known limits
- A pose not keyed with I is lost when changing frame
- Custom handles reset when a key is moved in the main timeline (moving in the graph keeps them)
- Moving a key in time moves that bone's whole key (all 6 curves); value changes only the shown curve
- The first key (frame 0) cannot move in time; a key moved onto a taken frame goes to the nearest free one
- No key delete in the graph editor; the Smooth ON/OFF switch is not part of undo
- Curves are saved beside the program (smooth_curves.txt), not in the project
- Changes to our code should become normal source files, not more patching in the .yml
