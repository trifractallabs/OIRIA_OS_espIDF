#pragma once
/* Firmware side of the ORP host library. Packages call the C names in
   oiria_abi.h. Those names enter this namespace. */
#include "oiria_abi.h"
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include "host/structs_oiria_host.hpp"
#include <memory>

class Window;
class Canvas;
struct InputEvent;

namespace oiria {

AppBase* caller();
int need(AppBase* app, AppCapability cap);
std::shared_ptr<Window> window_of(AppBase* app);
std::shared_ptr<Canvas> canvas_of(AppBase* app);
void release_window(AppBase* app);
void drop_files(AppBase* app);
void drop_input(AppBase* app);
int path_ok(const char* path, int write);
void input_note(AppBase* app, const InputEvent& ev);
void drop_link(AppBase* app);
/* 0 stored, -1 no slot. A new write replaces the unread chunk. */
int stream_store(AppBase* app, const void* buf, int n);

}
