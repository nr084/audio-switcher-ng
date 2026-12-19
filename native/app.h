#ifndef AUDIO_SWITCHER_APP_H
#define AUDIO_SWITCHER_APP_H
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdint.h>
#include <wchar.h>

#define APP_NAME L"Audio-Switcher-ng"
#define APP_VERSION L"1.2"
#define SILENT_UPDATE_FLAGS L"/VERYSILENT /SUPPRESSMSGBOXES /SP- /NORESTART /CLOSEAPPLICATIONS /NORESTARTAPPLICATIONS /AUDIOUPGRADE=1"
#define APP_MUTEX L"Local\\nr084.AudioSwitcherNg"
#define APP_SETTINGS L"Software\\nr084\\Audio-Switcher-ng"
#define MAX_ENDPOINTS 128
#define MAX_HOTKEYS 24
#define ID_LEN 512
#define ICON_LEN 520
#define WM_TRAY (WM_APP + 1)
#define WM_AUDIO (WM_APP + 2)
#define WM_UPDATE (WM_APP + 3)
#define WM_OPEN_APP (WM_APP + 4)

typedef struct {
    WCHAR id[ID_LEN], name[256], icon[ICON_LEN];
    DWORD state;
    BOOL input, is_default, communications;
} Device;

typedef struct {
    HRESULT problem;
    HRESULT switch_result;
    BOOL switched;
    unsigned count;
    Device devices[MAX_ENDPOINTS];
} Snapshot;

typedef struct { WCHAR id[ID_LEN]; UINT modifiers, key; } Hotkey;
typedef struct {
    DWORD russian, language_set, theme, close_to_tray, autostart, minimized, dual, disabled, disconnected, hotkeys_enabled, auto_update;
    ULONGLONG updated;
    WCHAR startup[2][ID_LEN], favorites[MAX_ENDPOINTS][ID_LEN];
    Hotkey hotkeys[MAX_HOTKEYS];
} Preferences;

typedef enum { UPDATE_CURRENT, UPDATE_OFFER, UPDATE_ERROR, UPDATE_LAUNCHED } UpdateStatus;
typedef struct {
    UpdateStatus status;
    WCHAR version[32];
    WCHAR url[512];
    WCHAR digest[65];
    DWORD size;
    DWORD error;
} UpdateResult;

BOOL audio_start(HWND window, const Preferences *prefs);
BOOL audio_switch(const WCHAR *id, BOOL communications, BOOL dual);
void audio_stop(void);
void update_start(HWND window, const UpdateResult *offer);
void update_cleanup(void);
#endif
