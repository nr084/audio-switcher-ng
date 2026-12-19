use serde::{Deserialize, Serialize};
use std::os::windows::process::CommandExt;
use std::{fs, io, path::PathBuf, process::Command, sync::mpsc, thread, time::Duration};
use windows::Win32::UI::{
    Input::KeyboardAndMouse::{HOT_KEY_MODIFIERS, MOD_NOREPEAT, RegisterHotKey, UnregisterHotKey},
    WindowsAndMessaging::{MSG, PM_REMOVE, PeekMessageW, WM_HOTKEY},
};

pub fn data_dir() -> io::Result<PathBuf> {
    let path = std::env::var_os("LOCALAPPDATA")
        .map(PathBuf::from)
        .ok_or_else(|| io::Error::other("LOCALAPPDATA"))?
        .join("Audio-Switcher-ng");
    fs::create_dir_all(&path)?;
    Ok(path)
}

#[derive(Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct Preferences {
    pub russian: bool,
    pub theme: u8,
    pub close_to_tray: bool,
    pub autostart: bool,
    pub minimized: bool,
    pub dual: bool,
    pub disabled: bool,
    pub disconnected: bool,
    pub hotkeys_enabled: bool,
    pub auto_update: bool,
    pub favorites: Vec<String>,
    pub startup: [Option<String>; 2],
    pub bindings: Vec<Binding>,
    pub last_update: u64,
}

impl Default for Preferences {
    fn default() -> Self {
        Self {
            russian: unsafe { windows::Win32::Globalization::GetUserDefaultUILanguage() } & 0x3ff
                == 0x19,
            theme: 0,
            close_to_tray: true,
            autostart: false,
            minimized: false,
            dual: false,
            disabled: false,
            disconnected: false,
            hotkeys_enabled: true,
            auto_update: true,
            favorites: Vec::new(),
            startup: [None, None],
            bindings: Vec::new(),
            last_update: 0,
        }
    }
}

impl Preferences {
    pub fn tr<'a>(&self, ru: &'a str, en: &'a str) -> &'a str {
        if self.russian { ru } else { en }
    }

    pub fn load() -> Self {
        data_dir()
            .and_then(|path| fs::read(path.join("settings.json")))
            .ok()
            .and_then(|bytes| serde_json::from_slice(&bytes).ok())
            .unwrap_or_default()
    }

    pub fn save(&self) -> io::Result<()> {
        let path = data_dir()?;
        let temp = path.join("settings.pending");
        let result = fs::write(&temp, serde_json::to_vec_pretty(self)?)
            .and_then(|()| fs::rename(&temp, path.join("settings.json")));
        if result.is_err() {
            let _ = fs::remove_file(temp);
        }
        result
    }
}

pub fn autostart(enable: bool) -> io::Result<()> {
    let executable = std::env::current_exe()?;
    let value = format!("\"{}\" --tray", executable.display());
    let mut command = Command::new("reg.exe");
    let key = r"HKCU\Software\Microsoft\Windows\CurrentVersion\Run";
    if enable {
        command.args([
            "add",
            key,
            "/v",
            "Audio-Switcher-ng",
            "/t",
            "REG_SZ",
            "/d",
            &value,
            "/f",
        ]);
    } else {
        command.args(["delete", key, "/v", "Audio-Switcher-ng", "/f"]);
    }
    let status = command.creation_flags(0x08000000).output()?;
    if status.status.success() {
        Ok(())
    } else {
        Err(io::Error::other(
            String::from_utf8_lossy(&status.stderr).into_owned(),
        ))
    }
}

#[derive(Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Binding {
    pub device: String,
    pub ctrl: bool,
    pub alt: bool,
    pub shift: bool,
    pub win: bool,
    pub key: u32,
}

impl Binding {
    pub fn modifiers(&self) -> u32 {
        u32::from(self.alt)
            | (u32::from(self.ctrl) << 1)
            | (u32::from(self.shift) << 2)
            | (u32::from(self.win) << 3)
    }

    pub fn name(key: u32) -> String {
        match key {
            0x70..=0x87 => format!("F{}", key - 0x6f),
            0x30..=0x39 | 0x41..=0x5a => (key as u8 as char).to_string(),
            _ => format!("0x{key:X}"),
        }
    }

    pub fn key_code(name: &str) -> Option<u32> {
        match name.as_bytes() {
            [key @ (b'A'..=b'Z' | b'0'..=b'9')] => Some(u32::from(*key)),
            _ => {
                let number: u32 = name.strip_prefix('F')?.parse().ok()?;
                ((1..=24).contains(&number) && number != 12).then(|| 0x6f + number)
            }
        }
    }

    pub fn label(&self) -> String {
        let mut keys: Vec<String> = [
            ("Ctrl", self.ctrl),
            ("Alt", self.alt),
            ("Shift", self.shift),
            ("Win", self.win),
        ]
        .into_iter()
        .filter(|(_, enabled)| *enabled)
        .map(|(key, _)| key.to_owned())
        .collect();
        keys.push(Self::name(self.key));
        keys.join("+")
    }
}

pub struct Hotkeys {
    config: mpsc::Sender<Vec<Binding>>,
    pub events: mpsc::Receiver<Result<String, String>>,
}

impl Hotkeys {
    pub fn new() -> Self {
        let (config, configurations) = mpsc::channel::<Vec<Binding>>();
        let (responses, events) = mpsc::channel();
        thread::spawn(move || {
            let mut active: Vec<Binding> = Vec::new();
            let mut msg = MSG::default();
            loop {
                // RegisterHotKey posts WM_HOTKEY to this thread's message queue.
                while unsafe { PeekMessageW(&mut msg, None, WM_HOTKEY, WM_HOTKEY, PM_REMOVE) }
                    .as_bool()
                {
                    if let Some(binding) = active.get(msg.wParam.0) {
                        let _ = responses.send(Ok(binding.device.clone()));
                    }
                }
                match configurations.recv_timeout(Duration::from_millis(40)) {
                    Ok(bindings) => {
                        for i in 0..active.len() {
                            let _ = unsafe { UnregisterHotKey(None, i as i32) };
                        }
                        while unsafe {
                            PeekMessageW(&mut msg, None, WM_HOTKEY, WM_HOTKEY, PM_REMOVE)
                        }
                        .as_bool()
                        {}
                        active.clear();
                        for binding in bindings {
                            let modifiers = HOT_KEY_MODIFIERS(binding.modifiers()) | MOD_NOREPEAT;
                            match unsafe {
                                RegisterHotKey(None, active.len() as i32, modifiers, binding.key)
                            } {
                                Ok(()) => active.push(binding),
                                Err(error) => {
                                    let _ = responses
                                        .send(Err(format!("{} · {error}", binding.label())));
                                }
                            }
                        }
                    }
                    Err(mpsc::RecvTimeoutError::Disconnected) => break,
                    Err(mpsc::RecvTimeoutError::Timeout) => continue,
                }
            }
        });
        Self { config, events }
    }

    pub fn configure(&self, bindings: Vec<Binding>) {
        let _ = self.config.send(bindings);
    }
}
