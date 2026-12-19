#[path = "src/icon.rs"]
mod icon;

use std::{env, fs, path::PathBuf, process::Command};

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=src/icon.rs");
    println!("cargo:rerun-if-env-changed=AUDIOSWITCHER_BUILD_YEAR");
    let rustc = Command::new(env::var_os("RUSTC").unwrap())
        .arg("--version")
        .output()
        .expect("rustc");
    println!(
        "cargo:rustc-env=BUILD_RUSTC={}",
        String::from_utf8_lossy(&rustc.stdout).trim()
    );
    let year = env::var("AUDIOSWITCHER_BUILD_YEAR").unwrap_or_else(|_| {
        let output = Command::new("powershell.exe")
            .args([
                "-NoProfile",
                "-Command",
                "(Get-Date).ToUniversalTime().Year",
            ])
            .output()
            .expect("compilation year");
        assert!(output.status.success());
        String::from_utf8_lossy(&output.stdout).trim().to_owned()
    });
    println!("cargo:rustc-env=BUILD_YEAR={year}");
    let version = env::var("CARGO_PKG_VERSION").unwrap();
    let display = version
        .strip_suffix(".0")
        .expect("release format MAJOR.MINOR.0");
    println!("cargo:rustc-env=APP_VERSION={display}");

    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    fs::write(out.join("app.ico"), icon::ico(0, icon::BRAND)).expect("write icon");
    fs::write(
        out.join("setup.ico"),
        icon::ico(icon::SETUP, [10, 124, 112]),
    )
    .expect("write setup icon");
    let rc =
        PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").unwrap()).join(".tools/sdk/bin/rc.exe");
    if rc.is_file() {
        fs::write(out.join("app.rc"), "101 ICON \"app.ico\"\r\n").expect("write resource script");
        let status = Command::new(rc)
            .current_dir(&out)
            .args(["/nologo", "/foapp.res", "app.rc"])
            .status()
            .expect("start rc.exe");
        assert!(status.success(), "compile Windows resources");
        println!("cargo:rustc-link-arg={}", out.join("app.res").display());
    }
}
