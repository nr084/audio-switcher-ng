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

static BOOL render(const WCHAR *path,int tab,BOOL dark,BOOL russian) {
    const int width=660,height=570;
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
        draw_client(dc,(RECT){0,0,width,height});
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
        && render(L"settings.bmp",TAB_SETTINGS,FALSE,TRUE);
    clear_icons();
    DeleteObject(regular); DeleteObject(caption); DeleteObject(heading); DeleteObject(strong);
    return complete?0:1;
}
