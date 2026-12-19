use crate::settings::{Preferences, data_dir};
use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::{
    fs,
    io::{Read, Write},
    path::PathBuf,
    process::Command,
    sync::mpsc,
    thread,
    time::{Duration, SystemTime, UNIX_EPOCH},
};

const API: &str = "https://api.github.com/repos/nr084/audio-switcher-ng/releases/latest";
const DOWNLOAD: &str = "https://github.com/nr084/audio-switcher-ng/releases/download/";
const INTERVAL: u64 = 86_400;
const LIMIT: u64 = 64 * 1024 * 1024;

#[derive(Clone, Deserialize)]
struct Asset {
    name: String,
    browser_download_url: String,
    digest: Option<String>,
    size: u64,
}

#[derive(Deserialize)]
struct Release {
    tag_name: String,
    assets: Vec<Asset>,
}

enum State {
    Idle,
    Checking,
    Current,
    Failed(String),
    Offered(String, Asset),
    Installing,
}

enum Event {
    Checked(Result<Option<(String, Asset)>, String>),
    Installed(Result<(), String>),
}

pub struct Updater {
    state: State,
    send: mpsc::Sender<Event>,
    receive: mpsc::Receiver<Event>,
    last_attempt: u64,
}

fn now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

fn version(text: &str) -> Option<(u32, u32, u32)> {
    let mut parts = text.trim_start_matches('v').split('.');
    let parsed = (
        parts.next()?.parse().ok()?,
        parts.next()?.parse().ok()?,
        parts.next()?.parse().ok()?,
    );
    parts.next().is_none().then_some(parsed)
}

fn agent() -> ureq::Agent {
    use ureq::tls::{RootCerts, TlsConfig, TlsProvider};
    ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(90)))
        .tls_config(
            TlsConfig::builder()
                .provider(TlsProvider::NativeTls)
                .root_certs(RootCerts::PlatformVerifier)
                .build(),
        )
        .build()
        .into()
}

fn check() -> Result<Option<(String, Asset)>, Box<dyn std::error::Error>> {
    let response = agent()
        .get(API)
        .header("User-Agent", crate::TITLE)
        .header("Accept", "application/vnd.github+json")
        .call()?;
    let mut body = Vec::new();
    response
        .into_body()
        .into_reader()
        .take(2 * 1024 * 1024)
        .read_to_end(&mut body)?;
    let release: Release = serde_json::from_slice(&body)?;
    let Some(remote) = version(&release.tag_name) else {
        return Ok(None);
    };
    if Some(remote) <= version(env!("CARGO_PKG_VERSION")) {
        return Ok(None);
    }
    let architecture = match std::env::consts::ARCH {
        "x86" => "x86",
        "aarch64" => "arm64",
        _ => "x64",
    };
    let name = format!("Audio-Switcher-ng-setup-{architecture}.exe");
    let expected = format!("{DOWNLOAD}{}/{name}", release.tag_name);
    let asset = release
        .assets
        .into_iter()
        .find(|asset| {
            asset.name == name
                && asset.browser_download_url == expected
                && asset
                    .digest
                    .as_deref()
                    .is_some_and(|digest| digest.starts_with("sha256:"))
                && (1..=LIMIT).contains(&asset.size)
        })
        .ok_or("Compatible release asset with SHA-256 missing")?;
    Ok(Some((release.tag_name, asset)))
}

fn path() -> std::io::Result<PathBuf> {
    Ok(data_dir()?.join("update-setup.exe"))
}

fn install(asset: Asset) -> Result<(), Box<dyn std::error::Error>> {
    let path = path()?;
    let mut reader = agent()
        .get(&asset.browser_download_url)
        .header("User-Agent", crate::TITLE)
        .call()?
        .into_body()
        .into_reader()
        .take(asset.size + 1);
    let mut bytes = Vec::new();
    reader.read_to_end(&mut bytes)?;
    if bytes.len() as u64 != asset.size {
        return Err("Invalid download size".into());
    }
    let actual = format!("sha256:{:x}", Sha256::digest(&bytes));
    if asset.digest.as_deref() != Some(actual.as_str()) {
        return Err("SHA-256 mismatch".into());
    }
    let result = (|| {
        let mut file = fs::OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&path)?;
        file.write_all(&bytes)?;
        drop(file);
        Command::new(&path).arg("/CLOSEAPPLICATIONS").spawn()
    })();
    if result.is_err() {
        let _ = fs::remove_file(path);
    }
    result?;
    Ok(())
}

impl Updater {
    pub fn new() -> Self {
        let (send, receive) = mpsc::channel();
        // On restart after setup, Windows can still hold the installer open briefly.
        thread::spawn(|| {
            if let Ok(path) = path() {
                for _ in 0..30 {
                    match fs::remove_file(&path) {
                        Ok(()) => break,
                        Err(error) if error.kind() == std::io::ErrorKind::NotFound => break,
                        Err(_) => thread::sleep(Duration::from_secs(1)),
                    }
                }
            }
        });
        Self {
            state: State::Idle,
            send,
            receive,
            last_attempt: 0,
        }
    }

    pub fn can_check(&self, p: &Preferences) -> bool {
        !matches!(self.state, State::Checking | State::Installing)
            && now().saturating_sub(p.last_update.max(self.last_attempt)) >= INTERVAL
    }

    pub fn check(&mut self, p: &mut Preferences) {
        if !self.can_check(p) {
            return;
        }
        self.last_attempt = now();
        p.last_update = self.last_attempt;
        if let Err(error) = p.save() {
            self.state = State::Failed(error.to_string());
            return;
        }
        self.state = State::Checking;
        let send = self.send.clone();
        thread::spawn(move || {
            let _ = send.send(Event::Checked(check().map_err(|error| error.to_string())));
        });
    }

    pub fn available(&self) -> Option<&str> {
        if let State::Offered(version, _) = &self.state {
            Some(version)
        } else {
            None
        }
    }

    pub fn install(&mut self) {
        let State::Offered(_, asset) = &self.state else {
            return;
        };
        let asset = asset.clone();
        self.state = State::Installing;
        let send = self.send.clone();
        thread::spawn(move || {
            let _ = send.send(Event::Installed(
                install(asset).map_err(|error| error.to_string()),
            ));
        });
    }

    pub fn poll(&mut self) -> bool {
        if let Ok(event) = self.receive.try_recv() {
            self.state = match event {
                Event::Installed(Ok(())) => return true,
                Event::Checked(Ok(Some((version, asset)))) => State::Offered(version, asset),
                Event::Checked(Ok(None)) => State::Current,
                Event::Checked(Err(error)) | Event::Installed(Err(error)) => State::Failed(error),
            };
        }
        false
    }

    pub fn message(&self, p: &Preferences) -> Option<String> {
        Some(match &self.state {
            State::Idle if !self.can_check(p) => p
                .tr(
                    "Проверка доступна раз в 24 часа",
                    "Checks are available once every 24 hours",
                )
                .into(),
            State::Idle => return None,
            State::Checking => p.tr("Проверяю…", "Checking…").into(),
            State::Current => p
                .tr("Установлена актуальная версия", "You’re up to date")
                .into(),
            State::Offered(version, _) => {
                format!("{} {version}", p.tr("Доступна версия", "Available version"))
            }
            State::Installing => p.tr("Загрузка установщика…", "Downloading setup…").into(),
            State::Failed(error) => {
                format!("{} · {error}", p.tr("Ошибка обновления", "Update error"))
            }
        })
    }
}
