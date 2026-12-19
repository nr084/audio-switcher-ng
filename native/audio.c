#include "app.h"
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <objbase.h>
#include <stdlib.h>

static const GUID enumerator_class = {0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
static const GUID enumerator_id = {0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
static const GUID policy_class = {0x870af99c,0x171d,0x4f9e,{0xaf,0x0d,0xe6,0x3d,0xf4,0x0c,0x2b,0xc9}};
static const GUID policy_id = {0xf8679f50,0x850a,0x41cf,{0x9c,0x72,0x43,0x0f,0x29,0x02,0x90,0xc8}};
static const PROPERTYKEY endpoint_icon = {{0x259abffc,0x50a7,0x47ce,{0xaf,0x08,0x68,0xc9,0xa7,0xd7,0x33,0x66}},12};

typedef struct Policy Policy;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *query)(Policy *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *add_ref)(Policy *);
    ULONG (STDMETHODCALLTYPE *release)(Policy *);
    void *other[10];
    HRESULT (STDMETHODCALLTYPE *set_default)(Policy *, PCWSTR, ERole);
} PolicyTable;
struct Policy { const PolicyTable *vt; };

static struct {
    HWND window;
    HANDLE work, stop, thread;
    SRWLOCK lock;
    BOOL queued, communications, dual, startup_dual;
    WCHAR id[ID_LEN], startup[2][ID_LEN];
} worker = {0};

static HRESULT set_device(const WCHAR *id, BOOL communications, BOOL dual) {
    Policy *policy = NULL;
    HRESULT hr = CoCreateInstance(&policy_class, NULL, CLSCTX_INPROC_SERVER, &policy_id, (void **)&policy);
    if (FAILED(hr)) return hr;
    if (!communications) {
        hr = policy->vt->set_default(policy, id, eConsole);
        if (SUCCEEDED(hr)) hr = policy->vt->set_default(policy, id, eMultimedia);
    }
    if (SUCCEEDED(hr) && (communications || dual)) hr = policy->vt->set_default(policy, id, eCommunications);
    policy->vt->release(policy);
    return hr;
}

static LPWSTR default_id(IMMDeviceEnumerator *audio, EDataFlow flow, ERole role) {
    IMMDevice *device = NULL;
    LPWSTR id = NULL;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(audio, flow, role, &device))) {
        IMMDevice_GetId(device, &id);
        IMMDevice_Release(device);
    }
    return id;
}

static void property(IPropertyStore *store, REFPROPERTYKEY key, WCHAR *text, DWORD length) {
    PROPVARIANT value;
    PropVariantInit(&value);
    if (SUCCEEDED(IPropertyStore_GetValue(store, key, &value))) {
        PropVariantToString(&value, text, length);
    }
    PropVariantClear(&value);
}

static int order(const void *left, const void *right) {
    const Device *a = left, *b = right;
    return a->input == b->input ? CompareStringOrdinal(a->name, -1, b->name, -1, TRUE) - CSTR_EQUAL : a->input - b->input;
}

static HRESULT enumerate(IMMDeviceEnumerator *audio, Snapshot *snapshot) {
    for (unsigned flow = 0; flow < 2; ++flow) {
        IMMDeviceCollection *devices = NULL;
        EDataFlow kind = flow ? eCapture : eRender;
        HRESULT hr = IMMDeviceEnumerator_EnumAudioEndpoints(audio, kind, DEVICE_STATEMASK_ALL, &devices);
        if (FAILED(hr)) return hr;
        LPWSTR standard = default_id(audio, kind, eMultimedia);
        LPWSTR calls = default_id(audio, kind, eCommunications);
        UINT count = 0;
        IMMDeviceCollection_GetCount(devices, &count);
        for (UINT i = 0; i < count && snapshot->count < MAX_ENDPOINTS; ++i) {
            IMMDevice *endpoint = NULL;
            if (FAILED(IMMDeviceCollection_Item(devices, i, &endpoint))) continue;
            LPWSTR id = NULL;
            if (SUCCEEDED(IMMDevice_GetId(endpoint, &id)) && id && wcslen(id) < ID_LEN) {
                Device *d = &snapshot->devices[snapshot->count];
                d->input = !!flow;
                wcscpy_s(d->id, ID_LEN, id);
                d->is_default = standard && !wcscmp(id, standard);
                d->communications = calls && !wcscmp(id, calls);
                if (SUCCEEDED(IMMDevice_GetState(endpoint, &d->state))) {
                    IPropertyStore *store = NULL;
                    if (SUCCEEDED(IMMDevice_OpenPropertyStore(endpoint, STGM_READ, &store))) {
                        property(store, &PKEY_Device_FriendlyName, d->name, ARRAYSIZE(d->name));
                        property(store, &endpoint_icon, d->icon, ARRAYSIZE(d->icon));
                        IPropertyStore_Release(store);
                    }
                    if (!d->name[0]) wcsncpy_s(d->name, ARRAYSIZE(d->name), id, _TRUNCATE);
                    ++snapshot->count;
                }
            }
            CoTaskMemFree(id);
            IMMDevice_Release(endpoint);
        }
        CoTaskMemFree(standard);
        CoTaskMemFree(calls);
        IMMDeviceCollection_Release(devices);
    }
    qsort(snapshot->devices, snapshot->count, sizeof(Device), order);
    return S_OK;
}

static DWORD WINAPI run_audio(void *unused) {
    (void)unused;
#ifdef AUDIO_SWITCHER_VERIFY
    Sleep(5000);
#endif
    HRESULT init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *audio = NULL;
    HRESULT service = FAILED(init) ? init : CoCreateInstance(&enumerator_class, NULL, CLSCTX_INPROC_SERVER, &enumerator_id, (void **)&audio);
    BOOL startup = TRUE, switched = FALSE;
    HRESULT switch_result = S_OK;
    Snapshot *previous = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*previous));
    BOOL published = FALSE;
    HANDLE signals[2] = {worker.stop, worker.work};
    for (;;) {
        Snapshot *snapshot = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*snapshot));
        if (!snapshot) break;
        snapshot->problem = FAILED(service) ? service : enumerate(audio, snapshot);
        if (startup && SUCCEEDED(snapshot->problem)) {
            startup = FALSE;
            for (unsigned i = 0; i < snapshot->count; ++i) {
                const Device *d = &snapshot->devices[i];
                if (d->state == DEVICE_STATE_ACTIVE && !wcscmp(d->id, worker.startup[d->input])) {
                    switched = TRUE;
                    HRESULT result = set_device(d->id, FALSE, worker.startup_dual);
                    if (FAILED(result)) switch_result = result;
                }
            }
            if (switched) {
                snapshot->count = 0;
                snapshot->problem = enumerate(audio, snapshot);
            }
        }
        snapshot->switched = switched;
        snapshot->switch_result = switch_result;
        BOOL changed = !published || !previous || snapshot->switched
            || snapshot->problem != previous->problem || snapshot->count != previous->count
            || memcmp(snapshot->devices,previous->devices,snapshot->count*sizeof(Device));
        if (!changed) {
            HeapFree(GetProcessHeap(),0,snapshot);
        } else {
            if (previous) *previous=*snapshot;
            published=TRUE;
            if (!PostMessageW(worker.window, WM_AUDIO, 0, (LPARAM)snapshot)) {
            HeapFree(GetProcessHeap(), 0, snapshot);
            break;
            }
        }
        switched = FALSE;
        DWORD status = WaitForMultipleObjects(ARRAYSIZE(signals), signals, FALSE, 2000);
        if (status == WAIT_OBJECT_0 || status == WAIT_FAILED) break;
        if (status == WAIT_OBJECT_0 + 1) {
            WCHAR id[ID_LEN];
            AcquireSRWLockExclusive(&worker.lock);
            wcscpy_s(id, ARRAYSIZE(id), worker.id);
            BOOL calls = worker.communications, dual = worker.dual;
            worker.queued = FALSE;
            ReleaseSRWLockExclusive(&worker.lock);
            switched = TRUE;
            switch_result = SUCCEEDED(service) ? set_device(id, calls, dual) : service;
        }
    }
    if (audio) IMMDeviceEnumerator_Release(audio);
    if (previous) HeapFree(GetProcessHeap(),0,previous);
    if (SUCCEEDED(init)) CoUninitialize();
    return 0;
}

BOOL audio_start(HWND window, const Preferences *prefs) {
    worker.window = window;
    worker.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    worker.work = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!worker.stop || !worker.work) return FALSE;
    memcpy(worker.startup, prefs->startup, sizeof(worker.startup));
    worker.startup_dual = prefs->dual;
    worker.thread = CreateThread(NULL, 0, run_audio, NULL, 0, NULL);
    return worker.thread != NULL;
}

BOOL audio_switch(const WCHAR *id, BOOL communications, BOOL dual) {
    if (!worker.thread) return FALSE;
    AcquireSRWLockExclusive(&worker.lock);
    BOOL accepted = !worker.queued;
    if (accepted) {
        wcscpy_s(worker.id, ARRAYSIZE(worker.id), id);
        worker.communications = communications;
        worker.dual = dual;
        worker.queued = TRUE;
        SetEvent(worker.work);
    }
    ReleaseSRWLockExclusive(&worker.lock);
    return accepted;
}

void audio_stop(void) {
    if (worker.stop) SetEvent(worker.stop);
    /* A blocked driver must not hold up process shutdown. */
}
