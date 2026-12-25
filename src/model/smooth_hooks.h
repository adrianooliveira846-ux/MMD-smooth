// Lets the graph editor follow the program's undo history.
#pragma once

namespace mikudancestudio {
namespace mdl {
struct ModelRecord;
}
class MMDApp;
bool SmoothPose(MMDApp* app);  // G / R posing in the 3D view; true while it runs
// Makes the newest undo step put this bone back to the given pose.
void SmoothSetUndoPose(mdl::ModelRecord& model, int bone, const float* position,
                       const float* rotation, unsigned char moved);
void JumpToFrame(MMDApp& app, int frame);  // same as typing a frame in the main window
void SmoothRuler(MMDApp& app);  // dragging the frame numbers in the main timeline
enum class SmoothHistory { New, Undo, Redo };
extern void (*g_smoothHistoryHook)(mdl::ModelRecord*, int slot, SmoothHistory);
} // namespace mikudancestudio
