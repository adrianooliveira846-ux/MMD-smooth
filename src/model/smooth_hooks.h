// Lets the graph editor follow the program's undo history.
#pragma once

namespace mikudancestudio {
namespace mdl {
struct ModelRecord;
}
class MMDApp;
void JumpToFrame(MMDApp& app, int frame);  // same as typing a frame in the main window
enum class SmoothHistory { New, Undo, Redo };
extern void (*g_smoothHistoryHook)(mdl::ModelRecord*, int slot, SmoothHistory);
} // namespace mikudancestudio
