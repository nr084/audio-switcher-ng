use crate::{
    audio::{Device, Flow},
    settings::Preferences,
};
use eframe::egui::{
    self, Align2, Color32, FontId, Pos2, Rect, Response, Sense, Stroke, StrokeKind, Ui, Vec2, pos2,
};

pub struct Palette {
    pub surface: Color32,
    pub panel: Color32,
    pub hover: Color32,
    pub selected: Color32,
    pub border: Color32,
    pub accent: Color32,
    pub text: Color32,
    pub muted: Color32,
}

impl Palette {
    pub fn from_ui(ui: &Ui) -> Self {
        let rgb = Color32::from_rgb;
        if ui.visuals().dark_mode {
            Self {
                surface: rgb(20, 25, 36),
                panel: rgb(28, 35, 50),
                hover: rgb(38, 48, 69),
                selected: rgb(36, 54, 91),
                border: rgb(51, 65, 92),
                accent: rgb(150, 182, 255),
                text: rgb(239, 244, 255),
                muted: rgb(172, 184, 209),
            }
        } else {
            Self {
                surface: rgb(245, 248, 253),
                panel: Color32::WHITE,
                hover: rgb(236, 242, 255),
                selected: rgb(225, 235, 255),
                border: rgb(211, 221, 239),
                accent: rgb(42, 75, 171),
                text: rgb(22, 32, 54),
                muted: rgb(74, 91, 123),
            }
        }
    }
}

pub fn title(ui: &mut Ui, title: &str, description: &str) {
    let c = Palette::from_ui(ui);
    ui.label(egui::RichText::new(title).size(25.0).strong().color(c.text));
    ui.label(egui::RichText::new(description).size(13.0).color(c.muted));
}

pub fn device_row(
    ui: &mut Ui,
    device: &Device,
    p: &Preferences,
    favorite: bool,
    startup: bool,
    texture: Option<egui::TextureId>,
) -> Response {
    let c = Palette::from_ui(ui);
    let response = ui.allocate_response(Vec2::new(ui.available_width(), 60.0), Sense::click());
    let rect = response.rect;
    let painter = ui.painter_at(rect);
    let active = device.default;
    let fill = if active {
        c.selected
    } else if response.hovered() {
        c.hover
    } else {
        c.panel
    };
    painter.rect(
        rect,
        9.0,
        fill,
        Stroke::new(
            1.0_f32,
            if response.has_focus() {
                c.accent
            } else {
                c.border
            },
        ),
        StrokeKind::Inside,
    );
    let badge =
        Rect::from_center_size(pos2(rect.left() + 28.0, rect.center().y), Vec2::splat(35.0));
    painter.rect_filled(badge, 8.0, if active { c.accent } else { c.surface });
    let glyph = if active { c.surface } else { c.accent };
    if let Some(texture) = texture {
        painter.image(
            texture,
            badge.shrink(2.0),
            Rect::from_min_max(Pos2::ZERO, pos2(1.0, 1.0)),
            if device.active() {
                Color32::WHITE
            } else {
                Color32::from_white_alpha(120)
            },
        );
    } else {
        paint_device(&painter, badge.center(), device.flow, device.form, glyph);
    }
    let (name, detail) = device
        .name
        .rsplit_once(" (")
        .filter(|(_, suffix)| suffix.ends_with(')'))
        .map_or((device.name.as_str(), ""), |(name, suffix)| {
            (name, &suffix[..suffix.len() - 1])
        });
    let status = match device.state {
        1 if active => p.tr("По умолчанию", "Default device"),
        1 if device.communications => p.tr("Для связи", "Communications"),
        1 => p.tr("Готово", "Ready"),
        2 => p.tr("Отключено", "Disabled"),
        8 => p.tr("Отсоединено", "Unplugged"),
        _ => p.tr("Недоступно", "Unavailable"),
    };
    let secondary = [
        (!detail.is_empty()).then_some(detail),
        Some(status),
        (active && device.communications).then_some(p.tr("Связь", "Communications")),
        startup.then_some(p.tr("При запуске", "On startup")),
    ]
    .into_iter()
    .flatten()
    .collect::<Vec<_>>()
    .join("  ·  ");
    let text_left = rect.left() + 54.0;
    let text_right = rect.right() - if favorite { 44.0 } else { 22.0 };
    let text_rect =
        Rect::from_min_max(pos2(text_left, rect.top()), pos2(text_right, rect.bottom()));
    let clipped = painter.with_clip_rect(text_rect);
    clipped.text(
        pos2(text_left, rect.top() + 20.0),
        Align2::LEFT_CENTER,
        name,
        FontId::proportional(15.0),
        if device.active() { c.text } else { c.muted },
    );
    clipped.text(
        pos2(text_left, rect.top() + 41.0),
        Align2::LEFT_CENTER,
        secondary,
        FontId::proportional(12.0),
        if active { c.accent } else { c.muted },
    );
    if favorite {
        painter.text(
            pos2(rect.right() - 17.0, rect.center().y),
            Align2::CENTER_CENTER,
            "★",
            FontId::proportional(16.0),
            c.accent,
        );
    } else if active {
        painter.circle_filled(pos2(rect.right() - 13.0, rect.center().y), 3.0, c.accent);
    }
    response.widget_info(|| {
        egui::WidgetInfo::selected(
            egui::WidgetType::SelectableLabel,
            true,
            active,
            &device.name,
        )
    });
    response.on_hover_text(&device.name)
}

fn paint_device(p: &egui::Painter, center: Pos2, flow: Flow, form: u32, color: Color32) {
    let stroke = Stroke::new(1.6_f32, color);
    let at = |x, y| center + Vec2::new(x, y);
    let line = |x1, y1, x2, y2| {
        p.line_segment([at(x1, y1), at(x2, y2)], stroke);
    };
    if flow == Flow::Input {
        p.rect_stroke(
            Rect::from_min_max(at(-3.0, -9.0), at(3.0, 3.0)),
            3.0,
            stroke,
            StrokeKind::Inside,
        );
        p.line(
            vec![
                at(-6.0, -1.0),
                at(-6.0, 3.0),
                at(-3.0, 6.0),
                at(3.0, 6.0),
                at(6.0, 3.0),
                at(6.0, -1.0),
            ],
            stroke,
        );
        line(0.0, 6.0, 0.0, 9.0);
        line(-3.0, 9.0, 3.0, 9.0);
    } else if matches!(form, 3 | 5) {
        p.line(
            vec![
                at(-8.0, 4.0),
                at(-8.0, -2.0),
                at(-5.0, -7.0),
                at(0.0, -9.0),
                at(5.0, -7.0),
                at(8.0, -2.0),
                at(8.0, 4.0),
            ],
            stroke,
        );
        for x in [-7.0, 7.0] {
            p.rect_filled(
                Rect::from_center_size(at(x, 4.0), Vec2::new(4.0, 7.0)),
                2.0,
                color,
            );
        }
    } else if matches!(form, 8 | 9) {
        p.rect_stroke(
            Rect::from_min_max(at(-9.0, -7.0), at(9.0, 5.0)),
            2.0,
            stroke,
            StrokeKind::Inside,
        );
        line(0.0, 5.0, 0.0, 8.0);
        line(-4.0, 8.0, 4.0, 8.0);
    } else {
        p.line(
            vec![
                at(-8.0, -3.0),
                at(-4.0, -3.0),
                at(2.0, -7.0),
                at(2.0, 7.0),
                at(-4.0, 3.0),
                at(-8.0, 3.0),
                at(-8.0, -3.0),
            ],
            stroke,
        );
        p.line(
            vec![at(5.0, -4.0), at(8.0, -1.0), at(8.0, 1.0), at(5.0, 4.0)],
            stroke,
        );
    }
}
