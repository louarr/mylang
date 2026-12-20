/* Minimal frozen WebView2 COM ABI definitions in pure C11.
 * Zero WebView2 SDK / NuGet / ATL / WIL dependencies; compatible with MinGW & MSVC. */
#ifndef MYLANG_WEBVIEW2_ABI_H
#define MYLANG_WEBVIEW2_ABI_H

#ifdef _WIN32

#include <windows.h>
#include <stdint.h>

typedef struct WV2EventRegistrationToken {
  int64_t value;
} WV2EventRegistrationToken;

typedef struct WV2IUnknown WV2IUnknown;
typedef struct WV2Environment WV2Environment;
typedef struct WV2Controller WV2Controller;
typedef struct WV2CoreWebView2 WV2CoreWebView2;
typedef struct WV2Settings WV2Settings;
typedef struct WV2WebMessageReceivedEventArgs WV2WebMessageReceivedEventArgs;

typedef struct WV2EnvCompletedHandler WV2EnvCompletedHandler;
typedef struct WV2CtrlCompletedHandler WV2CtrlCompletedHandler;
typedef struct WV2ExecScriptCompletedHandler WV2ExecScriptCompletedHandler;
typedef struct WV2WebMessageHandler WV2WebMessageHandler;
typedef struct WV2TitleChangedHandler WV2TitleChangedHandler;

/* Standard IUnknown */
typedef struct WV2IUnknownVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2IUnknown* This, const GUID* riid, void** ppvObject);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2IUnknown* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2IUnknown* This);
} WV2IUnknownVtbl;

struct WV2IUnknown {
  const WV2IUnknownVtbl* lpVtbl;
};

/* ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler */
typedef struct WV2EnvCompletedHandlerVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2EnvCompletedHandler* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2EnvCompletedHandler* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2EnvCompletedHandler* This);
  HRESULT (STDMETHODCALLTYPE *Invoke)(WV2EnvCompletedHandler* This, HRESULT errorCode, WV2Environment* createdEnv);
} WV2EnvCompletedHandlerVtbl;

struct WV2EnvCompletedHandler {
  const WV2EnvCompletedHandlerVtbl* lpVtbl;
};

/* ICoreWebView2CreateCoreWebView2ControllerCompletedHandler */
typedef struct WV2CtrlCompletedHandlerVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2CtrlCompletedHandler* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2CtrlCompletedHandler* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2CtrlCompletedHandler* This);
  HRESULT (STDMETHODCALLTYPE *Invoke)(WV2CtrlCompletedHandler* This, HRESULT errorCode, WV2Controller* createdCtrl);
} WV2CtrlCompletedHandlerVtbl;

struct WV2CtrlCompletedHandler {
  const WV2CtrlCompletedHandlerVtbl* lpVtbl;
};

/* ICoreWebView2ExecuteScriptCompletedHandler */
typedef struct WV2ExecScriptCompletedHandlerVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2ExecScriptCompletedHandler* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2ExecScriptCompletedHandler* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2ExecScriptCompletedHandler* This);
  HRESULT (STDMETHODCALLTYPE *Invoke)(WV2ExecScriptCompletedHandler* This, HRESULT errorCode, LPCWSTR resultObjectAsJson);
} WV2ExecScriptCompletedHandlerVtbl;

struct WV2ExecScriptCompletedHandler {
  const WV2ExecScriptCompletedHandlerVtbl* lpVtbl;
};

/* ICoreWebView2WebMessageReceivedEventHandler */
typedef struct WV2WebMessageHandlerVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2WebMessageHandler* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2WebMessageHandler* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2WebMessageHandler* This);
  HRESULT (STDMETHODCALLTYPE *Invoke)(WV2WebMessageHandler* This, WV2CoreWebView2* sender, WV2WebMessageReceivedEventArgs* args);
} WV2WebMessageHandlerVtbl;

struct WV2WebMessageHandler {
  const WV2WebMessageHandlerVtbl* lpVtbl;
};

/* ICoreWebView2DocumentTitleChangedEventHandler */
typedef struct WV2TitleChangedHandlerVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2TitleChangedHandler* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2TitleChangedHandler* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2TitleChangedHandler* This);
  HRESULT (STDMETHODCALLTYPE *Invoke)(WV2TitleChangedHandler* This, WV2CoreWebView2* sender, WV2IUnknown* args);
} WV2TitleChangedHandlerVtbl;

struct WV2TitleChangedHandler {
  const WV2TitleChangedHandlerVtbl* lpVtbl;
};

/* ICoreWebView2WebMessageReceivedEventArgs */
typedef struct WV2WebMessageReceivedEventArgsVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2WebMessageReceivedEventArgs* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2WebMessageReceivedEventArgs* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2WebMessageReceivedEventArgs* This);
  HRESULT (STDMETHODCALLTYPE *get_Source)(WV2WebMessageReceivedEventArgs* This, LPWSTR* source);
  HRESULT (STDMETHODCALLTYPE *get_WebMessageAsJson)(WV2WebMessageReceivedEventArgs* This, LPWSTR* webMessageAsJson);
  HRESULT (STDMETHODCALLTYPE *TryGetWebMessageAsString)(WV2WebMessageReceivedEventArgs* This, LPWSTR* webMessageAsString);
} WV2WebMessageReceivedEventArgsVtbl;

struct WV2WebMessageReceivedEventArgs {
  const WV2WebMessageReceivedEventArgsVtbl* lpVtbl;
};

/* Minimal IUnknown ABI (header is COM-header-free under WIN32_LEAN_AND_MEAN) */
typedef struct WV2Unknown WV2Unknown;
typedef struct WV2UnknownVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2Unknown* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2Unknown* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2Unknown* This);
} WV2UnknownVtbl;
struct WV2Unknown {
  const WV2UnknownVtbl* lpVtbl;
};

/* ICoreWebView2File {F2C19559-6BC1-4583-A757-90021BE9AFEC} */
typedef struct WV2File WV2File;
typedef struct WV2FileVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2File* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2File* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2File* This);
  HRESULT (STDMETHODCALLTYPE *get_Path)(WV2File* This, LPWSTR* path);
} WV2FileVtbl;
struct WV2File {
  const WV2FileVtbl* lpVtbl;
};

/* ICoreWebView2ObjectCollectionView {0F36FD87-4F69-4415-98DA-888F89FB9A33} */
typedef struct WV2ObjectCollectionView WV2ObjectCollectionView;
typedef struct WV2ObjectCollectionViewVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2ObjectCollectionView* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2ObjectCollectionView* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2ObjectCollectionView* This);
  HRESULT (STDMETHODCALLTYPE *get_Count)(WV2ObjectCollectionView* This, UINT32* value);
  HRESULT (STDMETHODCALLTYPE *GetValueAtIndex)(WV2ObjectCollectionView* This, UINT32 index, WV2Unknown** value);
} WV2ObjectCollectionViewVtbl;
struct WV2ObjectCollectionView {
  const WV2ObjectCollectionViewVtbl* lpVtbl;
};

/* ICoreWebView2WebMessageReceivedEventArgs2 {06FC7AB7-C90C-4297-9389-33CA01CF6D5E} */
typedef struct WV2WebMessageReceivedEventArgs2 WV2WebMessageReceivedEventArgs2;
typedef struct WV2WebMessageReceivedEventArgs2Vtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2WebMessageReceivedEventArgs2* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2WebMessageReceivedEventArgs2* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2WebMessageReceivedEventArgs2* This);
  HRESULT (STDMETHODCALLTYPE *get_Source)(WV2WebMessageReceivedEventArgs2* This, LPWSTR* source);
  HRESULT (STDMETHODCALLTYPE *get_WebMessageAsJson)(WV2WebMessageReceivedEventArgs2* This, LPWSTR* webMessageAsJson);
  HRESULT (STDMETHODCALLTYPE *TryGetWebMessageAsString)(WV2WebMessageReceivedEventArgs2* This, LPWSTR* webMessageAsString);
  HRESULT (STDMETHODCALLTYPE *get_AdditionalObjects)(WV2WebMessageReceivedEventArgs2* This, WV2ObjectCollectionView** value);
} WV2WebMessageReceivedEventArgs2Vtbl;
struct WV2WebMessageReceivedEventArgs2 {
  const WV2WebMessageReceivedEventArgs2Vtbl* lpVtbl;
};

/* ICoreWebView2Environment */
typedef struct WV2EnvironmentVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2Environment* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2Environment* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2Environment* This);
  HRESULT (STDMETHODCALLTYPE *CreateCoreWebView2Controller)(WV2Environment* This, HWND parentWindow, WV2CtrlCompletedHandler* handler);
  HRESULT (STDMETHODCALLTYPE *CreateWebResourceResponse)(WV2Environment* This, void* content, int statusCode, LPCWSTR reasonPhrase, LPCWSTR headers, void** response);
  HRESULT (STDMETHODCALLTYPE *get_BrowserVersionString)(WV2Environment* This, LPWSTR* versionInfo);
  HRESULT (STDMETHODCALLTYPE *add_NewBrowserVersionAvailable)(WV2Environment* This, void* eventHandler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_NewBrowserVersionAvailable)(WV2Environment* This, WV2EventRegistrationToken token);
} WV2EnvironmentVtbl;

struct WV2Environment {
  const WV2EnvironmentVtbl* lpVtbl;
};

/* ICoreWebView2Controller */
typedef struct WV2ControllerVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2Controller* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2Controller* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2Controller* This);
  HRESULT (STDMETHODCALLTYPE *get_IsVisible)(WV2Controller* This, BOOL* isVisible);
  HRESULT (STDMETHODCALLTYPE *put_IsVisible)(WV2Controller* This, BOOL isVisible);
  HRESULT (STDMETHODCALLTYPE *get_Bounds)(WV2Controller* This, RECT* bounds);
  HRESULT (STDMETHODCALLTYPE *put_Bounds)(WV2Controller* This, RECT bounds);
  HRESULT (STDMETHODCALLTYPE *get_ZoomFactor)(WV2Controller* This, double* zoomFactor);
  HRESULT (STDMETHODCALLTYPE *put_ZoomFactor)(WV2Controller* This, double zoomFactor);
  HRESULT (STDMETHODCALLTYPE *add_ZoomFactorChanged)(WV2Controller* This, void* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_ZoomFactorChanged)(WV2Controller* This, WV2EventRegistrationToken token);
  HRESULT (STDMETHODCALLTYPE *SetBoundsAndZoomFactor)(WV2Controller* This, RECT bounds, double zoomFactor);
  HRESULT (STDMETHODCALLTYPE *MoveFocus)(WV2Controller* This, int reason);
  HRESULT (STDMETHODCALLTYPE *add_MoveFocusRequested)(WV2Controller* This, void* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_MoveFocusRequested)(WV2Controller* This, WV2EventRegistrationToken token);
  HRESULT (STDMETHODCALLTYPE *add_GotFocus)(WV2Controller* This, void* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_GotFocus)(WV2Controller* This, WV2EventRegistrationToken token);
  HRESULT (STDMETHODCALLTYPE *add_LostFocus)(WV2Controller* This, void* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_LostFocus)(WV2Controller* This, WV2EventRegistrationToken token);
  HRESULT (STDMETHODCALLTYPE *add_AcceleratorKeyPressed)(WV2Controller* This, void* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_AcceleratorKeyPressed)(WV2Controller* This, WV2EventRegistrationToken token);
  HRESULT (STDMETHODCALLTYPE *get_ParentWindow)(WV2Controller* This, HWND* parentWindow);
  HRESULT (STDMETHODCALLTYPE *put_ParentWindow)(WV2Controller* This, HWND parentWindow);
  HRESULT (STDMETHODCALLTYPE *NotifyParentWindowPositionChanged)(WV2Controller* This);
  HRESULT (STDMETHODCALLTYPE *Close)(WV2Controller* This);
  HRESULT (STDMETHODCALLTYPE *get_CoreWebView2)(WV2Controller* This, WV2CoreWebView2** coreWebView2);
} WV2ControllerVtbl;

struct WV2Controller {
  const WV2ControllerVtbl* lpVtbl;
};

/* ICoreWebView2Settings */
typedef struct WV2SettingsVtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2Settings* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2Settings* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2Settings* This);
  HRESULT (STDMETHODCALLTYPE *get_IsScriptEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_IsScriptEnabled)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_IsWebMessageEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_IsWebMessageEnabled)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_AreDefaultScriptDialogsEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_AreDefaultScriptDialogsEnabled)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_IsStatusBarEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_IsStatusBarEnabled)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_AreDevToolsEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_AreDevToolsEnabled)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_AreDefaultContextMenusEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_AreDefaultContextMenusEnabled)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_AreHostObjectsAllowed)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_AreHostObjectsAllowed)(WV2Settings* This, BOOL value);
  HRESULT (STDMETHODCALLTYPE *get_IsZoomControlEnabled)(WV2Settings* This, BOOL* value);
  HRESULT (STDMETHODCALLTYPE *put_IsZoomControlEnabled)(WV2Settings* This, BOOL value);
} WV2SettingsVtbl;

struct WV2Settings {
  const WV2SettingsVtbl* lpVtbl;
};

/* ICoreWebView2 */
typedef struct WV2CoreWebView2Vtbl {
  HRESULT (STDMETHODCALLTYPE *QueryInterface)(WV2CoreWebView2* This, const GUID* riid, void** ppv);
  ULONG   (STDMETHODCALLTYPE *AddRef)(WV2CoreWebView2* This);
  ULONG   (STDMETHODCALLTYPE *Release)(WV2CoreWebView2* This);
  HRESULT (STDMETHODCALLTYPE *get_Settings)(WV2CoreWebView2* This, WV2Settings** settings);
  HRESULT (STDMETHODCALLTYPE *get_Source)(WV2CoreWebView2* This, LPWSTR* uri);
  HRESULT (STDMETHODCALLTYPE *Navigate)(WV2CoreWebView2* This, LPCWSTR uri);
  HRESULT (STDMETHODCALLTYPE *NavigateToString)(WV2CoreWebView2* This, LPCWSTR htmlContent);
  HRESULT (STDMETHODCALLTYPE *add_NavigationStarting)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_NavigationStarting)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_ContentLoading)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_ContentLoading)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_SourceChanged)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_SourceChanged)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_HistoryChanged)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_HistoryChanged)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_NavigationCompleted)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_NavigationCompleted)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_FrameNavigationStarting)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_FrameNavigationStarting)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_FrameNavigationCompleted)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_FrameNavigationCompleted)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_ScriptDialogOpening)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_ScriptDialogOpening)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_PermissionRequested)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_PermissionRequested)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *add_ProcessFailed)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_ProcessFailed)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *AddScriptToExecuteOnDocumentCreated)(WV2CoreWebView2* This, LPCWSTR javaScript, void* handler);
  HRESULT (STDMETHODCALLTYPE *RemoveScriptToExecuteOnDocumentCreated)(WV2CoreWebView2* This, LPCWSTR id);
  HRESULT (STDMETHODCALLTYPE *ExecuteScript)(WV2CoreWebView2* This, LPCWSTR javaScript, WV2ExecScriptCompletedHandler* handler);
  HRESULT (STDMETHODCALLTYPE *CapturePreview)(WV2CoreWebView2* This, int imageFormat, void* imageStream, void* handler);
  HRESULT (STDMETHODCALLTYPE *Reload)(WV2CoreWebView2* This);
  HRESULT (STDMETHODCALLTYPE *PostWebMessageAsJson)(WV2CoreWebView2* This, LPCWSTR webMessageAsJson);
  HRESULT (STDMETHODCALLTYPE *PostWebMessageAsString)(WV2CoreWebView2* This, LPCWSTR webMessageAsString);
  HRESULT (STDMETHODCALLTYPE *add_WebMessageReceived)(WV2CoreWebView2* This, WV2WebMessageHandler* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_WebMessageReceived)(WV2CoreWebView2* This, WV2EventRegistrationToken token);
  HRESULT (STDMETHODCALLTYPE *CallDevToolsProtocolMethod)(WV2CoreWebView2* This, LPCWSTR methodName, LPCWSTR parametersAsJson, void* handler);
  HRESULT (STDMETHODCALLTYPE *get_BrowserProcessId)(WV2CoreWebView2* This, UINT32* value);
  HRESULT (STDMETHODCALLTYPE *get_CanGoBack)(WV2CoreWebView2* This, BOOL* canGoBack);
  HRESULT (STDMETHODCALLTYPE *get_CanGoForward)(WV2CoreWebView2* This, BOOL* canGoForward);
  HRESULT (STDMETHODCALLTYPE *GoBack)(WV2CoreWebView2* This);
  HRESULT (STDMETHODCALLTYPE *GoForward)(WV2CoreWebView2* This);
  HRESULT (STDMETHODCALLTYPE *GetDevToolsProtocolEventReceiver)(WV2CoreWebView2* This, LPCWSTR eventName, void** receiver);
  HRESULT (STDMETHODCALLTYPE *Stop)(WV2CoreWebView2* This);
  HRESULT (STDMETHODCALLTYPE *add_NewWindowRequested)(WV2CoreWebView2* This, void* h, WV2EventRegistrationToken* t);
  HRESULT (STDMETHODCALLTYPE *remove_NewWindowRequested)(WV2CoreWebView2* This, WV2EventRegistrationToken t);
  HRESULT (STDMETHODCALLTYPE *get_DocumentTitle)(WV2CoreWebView2* This, LPWSTR* title);
  HRESULT (STDMETHODCALLTYPE *add_DocumentTitleChanged)(WV2CoreWebView2* This, WV2TitleChangedHandler* handler, WV2EventRegistrationToken* token);
  HRESULT (STDMETHODCALLTYPE *remove_DocumentTitleChanged)(WV2CoreWebView2* This, WV2EventRegistrationToken token);
} WV2CoreWebView2Vtbl;

struct WV2CoreWebView2 {
  const WV2CoreWebView2Vtbl* lpVtbl;
};

#endif /* _WIN32 */
#endif /* MYLANG_WEBVIEW2_ABI_H */
