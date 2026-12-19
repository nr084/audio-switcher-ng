#include "app.h"
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>

#define DPI_BASE 96
#define TRAY_ID 1
#define TIMER_CLICK 1
#define TIMER_UPDATE 2
#define TIMER_AUDIO 3
#define SECOND_100NS 10000000ULL
#define DAY_100NS (86400ULL * SECOND_100NS)
#define STATE_ACTIVE 1
#define STATE_DISABLED 2

enum { TAB_OUTPUT, TAB_INPUT, TAB_SETTINGS, TAB_KEYS, TAB_ABOUT };
enum { ACT_TAB=1, ACT_DEVICE, ACT_PREF, ACT_SOUND, ACT_CHECK, ACT_INSTALL, ACT_LINK, ACT_KEY_NEW, ACT_KEY_EDIT, ACT_FAVORITE };
enum { PREF_LANG, PREF_THEME, PREF_CLOSE, PREF_AUTO, PREF_MIN, PREF_DUAL, PREF_DISABLED, PREF_DISCONNECTED, PREF_KEYS, PREF_UPDATE };
enum { IDM_DEVICE=1000, IDM_SWITCH=2000, IDM_OPEN, IDM_EXIT, IDM_DEFAULT, IDM_CALLS, IDM_START, IDM_FAVORITE, IDM_KEY, IDM_REMOVE, IDM_CHECK };
enum { ID_UPDATE_YES = 700, ID_UPDATE_LATER };

typedef struct { RECT rect; int action, index; } Hit;
typedef struct { WCHAR path[ICON_LEN]; HICON icon; } Icon;
typedef struct {
    COLORREF background, surface, raised, text, muted, line, accent, tint, white, danger;
} Palette;
typedef struct { WCHAR title[512]; BOOL separator, checked; } MenuRow;

static HWND window;
static Preferences prefs;
static Snapshot *snapshot;
static HINSTANCE module;
static HANDLE mutex;
static HFONT regular, caption, heading, strong;
static HICON brand, task_icon, about_icon;
static int about_icon_size;
static WCHAR task_id[ID_LEN], task_path[ICON_LEN];
static Icon icons[64];
static unsigned icon_count;
static UINT dpi = DPI_BASE, taskbar_created;
static int page, scroll_row, keyboard_row = -1;
static int binding_position = -1;
static BOOL capture_key, delayed_click, double_release, tray_ready, audio_busy, audio_slow, update_busy, install_busy;
static WCHAR capture_id[ID_LEN], status[256], update_status[256], offered_version[32];
static UpdateResult offer;
static Hit hits[2*MAX_ENDPOINTS+32];
static unsigned hit_count;
static POINT mouse = {-1,-1};
static DWORD colors_dark;
#ifdef AUDIO_SWITCHER_VERIFY
static BOOL verification;
#endif

static const WCHAR *tr(const WCHAR *ru, const WCHAR *en) { return prefs.russian ? ru : en; }
static int dp(int value) { return MulDiv(value, dpi, DPI_BASE); }
static void redraw(void) { if (window) InvalidateRect(window, NULL, FALSE); }

static void setting(HKEY key, const WCHAR *name, void *data, DWORD size, DWORD type, BOOL save) {
    if (save) RegSetValueExW(key, name, 0, type, data, size);
    else { DWORD flags = type == REG_DWORD ? RRF_RT_REG_DWORD : type == REG_QWORD ? RRF_RT_REG_QWORD : RRF_RT_REG_BINARY;
        RegGetValueW(key, NULL, name, flags | RRF_ZEROONFAILURE, NULL, data, &size); }
}

static void config(BOOL save) {
    HKEY key;
    if ((save ? RegCreateKeyExW(HKEY_CURRENT_USER, APP_SETTINGS, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL)
              : RegOpenKeyExW(HKEY_CURRENT_USER, APP_SETTINGS, 0, KEY_QUERY_VALUE, &key)) != ERROR_SUCCESS) return;
#define WIDE_INNER(s) L##s
#define WIDE(s) WIDE_INNER(s)
#define LOAD_FIELD(member, type) do { __pragma(warning(suppress: 4127))     if (save || RegQueryValueExW(key, WIDE(#member), NULL, NULL, NULL, NULL) == ERROR_SUCCESS)         setting(key, WIDE(#member), &prefs.member, sizeof(prefs.member), type, save); } while (0)
    LOAD_FIELD(russian,REG_DWORD); LOAD_FIELD(language_set,REG_DWORD); LOAD_FIELD(theme,REG_DWORD);
    LOAD_FIELD(close_to_tray,REG_DWORD); LOAD_FIELD(autostart,REG_DWORD); LOAD_FIELD(minimized,REG_DWORD);
    LOAD_FIELD(dual,REG_DWORD); LOAD_FIELD(disabled,REG_DWORD); LOAD_FIELD(disconnected,REG_DWORD);
    LOAD_FIELD(hotkeys_enabled,REG_DWORD); LOAD_FIELD(auto_update,REG_DWORD); LOAD_FIELD(updated,REG_QWORD);
    LOAD_FIELD(startup,REG_BINARY); LOAD_FIELD(favorites,REG_BINARY); LOAD_FIELD(hotkeys,REG_BINARY);
#undef LOAD_FIELD
    RegCloseKey(key);
}

static BOOL system_dark(void) {
    if (prefs.theme) return prefs.theme == 2;
    DWORD value = 1, bytes = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &value, &bytes);
    return value == 0;
}

static Palette palette(void) {
    if (colors_dark) return (Palette){RGB(20,23,29),RGB(29,34,43),RGB(39,46,57),RGB(242,246,252),RGB(162,174,191),
        RGB(56,65,77),RGB(115,167,255),RGB(38,59,90),RGB(14,26,44),RGB(255,157,150)};
    return (Palette){RGB(245,247,251),RGB(255,255,255),RGB(237,241,247),RGB(24,33,49),RGB(81,97,119),
        RGB(216,225,237),RGB(30,83,187),RGB(225,236,255),RGB(255,255,255),RGB(165,46,40)};
}

static void theme(void) {
    colors_dark = system_dark();
    BOOL enabled = colors_dark != 0;
    if (FAILED(DwmSetWindowAttribute(window, 20, &enabled, sizeof(enabled)))) {
        DwmSetWindowAttribute(window, 19, &enabled, sizeof(enabled));
    }
    redraw();
}

static void fonts(void) {
    if (regular) DeleteObject(regular);
    if (caption) DeleteObject(caption);
    if (heading) DeleteObject(heading);
    if (strong) DeleteObject(strong);
    regular = CreateFontW(-dp(15),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    caption = CreateFontW(-dp(13),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    strong = CreateFontW(-dp(14),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    heading = CreateFontW(-dp(26),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
}

static RECT box(int x, int y, int w, int h) { return (RECT){x,y,x+w,y+h}; }

static void solid(HDC dc, RECT rect, COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&rect,GetStockObject(DC_BRUSH));
}

static void rounded(HDC dc, RECT rect, int radius, COLORREF fill, COLORREF border) {
    HGDIOBJ brush = SelectObject(dc,GetStockObject(DC_BRUSH));
    HGDIOBJ pen = SelectObject(dc,GetStockObject(DC_PEN));
    SetDCBrushColor(dc,fill); SetDCPenColor(dc,border);
    RoundRect(dc,rect.left,rect.top,rect.right,rect.bottom,dp(radius),dp(radius));
    SelectObject(dc,pen); SelectObject(dc,brush);
}

static void label(HDC dc, HFONT font, COLORREF color, RECT rect, const WCHAR *value, UINT flags) {
    HGDIOBJ prev = SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
    DrawTextW(dc,value,-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|flags);
    SelectObject(dc,prev);
}

static void hit(RECT rect, int action, int index) {
    if (hit_count < ARRAYSIZE(hits)) hits[hit_count++] = (Hit){rect,action,index};
}

static void button(HDC dc, Palette p, RECT rect, const WCHAR *title, BOOL primary, int action, int index) {
    COLORREF fill = primary ? p.accent : (PtInRect(&rect,mouse) ? p.tint : p.raised);
    rounded(dc,rect,14,fill,fill);
    label(dc,strong,primary ? p.white : p.text,rect,title,DT_CENTER);
    if (action) hit(rect,action,index);
}

static BOOL favorite(const WCHAR *id) {
    for (unsigned i=0; i<ARRAYSIZE(prefs.favorites); ++i) if (!wcscmp(prefs.favorites[i],id)) return TRUE;
    return FALSE;
}

static void toggle_favorite(const WCHAR *id) {
    unsigned empty = ARRAYSIZE(prefs.favorites);
    for (unsigned i=0; i<ARRAYSIZE(prefs.favorites); ++i) {
        if (!wcscmp(prefs.favorites[i],id)) { prefs.favorites[i][0]=0; return; }
        if (!prefs.favorites[i][0] && empty == ARRAYSIZE(prefs.favorites)) empty=i;
    }
    if (empty < ARRAYSIZE(prefs.favorites)) wcscpy_s(prefs.favorites[empty],ID_LEN,id);
}

static const Device *find_device(const WCHAR *id) {
    if (snapshot) for (unsigned i=0; i<snapshot->count; ++i) if (!wcscmp(snapshot->devices[i].id,id)) return &snapshot->devices[i];
    return NULL;
}

static HICON extract(const WCHAR *location, int size) {
    WCHAR path[ICON_LEN], expanded[MAX_PATH];
    if (!location[0]) return NULL;
    wcscpy_s(path,ARRAYSIZE(path),location);
    WCHAR *comma=wcsrchr(path,L',');
    int index=0;
    if (comma) { *comma++=0; index=_wtoi(comma); }
    WCHAR *first = path + (path[0]==L'@');
    if (*first==L'"') { ++first; WCHAR *end=wcsrchr(first,L'"'); if (end) *end=0; }
    DWORD n=ExpandEnvironmentStringsW(first,expanded,ARRAYSIZE(expanded));
    if (!n || n>ARRAYSIZE(expanded) || expanded[1]!=L':') return NULL;
    HICON icon=NULL;
    return PrivateExtractIconsW(expanded,index,size,size,&icon,NULL,1,0)==1 ? icon : NULL;
}

static HICON row_icon(const WCHAR *location) {
    if (!location[0]) return brand;
    for (unsigned i=0; i<icon_count; ++i) if (!wcscmp(icons[i].path,location)) return icons[i].icon ? icons[i].icon : brand;
    if (icon_count==ARRAYSIZE(icons)) return brand;
    Icon *item=&icons[icon_count++];
    wcscpy_s(item->path,ARRAYSIZE(item->path),location);
    item->icon=extract(location,dp(31));
    return item->icon ? item->icon : brand;
}

static void clear_icons(void) {
    for (unsigned i=0; i<icon_count; ++i) if (icons[i].icon) DestroyIcon(icons[i].icon);
    icon_count=0;
    if (about_icon) DestroyIcon(about_icon);
    about_icon=NULL;
    about_icon_size=0;
}

static void tray_icon(BOOL rebuild) {
    const Device *d=NULL;
    if (snapshot) for (unsigned i=0; i<snapshot->count; ++i) {
        const Device *item=&snapshot->devices[i];
        if (!item->input && item->is_default) { d=item; break; }
    }
    const WCHAR *id=d?d->id:L"", *path=d?d->icon:L"";
    if (!rebuild && tray_ready && !wcscmp(task_id,id) && !wcscmp(task_path,path)) return;
    wcscpy_s(task_id,ARRAYSIZE(task_id),id);
    wcscpy_s(task_path,ARRAYSIZE(task_path),path);
    HICON image=extract(path,GetSystemMetricsForDpi(SM_CXSMICON,dpi));
    NOTIFYICONDATAW data={sizeof(data)};
    data.hWnd=window; data.uID=TRAY_ID; data.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    data.uCallbackMessage=WM_TRAY; data.hIcon=image?image:brand;
    if (d) _snwprintf_s(data.szTip,ARRAYSIZE(data.szTip),_TRUNCATE,L"%s · %s",APP_NAME,d->name);
    else wcscpy_s(data.szTip,ARRAYSIZE(data.szTip),APP_NAME);
    BOOL ok=Shell_NotifyIconW(tray_ready?NIM_MODIFY:NIM_ADD,&data);
    if (!ok && tray_ready) ok=Shell_NotifyIconW(NIM_ADD,&data);
    tray_ready=ok;
    if (task_icon) DestroyIcon(task_icon);
    task_icon=image;
}

static void focus_window(void) {
    ShowWindow(window,IsIconic(window)?SW_RESTORE:SW_SHOW);
    if (SetForegroundWindow(window) || GetForegroundWindow()==window) SetFocus(window);
    else {
        FLASHWINFO flash={sizeof(flash),window,FLASHW_TRAY,2,0};
        FlashWindowEx(&flash);
    }
}

static void select_audio(const WCHAR *id, BOOL calls) {
    if (audio_busy) return;
    if (audio_switch(id,calls,prefs.dual)) {
        audio_busy=TRUE; audio_slow=FALSE; status[0]=0;
        SetTimer(window,TIMER_AUDIO,4000,NULL);
        redraw();
    }
}

static void cycle_output(void) {
    if (!snapshot) return;
    BOOL use_favorites=FALSE;
    for (unsigned i=0;i<snapshot->count;++i) {
        const Device *d=&snapshot->devices[i];
        if (!d->input && d->state==STATE_ACTIVE && favorite(d->id)) { use_favorites=TRUE; break; }
    }
    const Device *first=NULL, *next=NULL;
    BOOL past=FALSE;
    for (unsigned i=0;i<snapshot->count;++i) {
        const Device *d=&snapshot->devices[i];
        if (d->input || d->state!=STATE_ACTIVE || (use_favorites && !favorite(d->id))) continue;
        if (!first) first=d;
        if (past) { next=d; break; }
        if (d->is_default) past=TRUE;
    }
    if (!next) next=first;
    if (next && !next->is_default) select_audio(next->id,FALSE);
}

static BOOL measure_menu(MEASUREITEMSTRUCT *item) {
    if (item->CtlType!=ODT_MENU || !item->itemData) return FALSE;
    const MenuRow *row=(const MenuRow *)item->itemData;
    HDC dc=GetDC(window);
    SIZE text={0};
    if (dc) {
        HGDIOBJ font=SelectObject(dc,regular);
        GetTextExtentPoint32W(dc,row->title,(int)wcslen(row->title),&text);
        SelectObject(dc,font);
        ReleaseDC(window,dc);
    }
    item->itemWidth=(UINT)min(dp(480),max(dp(180),text.cx+dp(50)));
    item->itemHeight=(UINT)dp(row->separator?10:29);
    return TRUE;
}

static BOOL draw_menu(const DRAWITEMSTRUCT *item) {
    if (item->CtlType!=ODT_MENU || !item->itemData) return FALSE;
    const MenuRow *row=(const MenuRow *)item->itemData;
    Palette p=palette();
    RECT rect=item->rcItem;
    BOOL disabled=(item->itemState&(ODS_DISABLED|ODS_GRAYED))!=0;
    solid(item->hDC,rect,p.surface);
    if (row->separator) {
        solid(item->hDC,box(rect.left+dp(8),rect.top+(rect.bottom-rect.top)/2,
            rect.right-rect.left-dp(16),dp(1)),p.line);
        return TRUE;
    }
    if (!disabled && (item->itemState&ODS_SELECTED)) {
        RECT highlight=rect; InflateRect(&highlight,-dp(4),-dp(1));
        rounded(item->hDC,highlight,9,p.tint,p.tint);
    }
    if (row->checked || (item->itemState&ODS_CHECKED)) {
        int x=rect.left+dp(9), y=rect.top+(rect.bottom-rect.top-dp(18))/2;
        rounded(item->hDC,box(x,y,dp(18),dp(18)),7,p.tint,p.tint);
        HPEN pen=CreatePen(PS_SOLID,max(1,dp(2)),p.accent);
        if (pen) {
            HGDIOBJ before=SelectObject(item->hDC,pen);
            POINT tick[]={{x+dp(4),y+dp(9)},{x+dp(8),y+dp(13)},{x+dp(14),y+dp(5)}};
            Polyline(item->hDC,tick,ARRAYSIZE(tick));
            SelectObject(item->hDC,before);
            DeleteObject(pen);
        }
    }
    rect.left+=dp(33);
    rect.right-=dp(10);
    label(item->hDC,disabled?caption:regular,disabled?p.muted:p.text,rect,row->title,0);
    return TRUE;
}

static UINT popup(HMENU menu, POINT point) {
    int count=GetMenuItemCount(menu);
    MenuRow *rows=count>0?calloc((size_t)count,sizeof(*rows)):NULL;
    HBRUSH background=NULL;
    if (rows) {
        background=CreateSolidBrush(palette().surface);
        MENUINFO style={sizeof(style),MIM_BACKGROUND};
        style.hbrBack=background;
        if (background) SetMenuInfo(menu,&style);
        for (int i=0;i<count;++i) {
            MENUITEMINFOW info={sizeof(info),MIIM_FTYPE|MIIM_STATE};
            if (!GetMenuItemInfoW(menu,i,TRUE,&info)) continue;
            MenuRow *row=&rows[i];
            row->separator=(info.fType&MFT_SEPARATOR)!=0;
            row->checked=(info.fState&MFS_CHECKED)!=0;
            WCHAR text[512];
            int length=GetMenuStringW(menu,(UINT)i,text,ARRAYSIZE(text),MF_BYPOSITION);
            unsigned to=0;
            for (int from=0;from<length && to+1<ARRAYSIZE(row->title);++from) {
                if (text[from]==L'&' && from+1<length && text[from+1]==L'&') ++from;
                row->title[to++]=text[from];
            }
            info.fMask|=MIIM_DATA;
            info.dwItemData=(ULONG_PTR)row;
            info.fType=(info.fType&~MFT_SEPARATOR)|MFT_OWNERDRAW;
            if (row->separator) info.fState|=MFS_DISABLED;
            SetMenuItemInfoW(menu,i,TRUE,&info);
        }
    }
    SetForegroundWindow(window);
    UINT selection=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,window,NULL);
    PostMessageW(window,WM_NULL,0,0); DestroyMenu(menu);
    if (background) DeleteObject(background);
    free(rows);
    return selection;
}

static void menu_label(const WCHAR *name, WCHAR out[512]) {
    size_t written=0;
    for (;*name && written+2<512;++name) {
        if (*name==L'&') out[written++]=L'&';
        out[written++]=*name;
    }
    out[written]=0;
}

static void check_update(BOOL manual);
static void change_page(int target);

static void tray_menu(POINT point) {
    HMENU menu=CreatePopupMenu();
    if (!menu) return;
    WCHAR (*ids)[ID_LEN]=calloc(MAX_ENDPOINTS,sizeof(*ids));
    if (!ids) { DestroyMenu(menu); return; }
    unsigned count=0;
    if (snapshot) for (unsigned flow=0;flow<2;++flow) {
        unsigned start=count;
        for (unsigned i=0;i<snapshot->count;++i) {
            const Device *d=&snapshot->devices[i];
            if (d->input!=(BOOL)flow || d->state!=STATE_ACTIVE) continue;
            WCHAR name[512]; menu_label(d->name,name);
            AppendMenuW(menu,MF_STRING|(d->is_default?MF_CHECKED:0),IDM_DEVICE+count,name);
            wcscpy_s(ids[count++],ID_LEN,d->id);
        }
        if (count>start) AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    }
    AppendMenuW(menu,MF_STRING,IDM_SWITCH,tr(L"Переключить",L"Switch"));
    AppendMenuW(menu,MF_STRING,IDM_OPEN,tr(L"Открыть",L"Open"));
    AppendMenuW(menu,MF_STRING|(update_busy?MF_GRAYED:0),IDM_CHECK,tr(L"Проверить обновления",L"Check for updates"));
    AppendMenuW(menu,MF_STRING,IDM_EXIT,tr(L"Выход",L"Quit"));
    UINT command=popup(menu,point);
    if (command==IDM_SWITCH) cycle_output();
    else if (command==IDM_OPEN) focus_window();
    else if (command==IDM_CHECK) { change_page(TAB_ABOUT); focus_window(); check_update(TRUE); }
    else if (command==IDM_EXIT) DestroyWindow(window);
    else if (command>=IDM_DEVICE && command<IDM_DEVICE+count) select_audio(ids[command-IDM_DEVICE],FALSE);
    free(ids);
}

static void register_hotkeys(void) {
    for (int i=0;i<MAX_HOTKEYS;++i) UnregisterHotKey(window,i+1);
    if (!prefs.hotkeys_enabled || capture_key) return;
    for (int i=0;i<MAX_HOTKEYS;++i) {
        const Hotkey *h=&prefs.hotkeys[i];
        if (h->key && !RegisterHotKey(window,i+1,h->modifiers|MOD_NOREPEAT,h->key)) {
            wcscpy_s(status,ARRAYSIZE(status),tr(L"Одно из сочетаний уже занято в Windows",L"A shortcut is already in use in Windows"));
        }
    }
}

static void describe_key(const Hotkey *h, WCHAR text[80]) {
    text[0]=0;
    if (h->modifiers&MOD_CONTROL) wcscat_s(text,80,L"Ctrl + ");
    if (h->modifiers&MOD_ALT) wcscat_s(text,80,L"Alt + ");
    if (h->modifiers&MOD_SHIFT) wcscat_s(text,80,L"Shift + ");
    if (h->modifiers&MOD_WIN) wcscat_s(text,80,L"Win + ");
    WCHAR key[16];
    if (h->key>=VK_F1 && h->key<=VK_F24) swprintf_s(key,ARRAYSIZE(key),L"F%u",h->key-VK_F1+1);
    else swprintf_s(key,ARRAYSIZE(key),L"%c",(WCHAR)h->key);
    wcscat_s(text,80,key);
}

static void capture(const WCHAR *id, int index) {
    if (index<0) {
        for (int i=0;i<MAX_HOTKEYS;++i) if (!prefs.hotkeys[i].key) { index=i; break; }
    }
    if (index<0) return;
    wcscpy_s(capture_id,ARRAYSIZE(capture_id),id);
    binding_position=index; capture_key=TRUE; page=TAB_KEYS;
    register_hotkeys(); redraw();
}

static void device_menu(const Device *device, POINT point) {
    Device d=*device;
    HMENU menu=CreatePopupMenu();
    if (!menu) return;
    UINT inactive=d.state==STATE_ACTIVE?0:MF_GRAYED;
    AppendMenuW(menu,MF_STRING|inactive|(d.is_default?MF_CHECKED:0),IDM_DEFAULT,tr(L"Устройство по умолчанию",L"Default device"));
    AppendMenuW(menu,MF_STRING|inactive|(d.communications?MF_CHECKED:0),IDM_CALLS,tr(L"Устройство связи",L"Communications device"));
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING|(!wcscmp(prefs.startup[d.input],d.id)?MF_CHECKED:0),IDM_START,tr(L"Выбирать при запуске",L"Select on startup"));
    if (!d.input) AppendMenuW(menu,MF_STRING|(favorite(d.id)?MF_CHECKED:0),IDM_FAVORITE,tr(L"Избранный выход",L"Favorite output"));
    AppendMenuW(menu,MF_STRING,IDM_KEY,tr(L"Назначить горячую клавишу",L"Assign shortcut"));
    switch (popup(menu,point)) {
    case IDM_DEFAULT: select_audio(d.id,FALSE); break;
    case IDM_CALLS: select_audio(d.id,TRUE); break;
    case IDM_START:
        if (!wcscmp(prefs.startup[d.input],d.id)) prefs.startup[d.input][0]=0;
        else wcscpy_s(prefs.startup[d.input],ID_LEN,d.id);
        config(TRUE); break;
    case IDM_FAVORITE: toggle_favorite(d.id); config(TRUE); break;
    case IDM_KEY: capture(d.id,-1); break;
    }
    redraw();
}

static ULONGLONG wall_clock(void) {
    FILETIME time;
    GetSystemTimeAsFileTime(&time);
    return ((ULONGLONG)time.dwHighDateTime<<32)|time.dwLowDateTime;
}

static void check_update(BOOL manual) {
    if (update_busy) return;
    ULONGLONG now=wall_clock();
    if (!manual && (!prefs.auto_update || (prefs.updated && (now<=prefs.updated || now-prefs.updated<DAY_100NS)))) return;
    prefs.updated=now; config(TRUE);
    update_busy=TRUE;
    wcscpy_s(update_status,ARRAYSIZE(update_status),tr(L"Проверяю обновления…",L"Checking for updates…"));
    update_start(window,NULL); redraw();
}

static void install_update(void) {
    if (update_busy || offer.status!=UPDATE_OFFER) return;
    install_busy=update_busy=TRUE;
    wcscpy_s(update_status,ARRAYSIZE(update_status),tr(L"Загружаю установщик…",L"Downloading setup…"));
    update_start(window,&offer); redraw();
}

static void update_result(UpdateResult *result, DWORD fallback) {
    update_busy=FALSE;
    if (result && result->status==UPDATE_LAUNCHED) {
        free(result); DestroyWindow(window); return;
    }
    if (result && result->status==UPDATE_OFFER) {
        offer=*result;
        swprintf_s(update_status,ARRAYSIZE(update_status),tr(L"Доступна версия %s",L"Version %s is available"),offer.version);
        if (wcscmp(offered_version,offer.version)) {
            wcscpy_s(offered_version,ARRAYSIZE(offered_version),offer.version);
            NOTIFYICONDATAW notification={sizeof(notification)};
            notification.hWnd=window; notification.uID=TRAY_ID; notification.uFlags=NIF_INFO;
            notification.dwInfoFlags=NIIF_INFO;
            wcscpy_s(notification.szInfoTitle,ARRAYSIZE(notification.szInfoTitle),APP_NAME);
            swprintf_s(notification.szInfo,ARRAYSIZE(notification.szInfo),tr(L"Доступна версия %s. Нажмите, чтобы открыть обновление.",L"Version %s is available. Click to open the update."),offer.version);
            BOOL notified=tray_ready&&Shell_NotifyIconW(NIM_MODIFY,&notification);
            if (IsWindowVisible(window) || !notified) {
                if (!notified) focus_window();
                page=TAB_ABOUT;
                TASKDIALOG_BUTTON buttons[2]={{ID_UPDATE_YES,tr(L"Установить",L"Install")},{ID_UPDATE_LATER,tr(L"Позже",L"Later")}};
                TASKDIALOGCONFIG dialog={sizeof(dialog)};
                dialog.hwndParent=window; dialog.pszWindowTitle=APP_NAME;
                dialog.pszMainInstruction=update_status; dialog.pButtons=buttons;
                dialog.cButtons=ARRAYSIZE(buttons); dialog.nDefaultButton=ID_UPDATE_LATER; dialog.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION;
                int chosen=0; TaskDialogIndirect(&dialog,&chosen,NULL,NULL);
                if (chosen==ID_UPDATE_YES) install_update();
            }
        }
    } else if (result && result->status==UPDATE_CURRENT) {
        ZeroMemory(&offer,sizeof(offer));
        wcscpy_s(update_status,ARRAYSIZE(update_status),tr(L"Установлена актуальная версия",L"You're up to date"));
    } else {
        swprintf_s(update_status,ARRAYSIZE(update_status),tr(L"Не удалось %s · %lu",L"Could not %s · %lu"),
            install_busy?tr(L"загрузить установщик",L"download setup"):tr(L"проверить обновления",L"check for updates"),
            result?result->error:fallback);
    }
    install_busy=FALSE;
    free(result); redraw();
}


static const WCHAR *page_title(void) {
    switch (page) {
    case TAB_OUTPUT: return tr(L"Устройства вывода",L"Playback devices");
    case TAB_INPUT: return tr(L"Устройства записи",L"Recording devices");
    case TAB_SETTINGS: return tr(L"Настройки",L"Preferences");
    case TAB_KEYS: return tr(L"Горячие клавиши",L"Keyboard shortcuts");
    default: return APP_NAME;
    }
}

static void panel_title(HDC dc, Palette p, int x, int w, const WCHAR *subtitle) {
    label(dc,heading,p.text,box(x,dp(75),w,dp(35)),page_title(),0);
    label(dc,caption,p.muted,box(x,dp(111),w,dp(23)),subtitle,0);
}

static void tabs(HDC dc, Palette p, int x, int width) {
    const WCHAR *titles[]={tr(L"Вывод",L"Playback"),tr(L"Запись",L"Recording"),
        tr(L"Настройки",L"Settings"),tr(L"Клавиши",L"Shortcuts"),tr(L"О программе",L"About")};
    const int gap=dp(4), available=width-gap*4;
    int widths[5], total=0, used=0;
    HGDIOBJ font=SelectObject(dc,strong);
    for (int i=0;i<5;++i) {
        SIZE text={0};
        GetTextExtentPoint32W(dc,titles[i],(int)wcslen(titles[i]),&text);
        widths[i]=text.cx+dp(19); total+=widths[i];
    }
    SelectObject(dc,font);
    solid(dc,box(x,dp(60),width,dp(1)),p.line);
    for (int i=0;i<5;++i) {
        int segment=i==4?available-used:MulDiv(widths[i],available,total);
        RECT cell=box(x+used+i*gap,dp(17),segment,dp(36));
        BOOL active=page==i;
        if (active || PtInRect(&cell,mouse)) {
            COLORREF fill=active?p.tint:p.raised;
            rounded(dc,cell,12,fill,fill);
        }
        if (active) {
            int marker=min(segment,dp(26));
            rounded(dc,box(cell.left+(segment-marker)/2,dp(58),marker,dp(3)),4,p.accent,p.accent);
        }
        label(dc,strong,active?p.accent:p.muted,cell,titles[i],DT_CENTER);
        hit(cell,ACT_TAB,i);
        used+=segment;
    }
}

static void draw_devices(HDC dc, Palette p, int x, int width, int height) {
    panel_title(dc,p,x,width,page==TAB_INPUT
        ? tr(L"Выберите микрофон для записи",L"Choose a microphone for recording")
        : tr(L"Выберите, где будет звучать системное аудио",L"Choose where Windows plays audio"));
    int top=dp(147), bottom=height-dp(49), shown=0, total=0;
    int rows=(bottom-top)/dp(61);
    int visible[MAX_ENDPOINTS];
    if (snapshot) for (unsigned i=0;i<snapshot->count;++i) {
        const Device *d=&snapshot->devices[i];
        if (d->input!=(page==TAB_INPUT)) continue;
        if (d->state!=STATE_ACTIVE && (d->state==STATE_DISABLED?!prefs.disabled:!prefs.disconnected)) continue;
        visible[total++]=(int)i;
    }
    int max_scroll=total>rows?total-rows:0;
    if (scroll_row>max_scroll) scroll_row=max_scroll;
    if (scroll_row<0) scroll_row=0;
    for (int pos=scroll_row;pos<total && shown<rows;++pos,++shown) {
        int i=visible[pos]; const Device *d=&snapshot->devices[i];
        RECT row=box(x,top,width,dp(55));
        BOOL hover=PtInRect(&row,mouse);
        COLORREF fill=d->is_default?p.tint:(hover?p.raised:p.surface);
        rounded(dc,row,17,fill,keyboard_row==i?p.accent:p.line);
        DrawIconEx(dc,x+dp(12),top+dp(12),row_icon(d->icon),dp(31),dp(31),0,NULL,DI_NORMAL);
        int detail_width=width-dp(d->input?68:104);
        label(dc,regular,d->state==STATE_ACTIVE?p.text:p.muted,box(x+dp(53),top+dp(5),detail_width,dp(24)),d->name,0);
        const WCHAR *description=d->is_default?tr(L"По умолчанию",L"Default device"):
            d->communications?tr(L"Для связи",L"For communications"):
            d->state==STATE_ACTIVE?tr(L"Готово",L"Ready"):
            d->state==STATE_DISABLED?tr(L"Отключено",L"Disabled"):tr(L"Отсоединено",L"Disconnected");
        WCHAR detail[128];
        swprintf_s(detail,ARRAYSIZE(detail),L"%s%s%s",description,
            d->is_default&&d->communications?tr(L"  ·  Связь",L"  ·  Communications"):L"",
            !wcscmp(prefs.startup[d->input],d->id)?tr(L"  ·  При запуске",L"  ·  On startup"):L"");
        label(dc,caption,d->is_default?p.accent:p.muted,box(x+dp(53),top+dp(29),detail_width,dp(19)),detail,0);
        if (!d->input) {
            BOOL selected=favorite(d->id);
            RECT star=box(row.right-dp(44),top+dp(9),dp(35),dp(36));
            if (PtInRect(&star,mouse)) rounded(dc,star,11,p.raised,p.raised);
            COLORREF color=selected?(colors_dark?RGB(255,201,87):RGB(164,105,4)):p.muted;
            label(dc,regular,color,star,selected?L"★":L"☆",DT_CENTER);
            hit(star,ACT_FAVORITE,i);
        }
        hit(row,ACT_DEVICE,i); top+=dp(61);
    }
    if (!total) label(dc,regular,p.muted,box(x,top,width,dp(36)),
        snapshot?tr(L"Нет доступных устройств",L"No devices available"):tr(L"Загружаю устройства…",L"Loading devices…"),0);
    if (total>rows && rows>0) {
        int track=bottom-dp(147), height_bar=max(dp(22),track*rows/total);
        int start=dp(147)+(track-height_bar)*scroll_row/max_scroll;
        RECT thumb=box(x+width+dp(4),start,dp(3),height_bar);
        rounded(dc,thumb,4,p.muted,p.muted);
    }
    button(dc,p,box(x,height-dp(37),dp(221),dp(28)),tr(L"Настройка звука Windows",L"Windows sound settings"),FALSE,ACT_SOUND,0);
    if (audio_busy) label(dc,caption,audio_slow?p.danger:p.muted,box(x+dp(231),height-dp(37),width-dp(231),dp(28)),
        audio_slow?tr(L"Windows долго отвечает…",L"Waiting for Windows…"):tr(L"Переключаю…",L"Switching…"),0);
}

static void pref_row(HDC dc, Palette p, int x, int width, int y, const WCHAR *title, const WCHAR *value, BOOL toggle, BOOL on, int index) {
    RECT row=box(x,y,width,dp(33));
    COLORREF fill=PtInRect(&row,mouse)?p.raised:p.surface;
    rounded(dc,row,11,fill,fill);
    label(dc,caption,p.text,box(x+dp(11),y,width-dp(105),dp(33)),title,0);
    if (toggle) {
        int right=x+width-dp(12);
        RECT track=box(right-dp(32),y+dp(8),dp(32),dp(17));
        rounded(dc,track,18,on?p.accent:p.line,on?p.accent:p.line);
        RECT knob=box(track.left+dp(on?16:2),track.top+dp(2),dp(13),dp(13));
        rounded(dc,knob,15,RGB(255,255,255),RGB(255,255,255));
    } else label(dc,strong,p.accent,box(x+width-dp(106),y,dp(93),dp(33)),value,DT_RIGHT);
    hit(row,ACT_PREF,index);
}

static void draw_settings(HDC dc, Palette p, int x, int width, int height) {
    panel_title(dc,p,x,width,tr(L"Оформление, запуск и поведение",L"Appearance, launch and behavior"));
    const WCHAR *title[]={
        tr(L"Язык",L"Language"),tr(L"Тема",L"Theme"),tr(L"Закрывать окно в трей",L"Close window to tray"),
        tr(L"Запускать вместе с Windows",L"Start with Windows"),tr(L"Запускать в трее",L"Start in tray"),
        tr(L"Переключать также устройство связи",L"Switch communications device as well"),
        tr(L"Показывать отключённые устройства",L"Show disabled devices"),
        tr(L"Показывать отсоединённые устройства",L"Show disconnected devices"),
        tr(L"Глобальные горячие клавиши",L"Global shortcuts"),tr(L"Автоматическая проверка обновлений",L"Automatically check for updates")
    };
    DWORD values[]={0,0,prefs.close_to_tray,prefs.autostart,prefs.minimized,prefs.dual,prefs.disabled,prefs.disconnected,prefs.hotkeys_enabled,prefs.auto_update};
    int slots=max(1,(height-dp(154))/dp(36));
    scroll_row=max(0,min(scroll_row,(int)ARRAYSIZE(title)-slots));
    for (int i=scroll_row;i<(int)ARRAYSIZE(title)&&i<scroll_row+slots;++i) {
        const WCHAR *value=i==PREF_LANG?(prefs.russian?L"Русский":L"English"):
            prefs.theme==1?tr(L"Светлая",L"Light"):prefs.theme==2?tr(L"Тёмная",L"Dark"):tr(L"Системная",L"System");
        pref_row(dc,p,x,width,dp(143)+(i-scroll_row)*dp(36),title[i],value,i>=PREF_CLOSE,values[i]!=0,i);
    }
}

static void draw_keys(HDC dc, Palette p, int x, int width, int height) {
    panel_title(dc,p,x,width,tr(L"Переключение из любого приложения",L"Switch from any app"));
    int top=dp(146);
    if (capture_key) {
        rounded(dc,box(x,top,width,dp(66)),18,p.tint,p.tint);
        const Device *d=find_device(capture_id);
        label(dc,strong,p.accent,box(x+dp(12),top+dp(6),width-dp(24),dp(23)),d?d->name:capture_id,0);
        label(dc,caption,p.text,box(x+dp(12),top+dp(34),width-dp(24),dp(22)),
            tr(L"Нажмите сочетание с Ctrl, Alt, Shift или Win · Esc отменяет",L"Press a shortcut with Ctrl, Alt, Shift or Win · Esc cancels"),0);
        return;
    }
    button(dc,p,box(x,top,dp(154),dp(33)),tr(L"Добавить",L"Add shortcut"),TRUE,ACT_KEY_NEW,0);
    top+=dp(45);
    int slots=max(1,(height-top-dp(24))/dp(47)), skipped=0, count=0;
    for (int i=0;i<MAX_HOTKEYS;++i) if(prefs.hotkeys[i].key) ++count;
    scroll_row=max(0,min(scroll_row,count-slots));
    for (int i=0;i<MAX_HOTKEYS && top+dp(45)<height-dp(17);++i) if (prefs.hotkeys[i].key) {
        if (skipped++<scroll_row) continue;
        const Device *d=find_device(prefs.hotkeys[i].id); WCHAR chord[80]; describe_key(&prefs.hotkeys[i],chord);
        RECT row=box(x,top,width,dp(42));
        rounded(dc,row,12,PtInRect(&row,mouse)?p.raised:p.surface,p.line);
        label(dc,regular,p.text,box(x+dp(10),top,width-dp(160),dp(42)),
            d?d->name:tr(L"Устройство недоступно",L"Device unavailable"),0);
        label(dc,strong,p.accent,box(x+width-dp(142),top,dp(130),dp(42)),chord,DT_RIGHT);
        hit(row,ACT_KEY_EDIT,i); top+=dp(47);
    }
    if (!count) label(dc,caption,p.muted,box(x,top,width,dp(25)),tr(L"Горячие клавиши ещё не назначены",L"No shortcuts assigned"),0);
}

static void draw_about(HDC dc, Palette p, int x, int width) {
    WCHAR version[40], compiler[128];
    swprintf_s(version,ARRAYSIZE(version),tr(L"Версия %s",L"Version %s"),APP_VERSION);
    rounded(dc,box(x,dp(78),width,dp(90)),21,p.surface,p.line);
    int icon_size=dp(52);
    if (about_icon_size!=icon_size) {
        if (about_icon) DestroyIcon(about_icon);
        about_icon=NULL;
        about_icon_size=icon_size;
        LoadIconWithScaleDown(module?module:GetModuleHandleW(NULL),MAKEINTRESOURCEW(101),icon_size,icon_size,&about_icon);
    }
    DrawIconEx(dc,x+dp(16),dp(96),about_icon?about_icon:brand,icon_size,icon_size,0,NULL,DI_NORMAL);
    label(dc,heading,p.text,box(x+dp(83),dp(92),width-dp(98),dp(34)),APP_NAME,0);
    label(dc,strong,p.accent,box(x+dp(84),dp(129),width-dp(98),dp(22)),version,0);
    rounded(dc,box(x,dp(181),width,dp(142)),18,p.surface,p.line);
    const WCHAR *rows[]={tr(L"Разработчик",L"Developer"),tr(L"Дата компиляции",L"Build date"),
        tr(L"Компилятор",L"Compiler"),tr(L"Платформа",L"Platform")};
    swprintf_s(compiler,ARRAYSIZE(compiler),L"MSVC %d.%02d",_MSC_VER/100,_MSC_VER%100);
    const WCHAR *values[]={L"nr084",BUILD_DATE_W,compiler,L"Win32 · Core Audio · WinHTTP"};
    for (int i=0;i<4;++i) {
        int y=dp(190+31*i);
        label(dc,caption,p.muted,box(x+dp(13),y,dp(125),dp(29)),rows[i],0);
        label(dc,regular,p.text,box(x+dp(140),y,width-dp(155),dp(29)),values[i],DT_RIGHT);
    }
    label(dc,strong,p.text,box(x,dp(333),width,dp(24)),tr(L"Обновления",L"Updates"),0);
    label(dc,caption,p.muted,box(x,dp(361),width,dp(25)),update_status[0]?update_status:
        prefs.auto_update?tr(L"Автоматическая проверка включена",L"Automatic checks enabled"):
        tr(L"Автоматическая проверка выключена",L"Automatic checks disabled"),0);
    int next=x;
    if (offer.status==UPDATE_OFFER&&!update_busy) {
        button(dc,p,box(next,dp(392),dp(117),dp(33)),tr(L"Установить",L"Install"),TRUE,ACT_INSTALL,0); next+=dp(126);
    }
    button(dc,p,box(next,dp(392),dp(154),dp(33)),tr(L"Проверить сейчас",L"Check now"),next==x&&!update_busy,update_busy?0:ACT_CHECK,0);
    button(dc,p,box(x+width-dp(68),dp(392),dp(68),dp(33)),L"GitHub",FALSE,ACT_LINK,0);
}

static void draw_client(HDC dc, RECT client) {
    Palette p=palette(); hit_count=0;
    solid(dc,client,p.background);
    int x=dp(20), width=client.right-2*x;
    tabs(dc,p,x,width);
    if (page==TAB_OUTPUT||page==TAB_INPUT) draw_devices(dc,p,x,width,client.bottom);
    else if (page==TAB_SETTINGS) draw_settings(dc,p,x,width,client.bottom);
    else if (page==TAB_KEYS) draw_keys(dc,p,x,width,client.bottom);
    else draw_about(dc,p,x,width);
    if (status[0]) {
        RECT error=box(x,client.bottom-dp(27),width,dp(24));
        if (page==TAB_OUTPUT||page==TAB_INPUT) error.left+=dp(231);
        label(dc,caption,p.danger,error,status,0);
    }
}

static void paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC target=BeginPaint(hwnd,&ps);
    RECT client; GetClientRect(hwnd,&client);
    HDC buffer=CreateCompatibleDC(target);
    HBITMAP image=CreateCompatibleBitmap(target,client.right,client.bottom);
    HGDIOBJ previous=(buffer&&image)?SelectObject(buffer,image):NULL;
    draw_client(previous?buffer:target,client);
    if (previous) { BitBlt(target,0,0,client.right,client.bottom,buffer,0,0,SRCCOPY); SelectObject(buffer,previous); }
    if (image) DeleteObject(image);
    if (buffer) DeleteDC(buffer);
    EndPaint(hwnd,&ps);
}

static void autostart(void) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,NULL,0,KEY_SET_VALUE,NULL,&key,NULL)!=ERROR_SUCCESS) return;
    if (prefs.autostart) {
        WCHAR path[MAX_PATH], command[MAX_PATH+16];
        DWORD n=GetModuleFileNameW(NULL,path,ARRAYSIZE(path));
        if (n&&n<ARRAYSIZE(path)) {
            swprintf_s(command,ARRAYSIZE(command),L"\"%s\" --tray",path);
            RegSetValueExW(key,APP_NAME,0,REG_SZ,(const BYTE *)command,(DWORD)((wcslen(command)+1)*sizeof(WCHAR)));
        }
    } else RegDeleteValueW(key,APP_NAME);
    RegCloseKey(key);
}

static void preference(int index) {
    switch (index) {
    case PREF_LANG: prefs.russian=!prefs.russian; prefs.language_set=1; break;
    case PREF_THEME: prefs.theme=(prefs.theme+1)%3; theme(); break;
    case PREF_CLOSE: prefs.close_to_tray=!prefs.close_to_tray; break;
    case PREF_AUTO: prefs.autostart=!prefs.autostart; autostart(); break;
    case PREF_MIN: prefs.minimized=!prefs.minimized; break;
    case PREF_DUAL: prefs.dual=!prefs.dual; break;
    case PREF_DISABLED: prefs.disabled=!prefs.disabled; break;
    case PREF_DISCONNECTED: prefs.disconnected=!prefs.disconnected; break;
    case PREF_KEYS: prefs.hotkeys_enabled=!prefs.hotkeys_enabled; register_hotkeys(); break;
    case PREF_UPDATE: prefs.auto_update=!prefs.auto_update; check_update(FALSE); break;
    }
    config(TRUE); redraw();
}

static void shortcuts_menu(POINT point) {
    if (!snapshot) return;
    HMENU menu=CreatePopupMenu();
    if (!menu) return;
    WCHAR (*ids)[ID_LEN]=calloc(MAX_ENDPOINTS,sizeof(*ids));
    if (!ids) { DestroyMenu(menu); return; }
    unsigned count=0;
    for (unsigned i=0;i<snapshot->count;++i) {
        const Device *d=&snapshot->devices[i];
        if (d->state!=STATE_ACTIVE) continue;
        WCHAR name[512]; menu_label(d->name,name);
        AppendMenuW(menu,MF_STRING,IDM_DEVICE+count,name); wcscpy_s(ids[count++],ID_LEN,d->id);
    }
    UINT command=popup(menu,point);
    if (command>=IDM_DEVICE && command<IDM_DEVICE+count) capture(ids[command-IDM_DEVICE],-1);
    free(ids);
}

static void change_page(int target) {
    if (capture_key) { capture_key=FALSE; register_hotkeys(); }
    page=target; scroll_row=0; keyboard_row=-1; status[0]=0; redraw();
}

static void click(POINT point, BOOL context) {
    POINT screen=point; ClientToScreen(window,&screen);
    for (unsigned i=0;i<hit_count;++i) if (PtInRect(&hits[i].rect,point)) {
        const Hit item=hits[i];
        if (capture_key && item.action!=ACT_TAB) return;
        if (context) {
            if (item.action==ACT_FAVORITE) continue;
            if (item.action==ACT_DEVICE && snapshot && (unsigned)item.index<snapshot->count)
                device_menu(&snapshot->devices[item.index],screen);
            else if (item.action==ACT_KEY_EDIT) {
                HMENU menu=CreatePopupMenu(); if (!menu) return;
                AppendMenuW(menu,MF_STRING,IDM_KEY,tr(L"Изменить",L"Edit"));
                AppendMenuW(menu,MF_STRING,IDM_REMOVE,tr(L"Удалить",L"Remove"));
                UINT picked=popup(menu,screen);
                if (picked==IDM_KEY) capture(prefs.hotkeys[item.index].id,item.index);
                else if (picked==IDM_REMOVE) {
                    ZeroMemory(&prefs.hotkeys[item.index],sizeof(Hotkey)); config(TRUE); register_hotkeys(); redraw();
                }
            }
            return;
        }
        switch (item.action) {
        case ACT_TAB: change_page(item.index); break;
        case ACT_FAVORITE:
            if (snapshot && (unsigned)item.index<snapshot->count && !snapshot->devices[item.index].input) {
                toggle_favorite(snapshot->devices[item.index].id); config(TRUE); redraw();
            } break;
        case ACT_DEVICE:
            if (snapshot && (unsigned)item.index<snapshot->count) {
                const Device *d=&snapshot->devices[item.index];
                keyboard_row=item.index;
                if (d->state==STATE_ACTIVE && !d->is_default) select_audio(d->id,FALSE);
                redraw();
            } break;
        case ACT_PREF: preference(item.index); break;
        case ACT_SOUND: ShellExecuteW(window,L"open",L"control.exe",L"mmsys.cpl",NULL,SW_SHOWNORMAL); break;
        case ACT_CHECK: check_update(TRUE); break;
        case ACT_INSTALL: install_update(); break;
        case ACT_LINK: ShellExecuteW(window,L"open",L"https://github.com/nr084/audio-switcher-ng",NULL,NULL,SW_SHOWNORMAL); break;
        case ACT_KEY_NEW: shortcuts_menu(screen); break;
        case ACT_KEY_EDIT: capture(prefs.hotkeys[item.index].id,item.index); break;
        }
        return;
    }
}

static void record_key(UINT key) {
    if (key==VK_ESCAPE) { capture_key=FALSE; register_hotkeys(); redraw(); return; }
    if (!((key>='A'&&key<='Z')||(key>='0'&&key<='9')||(key>=VK_F1&&key<=VK_F24&&key!=VK_F12))) return;
    UINT mods=0;
    if (GetKeyState(VK_CONTROL)<0) mods|=MOD_CONTROL;
    if (GetKeyState(VK_MENU)<0) mods|=MOD_ALT;
    if (GetKeyState(VK_SHIFT)<0) mods|=MOD_SHIFT;
    if (GetKeyState(VK_LWIN)<0||GetKeyState(VK_RWIN)<0) mods|=MOD_WIN;
    if (!mods) return;
    for (int i=0;i<MAX_HOTKEYS;++i) if (i!=binding_position && prefs.hotkeys[i].key==key && prefs.hotkeys[i].modifiers==mods) {
        wcscpy_s(status,ARRAYSIZE(status),tr(L"Сочетание уже назначено",L"Shortcut already assigned")); redraw(); return;
    }
    if (prefs.hotkeys_enabled && !RegisterHotKey(window,binding_position+1,mods|MOD_NOREPEAT,key)) {
        wcscpy_s(status,ARRAYSIZE(status),tr(L"Это сочетание занято в Windows",L"This shortcut is in use in Windows")); redraw(); return;
    }
    Hotkey *h=&prefs.hotkeys[binding_position];
    h->key=key; h->modifiers=mods; wcscpy_s(h->id,ID_LEN,capture_id);
    status[0]=0; capture_key=FALSE; config(TRUE); register_hotkeys(); redraw();
}

static void keyboard(UINT key) {
    if (capture_key) { record_key(key); return; }
    if (key==VK_TAB) { change_page((page+((GetKeyState(VK_SHIFT)<0)?4:1))%5); return; }
    if (key==VK_F5 && page==TAB_ABOUT) { check_update(TRUE); return; }
    if ((page!=TAB_INPUT && page!=TAB_OUTPUT)||!snapshot) return;
    if (key==VK_UP||key==VK_DOWN) {
        int direction=key==VK_UP?-1:1;
        int i=keyboard_row<0?(direction<0?(int)snapshot->count: -1):keyboard_row;
        while ((i+=direction)>=0&&(unsigned)i<snapshot->count) {
            if (!!snapshot->devices[i].input==(page==TAB_INPUT)&&snapshot->devices[i].state==STATE_ACTIVE) {
                keyboard_row=i;
                int position=0;
                for(int j=0;j<i;++j) {
                    const Device *d=&snapshot->devices[j];
                    if (!!d->input==(page==TAB_INPUT) && (d->state==STATE_ACTIVE || (d->state==STATE_DISABLED?prefs.disabled:prefs.disconnected))) ++position;
                }
                RECT client; GetClientRect(window,&client);
                int rows=max(1,(client.bottom-dp(196))/dp(61));
                if(position<scroll_row)scroll_row=position;
                if(position>=scroll_row+rows)scroll_row=position-rows+1;
                redraw(); break;
            }
        }
        return;
    }
    if (keyboard_row<0 || (unsigned)keyboard_row>=snapshot->count) return;
    if (key==VK_RETURN) select_audio(snapshot->devices[keyboard_row].id,FALSE);
    if (key==VK_APPS) {
        POINT p; GetCursorPos(&p); device_menu(&snapshot->devices[keyboard_row],p);
    }
}

static LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (taskbar_created && message==taskbar_created) { tray_ready=FALSE; tray_icon(TRUE); return 0; }
    switch (message) {
    case WM_NCCREATE: window=hwnd; break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(hwnd); return 0;
    case WM_MEASUREITEM: if (measure_menu((MEASUREITEMSTRUCT *)lparam)) return TRUE; break;
    case WM_DRAWITEM: if (draw_menu((const DRAWITEMSTRUCT *)lparam)) return TRUE; break;
    case WM_SIZE: redraw(); return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *size=(MINMAXINFO *)lparam;
        size->ptMinTrackSize=(POINT){dp(445),dp(495)}; return 0;
    }
    case WM_DPICHANGED: {
        dpi=HIWORD(wparam); fonts(); clear_icons(); tray_icon(TRUE);
        const RECT *position=(const RECT *)lparam;
        SetWindowPos(hwnd,NULL,position->left,position->top,position->right-position->left,position->bottom-position->top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_SETTINGCHANGE: theme(); return 0;
    case WM_MOUSEMOVE: {
        mouse=(POINT){GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};
        TRACKMOUSEEVENT tracking={sizeof(tracking),TME_LEAVE,hwnd,0}; TrackMouseEvent(&tracking);
        redraw(); return 0;
    }
    case WM_MOUSELEAVE: mouse=(POINT){-1,-1}; redraw(); return 0;
    case WM_MOUSEWHEEL:
        scroll_row-=GET_WHEEL_DELTA_WPARAM(wparam)/WHEEL_DELTA; redraw(); return 0;
    case WM_LBUTTONUP: click((POINT){GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)},FALSE); return 0;
    case WM_RBUTTONUP: click((POINT){GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)},TRUE); return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (message==WM_SYSKEYDOWN && wparam==VK_F4) break;
        keyboard((UINT)wparam); return 0;
    case WM_HOTKEY:
        if (wparam>=1&&wparam<=MAX_HOTKEYS) {
            const Device *d=find_device(prefs.hotkeys[wparam-1].id);
            if (d&&d->state==STATE_ACTIVE) select_audio(d->id,FALSE);
        }
        return 0;
    case WM_OPEN_APP: focus_window(); return 0;
    case WM_TRAY:
        switch (LOWORD(lparam)) {
        case WM_LBUTTONDOWN: double_release=FALSE; break;
        case WM_LBUTTONDBLCLK:
            delayed_click=FALSE; double_release=TRUE; KillTimer(hwnd,TIMER_CLICK); focus_window(); break;
        case WM_LBUTTONUP:
            if (double_release) double_release=FALSE;
            else { delayed_click=TRUE; SetTimer(hwnd,TIMER_CLICK,GetDoubleClickTime(),NULL); }
            break;
        case WM_RBUTTONUP: { POINT point; GetCursorPos(&point); tray_menu(point); break; }
        case NIN_BALLOONUSERCLICK: change_page(TAB_ABOUT); focus_window(); break;
        }
        return 0;
    case WM_TIMER:
#ifdef AUDIO_SWITCHER_VERIFY
        if (wparam==99 && verification) {
            BOOL responsive=IsWindowVisible(hwnd)&&audio_busy&&!snapshot&&!delayed_click;
            DestroyWindow(hwnd);
            PostQuitMessage(responsive?0:3);
            return 0;
        }
#endif
        if (wparam==TIMER_CLICK) { KillTimer(hwnd,TIMER_CLICK); if (delayed_click) { delayed_click=FALSE; cycle_output(); } }
        if (wparam==TIMER_UPDATE) check_update(FALSE);
        if (wparam==TIMER_AUDIO) { KillTimer(hwnd,TIMER_AUDIO); audio_slow=audio_busy; redraw(); }
        return 0;
    case WM_AUDIO: {
        Snapshot *incoming=(Snapshot *)lparam;
        if (!incoming) return 0;
        if (incoming->switched) {
            audio_busy=audio_slow=FALSE; KillTimer(hwnd,TIMER_AUDIO);
            if (FAILED(incoming->switch_result)) swprintf_s(status,ARRAYSIZE(status),tr(L"Ошибка звука · 0x%08lX",L"Audio error · 0x%08lX"),(DWORD)incoming->switch_result);
        }
        if (FAILED(incoming->problem)) {
            swprintf_s(status,ARRAYSIZE(status),tr(L"Служба звука · 0x%08lX",L"Audio service · 0x%08lX"),(DWORD)incoming->problem);
            HeapFree(GetProcessHeap(),0,incoming);
        } else {
            if (snapshot) HeapFree(GetProcessHeap(),0,snapshot);
            snapshot=incoming; tray_icon(FALSE);
        }
        redraw(); return 0;
    }
    case WM_UPDATE: update_result((UpdateResult *)lparam,(DWORD)wparam); return 0;
    case WM_CLOSE:
        if (prefs.close_to_tray&&tray_ready) ShowWindow(hwnd,SW_HIDE);
        else DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY: {
        NOTIFYICONDATAW data={sizeof(data)}; data.hWnd=hwnd; data.uID=TRAY_ID;
        if (tray_ready) Shell_NotifyIconW(NIM_DELETE,&data);
        audio_stop(); PostQuitMessage(0); return 0;
    }
    }
    return DefWindowProcW(hwnd,message,wparam,lparam);
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR command,int show) {
    (void)previous; (void)show;
    module=instance;
#ifdef AUDIO_SWITCHER_VERIFY
    verification=wcsstr(command,L"--verify")!=NULL;
    if (!verification)
#endif
    mutex=CreateMutexW(NULL,FALSE,APP_MUTEX);
    if (mutex && GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND other=FindWindowW(L"nr084.AudioSwitcherNg.Window",NULL);
        if (other) { DWORD pid=0; GetWindowThreadProcessId(other,&pid); AllowSetForegroundWindow(pid); PostMessageW(other,WM_OPEN_APP,0,0); }
        CloseHandle(mutex); return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX controls={sizeof(controls),ICC_STANDARD_CLASSES}; InitCommonControlsEx(&controls);
    prefs.russian=PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_RUSSIAN;
    prefs.close_to_tray=prefs.hotkeys_enabled=prefs.auto_update=1;
#ifdef AUDIO_SWITCHER_VERIFY
    if (!verification)
#endif
    config(FALSE);
    dpi=GetDpiForSystem(); fonts();
    brand=LoadIconW(instance,MAKEINTRESOURCEW(101));
    WNDCLASSEXW cls={sizeof(cls)};
    cls.style=CS_DBLCLKS; cls.lpfnWndProc=procedure; cls.hInstance=instance;
    cls.hIcon=brand; cls.hIconSm=brand; cls.hCursor=LoadCursorW(NULL,IDC_ARROW);
    cls.lpszClassName=L"nr084.AudioSwitcherNg.Window";
    if (!RegisterClassExW(&cls)) return 1;
    window=CreateWindowExW(0,cls.lpszClassName,APP_NAME,WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
        dp(550),dp(590),NULL,NULL,instance,NULL);
    if (!window) return 1;
    dpi=GetDpiForWindow(window); fonts(); theme();
    taskbar_created=RegisterWindowMessageW(L"TaskbarCreated");
#ifdef AUDIO_SWITCHER_VERIFY
    if (!verification)
#endif
    tray_icon(TRUE);
    if ((!prefs.minimized && !wcsstr(command,L"--tray")) || !tray_ready) ShowWindow(window,SW_SHOWNORMAL);
    if (!audio_start(window,&prefs)) wcscpy_s(status,ARRAYSIZE(status),tr(L"Не удалось запустить обработчик звука",L"Could not start the audio worker"));
    #ifdef AUDIO_SWITCHER_VERIFY
    if (verification) {
        select_audio(L"test",FALSE);
        ShowWindow(window,SW_HIDE);
        PostMessageW(window,WM_TRAY,TRAY_ID,WM_LBUTTONDBLCLK);
        PostMessageW(window,WM_TRAY,TRAY_ID,WM_LBUTTONUP);
        SetTimer(window,99,250,NULL);
        MSG test;
        while (GetMessageW(&test,NULL,0,0)>0) { TranslateMessage(&test); DispatchMessageW(&test); }
        return (int)test.wParam;
    }
    #endif
    update_cleanup();
    register_hotkeys();
    SetTimer(window,TIMER_UPDATE,60000,NULL);
    check_update(FALSE);
    MSG message;
    while (GetMessageW(&message,NULL,0,0)>0) { TranslateMessage(&message); DispatchMessageW(&message); }
    if (task_icon) DestroyIcon(task_icon);
    clear_icons();
    if (snapshot) HeapFree(GetProcessHeap(),0,snapshot);
    if (mutex) CloseHandle(mutex);
    return 0;
}
