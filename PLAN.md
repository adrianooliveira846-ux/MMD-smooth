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
- Current code = the commit above + patch in smooth.yml + keys.ps1 + keys2.ps1 + graph.ps1 +
  pose.ps1 + fix.ps1 + fix3.ps1 + fix4.ps1 + fix6.ps1 + fix7.ps1 + fix8.ps1 + fix9.ps1 + fix10.ps1 + fix11.ps1 (fix6 undoes fix5) (fix3 replaces fix2) (run in that order; all scripts are in this repository)
- Graph editor source (normal files): src/model/smooth_graph.inl (window), smooth_math.h (curves),
  smooth_hooks.h (undo link). Edit these directly; they replace the graph code in smooth.yml
- G/R posing: src/app/smooth_pose.inl (normal file, copied by pose.ps1)
- smooth.yml (cloud build) still builds only the old version, without keys, the new graph or posing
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

- pose.ps1: G/R posing with auto-key; graph edits now move the model right away (the old refresh
  started "playback mode" by mistake, which also greyed out buttons and menus).
  Go-to-frame on G now only works in camera mode; "multiply bone frames" moved from R to Shift+R

- fix.ps1: clicking a bone diamond in the timeline picks that bone; view updates while dragging in the graph

- fix3.ps1 (works): clicking any diamond (also closed groups) goes to its frame
- Confirmed working: fix3.ps1 (diamonds, live diamonds)
- fix4.ps1 (works): click or drag the frame numbers above the main timeline
- The green line in the grid is NOT draggable: the user wants the original behaviour there. Do not add
  it again unless asked. Only the frame numbers are draggable
- Latest copies of timeline_drag.cpp (src/window), smooth_graph.inl, smooth_hooks.h are in the fix6 zip.
  The frame under the mouse is worked out from a visible key or the scroll bar (no full source was
  available when it was written)

## Posing keys (mouse over the 3D view, a bone selected)
- G move, R rotate; X/Y/Z = world axis, press again = bone's own axis, again = free
- Shift = slow; click/Enter/Space = accept and key; Esc/right click = cancel; Ctrl+Z undoes both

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
3. DONE (works on my PC): G/R posing, axis lock, auto-keying. follow-ups done
4. NEXT: Modern dark docked UI (e.g. Dear ImGui) with a timeline, prototyped in the browser first
5. Motion paths, onion skinning, dope sheet

## Known limits
- Only G/R auto-key; dragging the on-screen handles or typing numbers still needs I
- The graph shows its change on the model at the current frame (drag the blue line to see others)
- A pose not keyed with I is lost when changing frame
- Custom handles reset when a key is moved in the main timeline (moving in the graph keeps them)
- Moving a key in time moves that bone's whole key (all 6 curves); value changes only the shown curve
- The first key (frame 0) cannot move in time; a key moved onto a taken frame goes to the nearest free one
- No key delete in the graph editor; the Smooth ON/OFF switch is not part of undo
- Curves are saved beside the program (smooth_curves.txt), not in the project
- Changes to our code should become normal source files, not more patching in the .yml

## Step 4 progress (UI upgrade only, no behaviour changes)
- Browser look approved: dark docked layout, few colors, icons, bone buttons on the right
- 4a: DONE dark theme (app\Data\color.txt)
- 4b: DONE (works on my PC, screenshot checked) fix7.ps1 dark buttons + icons (src/window/ui_notify.cpp)
- 4c: docked layout, following the approved browser look (MikuDanceStudio_new_look.html), in parts:
  - 4c-1: DONE (works on my PC, screenshot checked) fix8.ps1 + fix9.ps1: bone buttons docked on
    the right in model mode with the bone panel open; facial and view panels slide left
  - 4c-2: DONE (works on my PC, screenshots checked) fix10.ps1 camera and model panels in the
    right dock, in model and camera mode
  - 4c-3a: DONE (works on my PC, screenshot checked) fix11.ps1 face panel in the right dock
    (dock 275 wide); view/play next to the curve panel
  - NEXT: 4c-3b light/shadow/accessory into the right dock (one open at a time), 4c-3c timeline
    along the bottom, 4c-4 bone list on the left, top toolbar
- Repository: https://github.com/adrianooliveira846-ux/MMD-smooth
