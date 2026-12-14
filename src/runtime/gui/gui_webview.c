/* Embedded WebView2 child panel for mylang GUI runtime (included by mylang_gui.c). */

#ifdef _WIN32
static LRESULT CALLBACK mylang_gui_webview_wndproc(HWND hwnd, UINT msg,
                                                   WPARAM wp, LPARAM lp) {
  if (msg == WM_SIZE) {
    void* wv = (void*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (wv) {
      int32_t w = (int32_t)LOWORD(lp);
      int32_t h = (int32_t)HIWORD(lp);
      mylang_wv_set_bounds(wv, 0, 0, w, h);
    }
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}
#endif

int32_t mylang_gui_add_webview(void* wp, int32_t x, int32_t y, int32_t w,
                               int32_t h, const char* user_data_dir) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return 0;
  if (w <= 0) w = 480;
  if (h <= 0) h = 360;
  GuiWidget* gw = gui_alloc_widget(win, GUI_W_WEBVIEW, "", x, y, w, h);
  if (!gw) return 0;
#ifdef _WIN32
  gui_create_win32_ctrl(win, gw, L"MylangWebViewPanel",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                        0, gw->h);
  if (gw->hwnd) {
    RECT rc;
    GetClientRect(gw->hwnd, &rc);
    int32_t pw = rc.right - rc.left;
    int32_t ph = rc.bottom - rc.top;
    if (pw <= 0) pw = gui_scale(win, gw->w);
    if (ph <= 0) ph = gui_scale(win, gw->h);
    void* wv = mylang_wv_attach(gw->hwnd, 0, 0, pw, ph, user_data_dir);
    gw->webview_state = wv;
    SetWindowLongPtrW(gw->hwnd, GWLP_USERDATA, (LONG_PTR)wv);
  }
#else
  (void)user_data_dir;
#endif
  return gw->id;
}

void* mylang_gui_webview_handle(void* wp, int32_t id) {
  MylangGuiWindow* win = (MylangGuiWindow*)wp;
  if (!win) return NULL;
  GuiWidget* gw = gui_find_widget(win, id);
  if (!gw || gw->kind != GUI_W_WEBVIEW) return NULL;
  return gw->webview_state;
}
