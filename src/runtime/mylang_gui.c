/* Portable GUI runtime umbrella for mylang (included by mylang_rt.c).
 * Modularized into src/runtime/gui/ while preserving a single C ABI and
 * zero changes to driver/build linking. */

#include "gui/gui_core.c"
#include "gui/gui_layout.c"
#include "gui/gui_win32.c"
#include "gui/gui_window.c"
#include "gui/gui_widgets.c"
#include "gui/gui_canvas.c"
#include "gui/gui_html.c"
#include "gui/gui_webview.c"
#include "gui/gui_custom.c"
#include "gui/gui_props.c"
#include "gui/gui_dialogs.c"
