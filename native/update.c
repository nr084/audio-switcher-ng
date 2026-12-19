#include "app.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DOWNLOAD (64u * 1024u * 1024u)
#define MAX_RELEASE (1024u * 1024u)

typedef struct { char *data; DWORD size; } Buffer;
typedef struct { const char *begin, *end; } Json;
typedef struct { HWND window; BOOL installing; UpdateResult offer; } Job;

static void close_http(HINTERNET handle) { if (handle) WinHttpCloseHandle(handle); }

static BOOL download(const WCHAR *url, DWORD max_size, Buffer *out) {
    URL_COMPONENTSW parts = {sizeof(parts)};
    WCHAR host[256], path[1024];
    parts.lpszHostName = host; parts.dwHostNameLength = ARRAYSIZE(host);
    parts.lpszUrlPath = path; parts.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(url, 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) return FALSE;
    HINTERNET session = WinHttpOpen(L"Audio-Switcher-ng/" APP_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    HINTERNET connection = NULL, request = NULL;
    BOOL ok = FALSE;
    if (!session) return FALSE;
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 15000);
    connection = WinHttpConnect(session, host, parts.nPort, 0);
    if (!connection) goto done;
    request = WinHttpOpenRequest(connection, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    if (!request) goto done;
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(request, NULL)) goto done;
    DWORD status = 0, length = sizeof(status);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &length, NULL) || status != 200) {
        SetLastError(ERROR_BAD_NET_RESP); goto done;
    }
    out->data = malloc((size_t)max_size + 1);
    if (!out->data) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); goto done; }
    DWORD got;
    do {
        if (!WinHttpReadData(request, out->data + out->size, max_size + 1 - out->size, &got)) goto done;
        out->size += got;
        if (out->size > max_size) { SetLastError(ERROR_FILE_TOO_LARGE); goto done; }
    } while (got);
    out->data[out->size] = 0;
    ok = TRUE;
done:
    { DWORD error = GetLastError();
      close_http(request); close_http(connection); close_http(session);
      if (!ok) { free(out->data); *out = (Buffer){0}; SetLastError(error); }
    }
    return ok;
}

static const char *spaces(const char *p, const char *end) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ':')) ++p;
    return p;
}

static const char *value_end(const char *p, const char *end) {
    if (p == end) return end;
    BOOL string = FALSE;
    unsigned depth = 0;
    const BOOL aggregate = *p == '{' || *p == '[';
    const BOOL quoted = *p == '"';
    for (; p < end; ++p) {
        char c = *p;
        if (string) {
            if (c == '\\' && p + 1 < end) { ++p; continue; }
            if (c == '"') { string = FALSE; if (quoted) return p + 1; }
        } else if (c == '"') string = TRUE;
        else if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') {
            if (!depth) return p;
            if (--depth == 0) return p + 1;
        } else if (!aggregate && !quoted && (c == ',' || c == '\r' || c == '\n' || c == ' ' || c == '\t')) return p;
    }
    return end;
}

static Json get(Json object, const char *key) {
    if (!object.begin || *object.begin != '{') return (Json){0};
    for (const char *p = spaces(object.begin + 1, object.end); p < object.end && *p == '"';) {
        const char *name_end = value_end(p, object.end);
        const char *begin = spaces(name_end, object.end), *end = value_end(begin, object.end);
        if ((size_t)(name_end - p) == strlen(key) + 2 && !memcmp(p + 1, key, strlen(key))) return (Json){begin, end};
        if (end <= p) break;
        p = spaces(end, object.end);
    }
    return (Json){0};
}

static BOOL ascii_string(Json value, char *out, size_t capacity) {
    if (!value.begin || value.end - value.begin < 2 || *value.begin != '"' || value.end[-1] != '"') return FALSE;
    size_t length = (size_t)(value.end - value.begin - 2);
    if (length >= capacity) return FALSE;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)value.begin[i+1];
        if (c < 32 || c > 126 || c == '\\') return FALSE;
        out[i] = (char)c;
    }
    out[length] = 0;
    return TRUE;
}

static void migrate_number(Json root, const char *name, DWORD *target) {
    Json value = get(root,name);
    if (!value.begin) return;
    if (value.end-value.begin==4 && !memcmp(value.begin,"true",4)) *target=1;
    else if (value.end-value.begin==5 && !memcmp(value.begin,"false",5)) *target=0;
    else if (*value.begin>='0' && *value.begin<='9') *target=strtoul(value.begin,NULL,10);
}

static void migrate_id(Json value, WCHAR id[ID_LEN]) {
    char name[ID_LEN];
    if (ascii_string(value,name,sizeof(name))) MultiByteToWideChar(CP_UTF8,0,name,-1,id,ID_LEN);
}

BOOL migrate_preferences(Preferences *p) {
    WCHAR path[MAX_PATH];
    DWORD length=GetEnvironmentVariableW(L"LOCALAPPDATA",path,ARRAYSIZE(path));
    if (!length || length>=ARRAYSIZE(path) || wcscat_s(path,ARRAYSIZE(path),L"\\Audio-Switcher-ng\\settings.json")) return FALSE;
    FILE *file;
    if (_wfopen_s(&file,path,L"rb")) return FALSE;
    char *data=malloc(MAX_RELEASE+1);
    if (!data) { fclose(file); return FALSE; }
    size_t read=fread(data,1,MAX_RELEASE+1,file);
    fclose(file);
    if (!read || read>MAX_RELEASE) { free(data); return FALSE; }
    data[read]=0;
    Json root={spaces(data,data+read),data+read};
    if (*root.begin!='{') { free(data); return FALSE; }
    struct { const char *name; DWORD *value; } options[]={
        {"russian",&p->russian},{"theme",&p->theme},{"close_to_tray",&p->close_to_tray},
        {"autostart",&p->autostart},{"minimized",&p->minimized},{"dual",&p->dual},
        {"disabled",&p->disabled},{"disconnected",&p->disconnected},
        {"hotkeys_enabled",&p->hotkeys_enabled},{"auto_update",&p->auto_update}
    };
    for (unsigned i=0;i<ARRAYSIZE(options);++i) migrate_number(root,options[i].name,options[i].value);
    Json time=get(root,"last_update");
    if (time.begin) {
        ULONGLONG seconds=strtoull(time.begin,NULL,10);
        if (seconds&&seconds<4102444800ULL) p->updated=(seconds+11644473600ULL)*10000000ULL;
    }
    const char *arrays[]={"startup","favorites","bindings"};
    for (unsigned kind=0;kind<ARRAYSIZE(arrays);++kind) {
        Json array=get(root,arrays[kind]);
        if (!array.begin || *array.begin!='[') continue;
        unsigned limit=kind==0?2:kind==1?MAX_ENDPOINTS:MAX_HOTKEYS;
        const char *next=spaces(array.begin+1,array.end);
        for (unsigned i=0;i<limit && next<array.end && *next!=']';++i) {
            Json item={next,value_end(next,array.end)};
            if (item.end<=next) break;
            if (kind==0) migrate_id(item,p->startup[i]);
            else if (kind==1) migrate_id(item,p->favorites[i]);
            else {
                Hotkey *shortcut=&p->hotkeys[i];
                migrate_id(get(item,"device"),shortcut->id);
                DWORD key=0, ctrl=0, alt=0, shift=0, win=0;
                migrate_number(item,"key",&key); migrate_number(item,"ctrl",&ctrl); migrate_number(item,"alt",&alt);
                migrate_number(item,"shift",&shift); migrate_number(item,"win",&win);
                shortcut->modifiers=(ctrl?MOD_CONTROL:0)|(alt?MOD_ALT:0)|(shift?MOD_SHIFT:0)|(win?MOD_WIN:0);
                if (shortcut->id[0]&&shortcut->modifiers&&key<256) shortcut->key=key;
            }
            next=spaces(item.end,array.end);
        }
    }
    free(data);
    return TRUE;
}

static void check(UpdateResult *out) {
    Buffer release = {0};
    if (!download(L"https://api.github.com/repos/nr084/audio-switcher-ng/releases/latest", MAX_RELEASE, &release)) {
        out->error = GetLastError(); return;
    }
    Json root = {spaces(release.data, release.data + release.size), release.data + release.size};
    char tag[32], tail;
    unsigned major, minor;
    if (!ascii_string(get(root, "tag_name"), tag, sizeof(tag))
        || sscanf_s(tag, "v%u.%u%c", &major, &minor, &tail, 1u) != 2) {
        out->error = ERROR_INVALID_DATA; goto done;
    }
    unsigned installed_major = 0, installed_minor = 0;
    swscanf_s(APP_VERSION, L"%u.%u", &installed_major, &installed_minor);
    if (major < installed_major || (major == installed_major && minor <= installed_minor)) {
        out->status = UPDATE_CURRENT; goto done;
    }
#ifdef _M_ARM64
    const char *asset = "Audio-Switcher-ng-setup-arm64.exe";
#elif defined(_M_IX86)
    const char *asset = "Audio-Switcher-ng-setup-x86.exe";
#else
    const char *asset = "Audio-Switcher-ng-setup-x64.exe";
#endif
    char expected[512];
    sprintf_s(expected, sizeof(expected), "https://github.com/nr084/audio-switcher-ng/releases/download/%s/%s", tag, asset);
    Json assets = get(root, "assets");
    if (assets.begin && *assets.begin == '[') {
        for (const char *p = spaces(assets.begin + 1, assets.end); p < assets.end && *p == '{'; ) {
            Json item = {p, value_end(p, assets.end)};
            char name[96], url[512], digest[80];
            Json size = get(item, "size");
            unsigned long bytes = size.begin ? strtoul(size.begin, NULL, 10) : 0;
            if (ascii_string(get(item,"name"), name, sizeof(name)) && !strcmp(asset,name)
                && ascii_string(get(item,"browser_download_url"),url,sizeof(url)) && !strcmp(expected,url)
                && ascii_string(get(item,"digest"),digest,sizeof(digest)) && strlen(digest) == 71
                && !strncmp(digest,"sha256:",7) && strspn(digest + 7, "0123456789abcdef") == 64
                && bytes > 0 && bytes <= MAX_DOWNLOAD) {
                out->status = UPDATE_OFFER; out->size = bytes;
                MultiByteToWideChar(CP_UTF8, 0, tag + 1, -1, out->version, ARRAYSIZE(out->version));
                MultiByteToWideChar(CP_UTF8, 0, url, -1, out->url, ARRAYSIZE(out->url));
                MultiByteToWideChar(CP_UTF8, 0, digest + 7, -1, out->digest, ARRAYSIZE(out->digest));
                goto done;
            }
            p = spaces(item.end, assets.end);
        }
    }
    out->error = ERROR_NOT_FOUND;
done:
    free(release.data);
}

static BOOL update_path(WCHAR path[MAX_PATH]) {
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
    if (!length || length >= MAX_PATH || wcscat_s(path, MAX_PATH, L"\\Audio-Switcher-ng")) return FALSE;
    CreateDirectoryW(path, NULL);
    return wcscat_s(path, MAX_PATH, L"\\update-setup.exe") == 0;
}

void update_cleanup(void) {
    WCHAR path[MAX_PATH];
    if (update_path(path)) DeleteFileW(path);
}

static BOOL verify_hash(const Buffer *buffer, const WCHAR *expected) {
    static const WCHAR hex[] = L"0123456789abcdef";
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BYTE hash[32];
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return FALSE;
    NTSTATUS status = BCryptHash(algorithm, NULL, 0, (PUCHAR)buffer->data, buffer->size, hash, sizeof(hash));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return FALSE;
    for (unsigned i = 0; i < sizeof(hash); ++i) {
        if (expected[i*2] != hex[hash[i] >> 4] || expected[i*2+1] != hex[hash[i] & 15]) return FALSE;
    }
    return TRUE;
}

static void install(const UpdateResult *offer, UpdateResult *out) {
    Buffer buffer = {0};
    if (!download(offer->url, offer->size, &buffer)) { out->error = GetLastError(); return; }
    WCHAR path[MAX_PATH];
    if (buffer.size != offer->size || !verify_hash(&buffer, offer->digest) || !update_path(path)) {
        out->error = ERROR_INVALID_DATA; free(buffer.data); return;
    }
    DeleteFileW(path);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written = 0;
    if (file != INVALID_HANDLE_VALUE) {
        WriteFile(file, buffer.data, buffer.size, &written, NULL);
        CloseHandle(file);
    }
    free(buffer.data);
    if (written == offer->size) {
        SHELLEXECUTEINFOW setup = {sizeof(setup)};
        setup.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        setup.lpFile = path; setup.lpParameters = L"/CLOSEAPPLICATIONS"; setup.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&setup)) {
            out->status = UPDATE_LAUNCHED; return;
        }
    }
    out->error = GetLastError();
    DeleteFileW(path);
}

static DWORD WINAPI run_update(void *parameter) {
    Job *job = parameter;
    UpdateResult *result = calloc(1, sizeof(*result));
    if (result) {
        result->status = UPDATE_ERROR;
        if (job->installing) install(&job->offer, result);
        else check(result);
        if (!PostMessageW(job->window, WM_UPDATE, 0, (LPARAM)result)) free(result);
    } else PostMessageW(job->window, WM_UPDATE, ERROR_OUTOFMEMORY, 0);
    free(job);
    return 0;
}

void update_start(HWND window, const UpdateResult *offer) {
    Job *job = calloc(1, sizeof(*job));
    if (job) {
        job->window = window;
        if (offer) { job->installing = TRUE; job->offer = *offer; }
        HANDLE thread = CreateThread(NULL, 0, run_update, job, 0, NULL);
        if (thread) { CloseHandle(thread); return; }
        free(job);
    }
    PostMessageW(window, WM_UPDATE, ERROR_OUTOFMEMORY, 0);
}
