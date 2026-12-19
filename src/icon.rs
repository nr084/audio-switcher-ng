pub const BRAND: [u8; 3] = [50, 89, 217];
pub const SETUP: u32 = u32::MAX - 1;
pub const SIZES: [usize; 10] = [16, 20, 24, 28, 32, 40, 48, 64, 128, 256];

pub fn raster(size: usize, form: u32, accent: [u8; 3]) -> Vec<u8> {
    let mut image = Vec::with_capacity(size * size * 4);
    for y in 0..size {
        for x in 0..size {
            let mut sum = [0u32; 4];
            for dy in [0.125, 0.375, 0.625, 0.875] {
                for dx in [0.125, 0.375, 0.625, 0.875] {
                    let px = (x as f32 + dx) / size as f32 * 32.0;
                    let py = (y as f32 + dy) / size as f32 * 32.0;
                    let corner = (px.clamp(9.0, 23.0) - px, py.clamp(9.0, 23.0) - py);
                    if corner.0 * corner.0 + corner.1 * corner.1 > 49.0 {
                        continue;
                    }
                    let glyph = match form {
                        SETUP => {
                            let x = (px - 16.0).abs();
                            let arrow = (x <= 1.15 && (6.0..14.0).contains(&py))
                                || (x <= 4.2 && ((py - 15.0) + x).abs() <= 1.25);
                            let box_outline = py > 17.0
                                && py < 26.0
                                && x < 9.0
                                && (x > 7.0 || py > 24.0 || (py < 19.0 && x > 3.0));
                            arrow || box_outline
                        }
                        0 => {
                            let top = (8.0..=23.0).contains(&px) && (py - 11.0).abs() < 1.25
                                || (20.0..=25.0).contains(&px)
                                    && ((px - 25.0) + (py - 11.0).abs()).abs() < 1.55;
                            let bottom = (9.0..=24.0).contains(&px) && (py - 21.0).abs() < 1.25
                                || (7.0..=12.0).contains(&px)
                                    && ((px - 7.0) - (py - 21.0).abs()).abs() < 1.55;
                            top || bottom
                        }
                        3 | 5 => {
                            let radius = (px - 16.0).hypot(py - 16.0);
                            (py <= 16.0 && (7.0..=9.7).contains(&radius))
                                || ((6.2..=10.4).contains(&(px - 16.0).abs())
                                    && (15.0..=22.5).contains(&py))
                        }
                        8 | 9 => {
                            (7.0..=25.0).contains(&px)
                                && (9.0..=21.0).contains(&py)
                                && (px < 9.0 || px > 23.0 || py < 11.0 || py > 19.0)
                                || ((13.0..=19.0).contains(&px) && (22.0..=24.0).contains(&py))
                        }
                        1 => {
                            ((8.0..=12.0).contains(&px) && (12.0..=20.0).contains(&py))
                                || ((12.0..=17.0).contains(&px) && (py - 16.0).abs() <= px - 8.0)
                                || ((7.0..=9.0).contains(&(px - 15.0).hypot(py - 16.0))
                                    && px > 20.0)
                        }
                        _ => {
                            let amplitude = match px {
                                px if (7.0..10.0).contains(&px) || (22.0..25.0).contains(&px) => {
                                    2.8
                                }
                                px if (12.0..15.0).contains(&px) => 7.0,
                                px if (17.0..20.0).contains(&px) => 4.8,
                                _ => 0.0,
                            };
                            amplitude > 0.0 && (py - 16.0).abs() <= amplitude
                        }
                    };
                    let shade = (36.0 - (px + py * 2.0) * 0.60) as i16;
                    for i in 0..3 {
                        sum[i] += if glyph {
                            255
                        } else {
                            (i16::from(accent[i]) + shade).clamp(0, 255) as u32
                        };
                    }
                    sum[3] += 1;
                }
            }
            if sum[3] == 0 {
                image.extend([0; 4]);
            } else {
                image.extend([
                    (sum[0] / sum[3]) as u8,
                    (sum[1] / sum[3]) as u8,
                    (sum[2] / sum[3]) as u8,
                    (sum[3] * 255 / 16) as u8,
                ]);
            }
        }
    }
    image
}

#[allow(dead_code)]
pub fn ico(form: u32, accent: [u8; 3]) -> Vec<u8> {
    let mut directory = vec![0, 0, 1, 0, SIZES.len() as u8, 0];
    let mut payload = Vec::new();
    for size in SIZES {
        let rgba = raster(size, form, accent);
        let mask_stride = size.div_ceil(32) * 4;
        let length = 40 + rgba.len() + mask_stride * size;
        let offset = 6 + SIZES.len() * 16 + payload.len();
        directory.extend([size as u8, size as u8, 0, 0, 1, 0, 32, 0]);
        directory.extend((length as u32).to_le_bytes());
        directory.extend((offset as u32).to_le_bytes());
        for value in [40, size as u32, 2 * size as u32] {
            payload.extend(value.to_le_bytes());
        }
        payload.extend([1, 0, 32, 0]);
        for value in [0, rgba.len() as u32, 0, 0, 0, 0] {
            payload.extend(value.to_le_bytes());
        }
        for row in rgba.chunks_exact(size * 4).rev() {
            for pixel in row.chunks_exact(4) {
                payload.extend([pixel[2], pixel[1], pixel[0], pixel[3]]);
            }
        }
        for row in rgba.chunks_exact(size * 4).rev() {
            let offset = payload.len();
            payload.resize(offset + mask_stride, 0);
            for (x, pixel) in row.chunks_exact(4).enumerate() {
                if pixel[3] == 0 {
                    payload[offset + x / 8] |= 0x80 >> (x % 8);
                }
            }
        }
    }
    directory.extend(payload);
    directory
}
