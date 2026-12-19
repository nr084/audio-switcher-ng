use serde::{Deserialize, Serialize};
use std::ffi::c_void;
use windows::{
    Win32::{
        Devices::FunctionDiscovery::PKEY_Device_FriendlyName,
        Media::Audio::*,
        System::Com::{
            CLSCTX_ALL, COINIT_APARTMENTTHREADED, CoCreateInstance, CoInitializeEx, CoTaskMemFree,
            CoUninitialize, STGM_READ,
        },
    },
    core::{GUID, HRESULT, IUnknown, Interface, PCWSTR},
};

#[derive(Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Flow {
    Output,
    Input,
}

impl Flow {
    fn native(self) -> EDataFlow {
        match self {
            Self::Output => eRender,
            Self::Input => eCapture,
        }
    }
}

#[derive(Clone)]
pub struct Device {
    pub id: String,
    pub name: String,
    pub flow: Flow,
    pub state: u32,
    pub default: bool,
    pub communications: bool,
    pub form: u32,
    pub icon: Option<String>,
}

impl Device {
    pub fn active(&self) -> bool {
        self.state == 1
    }
}

#[repr(C)]
struct PolicyVtbl {
    base: windows::core::IUnknown_Vtbl,
    unused: [usize; 10],
    set_default: unsafe extern "system" fn(*mut c_void, PCWSTR, ERole) -> HRESULT,
}

#[repr(transparent)]
#[derive(Clone)]
struct Policy(IUnknown);

unsafe impl Interface for Policy {
    type Vtable = PolicyVtbl;
    const IID: GUID = GUID::from_u128(0xf8679f50_850a_41cf_9c72_430f290290c8);
}

pub struct Audio(IMMDeviceEnumerator, Apartment);

impl Audio {
    pub fn new() -> windows::core::Result<Self> {
        unsafe {
            CoInitializeEx(None, COINIT_APARTMENTTHREADED).ok()?;
            CoCreateInstance(&MMDeviceEnumerator, None, CLSCTX_ALL)
                .map(|enumerator| Self(enumerator, Apartment))
                .inspect_err(|_| CoUninitialize())
        }
    }

    fn id(device: &IMMDevice) -> windows::core::Result<String> {
        unsafe {
            let buffer = device.GetId()?;
            let result = buffer.to_string();
            CoTaskMemFree(Some(buffer.0.cast()));
            Ok(result?)
        }
    }

    pub fn list(&self) -> windows::core::Result<Vec<Device>> {
        const ICON: windows::Win32::UI::Shell::PropertiesSystem::PROPERTYKEY =
            windows::Win32::UI::Shell::PropertiesSystem::PROPERTYKEY {
                fmtid: GUID::from_u128(0x259abffc_50a7_47ce_af08_68c9a7d73366),
                pid: 12,
            };
        const FORM: windows::Win32::UI::Shell::PropertiesSystem::PROPERTYKEY =
            windows::Win32::UI::Shell::PropertiesSystem::PROPERTYKEY {
                fmtid: GUID::from_u128(0x1da5d803_d492_4edd_8c23_e0c0ffee7f0e),
                pid: 0,
            };
        let mut devices = Vec::new();
        unsafe {
            for flow in [Flow::Output, Flow::Input] {
                let default_id = |role| {
                    self.0
                        .GetDefaultAudioEndpoint(flow.native(), role)
                        .and_then(|device| Self::id(&device))
                        .ok()
                };
                let default = default_id(eMultimedia);
                let communications = default_id(eCommunications);
                let endpoints = self
                    .0
                    .EnumAudioEndpoints(flow.native(), DEVICE_STATE(DEVICE_STATEMASK_ALL))?;
                for index in 0..endpoints.GetCount()? {
                    let endpoint = endpoints.Item(index)?;
                    let id = Self::id(&endpoint)?;
                    let properties = endpoint.OpenPropertyStore(STGM_READ)?;
                    let name = properties
                        .GetValue(&PKEY_Device_FriendlyName)
                        .map(|value| value.to_string())
                        .unwrap_or_else(|_| id.clone());
                    let form = properties
                        .GetValue(&FORM)
                        .ok()
                        .and_then(|value| u32::try_from(&value).ok())
                        .unwrap_or(u32::MAX);
                    devices.push(Device {
                        default: default.as_ref() == Some(&id),
                        communications: communications.as_ref() == Some(&id),
                        id,
                        icon: properties
                            .GetValue(&ICON)
                            .ok()
                            .map(|value| value.to_string())
                            .filter(|value| !value.trim().is_empty()),
                        name,
                        flow,
                        form,
                        state: endpoint.GetState()?.0,
                    });
                }
            }
        }
        devices.sort_by_cached_key(|device| (device.name.to_lowercase(), device.id.clone()));
        Ok(devices)
    }

    pub fn set(id: &str, communications_only: bool, both: bool) -> windows::core::Result<()> {
        const CLASS: GUID = GUID::from_u128(0x870af99c_171d_4f9e_af0d_e63df40c2bc9);
        let id: Vec<u16> = id.encode_utf16().chain([0]).collect();
        unsafe {
            let policy: Policy = CoCreateInstance(&CLASS, None, CLSCTX_ALL)?;
            let set = |role| {
                (policy.vtable().set_default)(policy.as_raw(), PCWSTR(id.as_ptr()), role).ok()
            };
            if !communications_only {
                set(eConsole)?;
                set(eMultimedia)?;
            }
            if communications_only || both {
                set(eCommunications)?;
            }
        }
        Ok(())
    }
}

struct Apartment;
impl Drop for Apartment {
    fn drop(&mut self) {
        unsafe {
            CoUninitialize();
        }
    }
}
