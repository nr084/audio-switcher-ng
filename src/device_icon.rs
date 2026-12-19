use windows::Win32::{
    Graphics::Gdi::*,
    System::Environment::ExpandEnvironmentStringsW,
    UI::WindowsAndMessaging::{DI_NORMAL, DestroyIcon, DrawIconEx, HICON, PrivateExtractIconsW},
};
use windows::core::PCWSTR;

pub fn raster(location: &str, size: u32) -> Option<Vec<u8>> {
    let (path, index) = location
        .rsplit_once(',')
        .and_then(|(path, index)| Some((path, index.trim().parse::<i32>().ok()?)))
        .unwrap_or((location, 0));
    let path: Vec<u16> = path
        .trim()
        .trim_start_matches('@')
        .trim_matches('"')
        .encode_utf16()
        .chain([0])
        .collect();
    let mut expanded = [0; 260];
    let mut icon = [HICON::default()];
    unsafe {
        let length = ExpandEnvironmentStringsW(PCWSTR(path.as_ptr()), Some(&mut expanded));
        if length == 0
            || length as usize > expanded.len()
            || expanded[1] != u16::from(b':')
            || PrivateExtractIconsW(
                &expanded,
                index,
                size as i32,
                size as i32,
                Some(&mut icon),
                None,
                0,
            ) != 1
            || icon[0].is_invalid()
        {
            return None;
        }
        let result = pixels(icon[0], size);
        let _ = DestroyIcon(icon[0]);
        result
    }
}

unsafe fn pixels(icon: HICON, size: u32) -> Option<Vec<u8>> {
    let size = size as i32;
    let info = BITMAPINFO {
        bmiHeader: BITMAPINFOHEADER {
            biSize: std::mem::size_of::<BITMAPINFOHEADER>() as u32,
            biWidth: size,
            biHeight: -size,
            biPlanes: 1,
            biBitCount: 32,
            biCompression: BI_RGB.0,
            ..Default::default()
        },
        ..Default::default()
    };
    unsafe {
        let dc = CreateCompatibleDC(None);
        if dc.is_invalid() {
            return None;
        }
        let mut data = std::ptr::null_mut();
        let bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &mut data, None, 0);
        let result = bitmap.ok().and_then(|bitmap| {
            let previous = SelectObject(dc, bitmap);
            let result = if previous.is_invalid() || data.is_null() {
                None
            } else {
                let pixels =
                    std::slice::from_raw_parts_mut(data.cast::<u8>(), (size * size * 4) as usize);
                // Drawing against two backgrounds restores transparency for legacy AND-mask icons too.
                pixels.fill(0);
                let dark = DrawIconEx(dc, 0, 0, icon, size, size, 0, None, DI_NORMAL)
                    .ok()
                    .map(|()| {
                        let _ = GdiFlush();
                        pixels.to_vec()
                    });
                pixels.fill(255);
                let light = DrawIconEx(dc, 0, 0, icon, size, size, 0, None, DI_NORMAL).is_ok();
                let _ = GdiFlush();
                dark.filter(|_| light).map(|dark| {
                    let mut rgba = Vec::with_capacity(dark.len());
                    for (black, white) in dark.chunks_exact(4).zip(pixels.chunks_exact(4)) {
                        let alpha = 255 - white[1].saturating_sub(black[1]);
                        let straight = |channel: usize| {
                            (u32::from(black[channel]) * 255 / u32::from(alpha.max(1))).min(255)
                                as u8
                        };
                        rgba.extend([straight(2), straight(1), straight(0), alpha]);
                    }
                    rgba
                })
            };
            if !previous.is_invalid() {
                SelectObject(dc, previous);
            }
            let _ = DeleteObject(bitmap);
            result
        });
        let _ = DeleteDC(dc);
        result
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn reads_windows_icon_at_tray_and_hidpi_sizes() {
        for size in [16, 48, 96] {
            let rgba = super::raster("@%SystemRoot%\\System32\\mmres.dll,-3010", size).unwrap();
            assert_eq!(rgba.len(), (size * size * 4) as usize);
            let alpha = rgba.chunks_exact(4).map(|pixel| pixel[3]);
            assert_eq!(alpha.clone().min(), Some(0), "{size}px");
            let peak = alpha.max().unwrap();
            assert!(peak > 127, "{size}px has peak alpha {peak}");
        }
    }
}
