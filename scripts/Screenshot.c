/* Documentation renderer: uses the production UI with sample devices and no tray or persistence. */
#define wWinMain application_entry
#include "../native/main.c"
#undef wWinMain

static Snapshot sample;

static void fixture(unsigned index, const WCHAR *id, const WCHAR *name, const WCHAR *icon,
                    BOOL input, BOOL is_default, BOOL communications) {
    Device *device=&sample.devices[index];
    wcscpy_s(device->id,ARRAYSIZE(device->id),id);
    wcscpy_s(device->name,ARRAYSIZE(device->name),name);
    wcscpy_s(device->icon,ARRAYSIZE(device->icon),icon);
    device->input=input;
    device->is_default=is_default;
    device->communications=communications;
    device->state=STATE_ACTIVE;
    ++sample.count;
}

static void render_menu(HDC dc,int width,int height) {
    const WCHAR *names[]={L"Вывод",L"USB Audio Interface",L"Desktop Speakers",L"Gaming Headset",L"",
        L"Запись",L"USB Microphone",L"Webcam Microphone",L"",L"Переключить",L"Открыть",L"Проверить обновления",L"Выход"};
    Palette p=palette();
    solid(dc,(RECT){0,0,width,height},p.background);
    int top=12;
    for (unsigned i=0;i<ARRAYSIZE(names);++i) {
        MenuRow row={0};
        wcscpy_s(row.title,ARRAYSIZE(row.title),names[i]);
        row.separator=!row.title[0];
        row.checked=i==1 || i==6;
        int height_row=row.separator?10:29;
        DRAWITEMSTRUCT item={0};
        item.hDC=dc;
        item.CtlType=ODT_MENU;
        item.rcItem=box(12,top,width-24,height_row);
        item.itemData=(ULONG_PTR)&row;
        item.itemState=(i==0 || i==5)?ODS_DISABLED:(i==11?ODS_SELECTED:0);
        draw_menu(&item);
        top+=height_row;
    }
}

static BOOL render(const WCHAR *path,int tab,BOOL dark,BOOL russian) {
    const int width=tab<0?340:660,height=tab<0?363:570;
    BITMAPINFOHEADER header={0};
    header.biSize=sizeof(header);
    header.biWidth=width;
    header.biHeight=-height;
    header.biPlanes=1;
    header.biBitCount=32;
    header.biSizeImage=width*height*4;
    BITMAPINFO info={0};
    info.bmiHeader=header;
    void *pixels=NULL;
    HDC dc=CreateCompatibleDC(NULL);
    HBITMAP bitmap=dc?CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,NULL,0):NULL;
    BOOL saved=FALSE;
    if (bitmap&&pixels) {
        HGDIOBJ before=SelectObject(dc,bitmap);
        page=tab;
        colors_dark=dark!=0;
        prefs.russian=russian;
        if (tab<0) render_menu(dc,width,height);
        else draw_client(dc,(RECT){0,0,width,height});
        GdiFlush();
        BITMAPFILEHEADER file={0};
        file.bfType=0x4d42;
        file.bfOffBits=sizeof(file)+sizeof(header);
        file.bfSize=file.bfOffBits+header.biSizeImage;
        FILE *output=NULL;
        if (!_wfopen_s(&output,path,L"wb")) {
            saved=fwrite(&file,sizeof(file),1,output)==1
                && fwrite(&header,sizeof(header),1,output)==1
                && fwrite(pixels,header.biSizeImage,1,output)==1;
            if (fclose(output)) saved=FALSE;
        }
        SelectObject(dc,before);
    }
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    return saved;
}

int wmain(void) {
    brand=LoadIconW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(101));
    dpi=DPI_BASE;
    fonts();
    fixture(0,L"headphones",L"USB Audio Interface",L"%SystemRoot%\\System32\\mmres.dll,-3013",FALSE,TRUE,FALSE);
    fixture(1,L"speakers",L"Desktop Speakers",L"%SystemRoot%\\System32\\mmres.dll,-3010",FALSE,FALSE,TRUE);
    fixture(2,L"display",L"Gaming Headset",L"%SystemRoot%\\System32\\mmres.dll,-3031",FALSE,FALSE,FALSE);
    fixture(3,L"mic",L"USB Microphone",L"%SystemRoot%\\System32\\mmres.dll,-3014",TRUE,TRUE,TRUE);
    fixture(4,L"webcam",L"Webcam Microphone",L"%SystemRoot%\\System32\\mmres.dll,-3014",TRUE,FALSE,FALSE);
    snapshot=&sample;
    wcscpy_s(prefs.favorites[0],ID_LEN,L"headphones");
    wcscpy_s(prefs.favorites[1],ID_LEN,L"speakers");
    wcscpy_s(prefs.startup[0],ID_LEN,L"headphones");
    wcscpy_s(prefs.hotkeys[0].id,ID_LEN,L"headphones");
    prefs.hotkeys[0].modifiers=MOD_CONTROL|MOD_ALT;
    prefs.hotkeys[0].key='1';
    wcscpy_s(prefs.hotkeys[1].id,ID_LEN,L"speakers");
    prefs.hotkeys[1].modifiers=MOD_CONTROL|MOD_ALT;
    prefs.hotkeys[1].key='2';
    prefs.close_to_tray=prefs.hotkeys_enabled=prefs.auto_update=TRUE;
    prefs.theme=1;
    BOOL complete=render(L"playback.bmp",TAB_OUTPUT,TRUE,TRUE)
        && render(L"recording.bmp",TAB_INPUT,FALSE,FALSE)
        && render(L"shortcuts.bmp",TAB_KEYS,FALSE,FALSE)
        && render(L"settings.bmp",TAB_SETTINGS,FALSE,TRUE)
        && render(L"about.bmp",TAB_ABOUT,TRUE,TRUE)
        && render(L"tray-dark.bmp",-1,TRUE,TRUE)
        && render(L"tray-light.bmp",-1,FALSE,TRUE);
    clear_icons();
    DeleteObject(regular); DeleteObject(caption); DeleteObject(heading); DeleteObject(strong);
    return complete?0:1;
}
