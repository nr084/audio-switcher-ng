#![windows_subsystem = "windows"]
mod audio;
mod device_icon;
mod icon;
mod settings;
mod update;
mod view;

use audio::{Audio, Device, Flow};
use eframe::egui::{self, Color32, RichText};
use settings::{Binding, Preferences};
use std::time::{Duration, Instant};
use tray_icon::{Icon, MouseButton, MouseButtonState, TrayIcon, TrayIconBuilder, TrayIconEvent};

const TITLE: &str = "Audio-Switcher-ng";

fn main() -> eframe::Result {
    let mutex = unsafe {
        windows::Win32::System::Threading::CreateMutexW(
            None,
            false,
            windows::core::w!("Local\\nr084.AudioSwitcherNg"),
        )
    };
    if unsafe { windows::Win32::Foundation::GetLastError() }
        == windows::Win32::Foundation::ERROR_ALREADY_EXISTS
    {
        return Ok(());
    }
    let preferences = Preferences::load();
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title(TITLE)
            .with_inner_size([520.0, 550.0])
            .with_min_inner_size([450.0, 400.0])
            .with_icon(egui::IconData {
                rgba: icon::raster(128, 0, icon::BRAND),
                width: 128,
                height: 128,
            })
            .with_visible(!preferences.minimized && !std::env::args().any(|arg| arg == "--tray")),
        ..Default::default()
    };
    let result = eframe::run_native(
        TITLE,
        options,
        Box::new(move |cc| {
            let mut fonts = egui::FontDefinitions::default();
            for path in [
                "C:\\Windows\\Fonts\\segoeui.ttf",
                "C:\\Windows\\Fonts\\arial.ttf",
            ] {
                if let Ok(bytes) = std::fs::read(path) {
                    fonts.font_data.insert(
                        "windows-ui".into(),
                        egui::FontData::from_owned(bytes).into(),
                    );
                    fonts
                        .families
                        .entry(egui::FontFamily::Proportional)
                        .or_default()
                        .insert(0, "windows-ui".into());
                    break;
                }
            }
            cc.egui_ctx.set_fonts(fonts);
            Ok(Box::new(App::new(preferences)))
        }),
    );
    if let Ok(handle) = mutex {
        let _ = unsafe { windows::Win32::Foundation::CloseHandle(handle) };
    }
    result
}

fn tray_icon(form: u32, accent: [u8; 3], size: u32) -> Icon {
    Icon::from_rgba(icon::raster(size as usize, form, accent), size, size).expect("RGBA icon")
}

fn tray_icon_size() -> u32 {
    use windows::Win32::UI::{
        HiDpi::{GetDpiForWindow, GetSystemMetricsForDpi},
        WindowsAndMessaging::{FindWindowW, SM_CXSMICON},
    };
    unsafe {
        FindWindowW(windows::core::w!("Shell_TrayWnd"), None)
            .ok()
            .map_or(16, |window| {
                let dpi = GetDpiForWindow(window).max(96);
                GetSystemMetricsForDpi(SM_CXSMICON, dpi).clamp(16, 128) as u32
            })
    }
}

enum DeviceCommand {
    Default(String),
    Communications(String),
    Startup(usize, String, bool),
    Favorite(String, bool),
    Shortcut(String),
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Tab {
    Output,
    Input,
    Settings,
    Hotkeys,
    About,
}

struct App {
    audio: Option<Audio>,
    devices: Vec<Device>,
    tray: Option<TrayIcon>,
    menu_open: tray_icon::menu::MenuId,
    menu_next: tray_icon::menu::MenuId,
    menu_exit: tray_icon::menu::MenuId,
    tray_labels: [tray_icon::menu::MenuItem; 3],
    preferences: Preferences,
    tab: Tab,
    error: String,
    next_refresh: Instant,
    tray_device: Option<(String, Option<String>, u32)>,
    device_icons: std::collections::HashMap<(String, u32), Option<egui::TextureHandle>>,
    capturing: bool,
    editing: Option<(Option<usize>, Binding)>,
    hotkeys: settings::Hotkeys,
    updates: update::Updater,
    quitting: bool,
}

impl App {
    fn new(preferences: Preferences) -> Self {
        use tray_icon::menu::{Menu, MenuItem};
        let menu = Menu::new();
        let open = MenuItem::new(preferences.tr("Открыть", "Open"), true, None);
        let next = MenuItem::new(preferences.tr("Следующий выход", "Next output"), true, None);
        let exit = MenuItem::new(preferences.tr("Выход", "Quit"), true, None);
        let _ = menu.append_items(&[&open, &next, &exit]);
        let tray = TrayIconBuilder::new()
            .with_menu(Box::new(menu))
            .with_menu_on_left_click(false)
            .with_tooltip(TITLE)
            .with_icon(tray_icon(0, icon::BRAND, tray_icon_size()))
            .build();
        let audio = Audio::new();
        let error = audio
            .as_ref()
            .err()
            .map(ToString::to_string)
            .or_else(|| tray.as_ref().err().map(ToString::to_string))
            .unwrap_or_default();
        let mut app = Self {
            audio: audio.ok(),
            tray: tray.ok(),
            devices: Vec::new(),
            preferences,
            menu_open: open.id().clone(),
            menu_next: next.id().clone(),
            menu_exit: exit.id().clone(),
            tray_labels: [open, next, exit],
            tab: Tab::Output,
            error,
            next_refresh: Instant::now(),
            tray_device: None,
            device_icons: Default::default(),
            capturing: false,
            editing: None,
            hotkeys: settings::Hotkeys::new(),
            updates: update::Updater::new(),
            quitting: false,
        };
        app.refresh();
        for id in app.preferences.startup.clone().into_iter().flatten() {
            if app
                .devices
                .iter()
                .any(|device| device.id == id && device.active())
            {
                app.activate(&id, false);
            }
        }
        app.register();
        app
    }

    fn refresh(&mut self) {
        self.next_refresh = Instant::now() + Duration::from_secs(2);
        let Some(audio) = &self.audio else { return };
        match audio.list() {
            Ok(devices) => self.devices = devices,
            Err(error) => {
                self.error = error.to_string();
                return;
            }
        }
        let device = self
            .devices
            .iter()
            .find(|d| d.flow == Flow::Output && d.default);
        let size = tray_icon_size();
        let marker = Some((
            device.map_or_else(String::new, |d| d.id.clone()),
            device.and_then(|d| d.icon.clone()),
            size,
        ));
        if marker != self.tray_device {
            self.tray_device = marker;
            if let Some(tray) = &self.tray {
                let (form, color, tooltip) =
                    device.map_or((0, [48, 101, 209], TITLE.to_owned()), |d| {
                        let hue =
                            d.id.bytes()
                                .fold(0u8, |acc, byte| acc.wrapping_mul(31).wrapping_add(byte));
                        let color = [35 + hue / 2, 70 + hue / 3, 175 + hue / 4];
                        (
                            d.form,
                            color,
                            format!("{TITLE} · {}", d.name.chars().take(85).collect::<String>()),
                        )
                    });
                let image = device
                    .and_then(|d| d.icon.as_deref())
                    .and_then(|location| device_icon::raster(location, size))
                    .and_then(|rgba| Icon::from_rgba(rgba, size, size).ok())
                    .unwrap_or_else(|| tray_icon(form, color, size));
                let _ = tray.set_icon(Some(image));
                let _ = tray.set_tooltip(Some(tooltip));
            }
        }
    }

    fn activate(&mut self, id: &str, communications: bool) {
        match Audio::set(id, communications, self.preferences.dual) {
            Ok(()) => {
                self.error.clear();
                self.refresh();
            }
            Err(error) => self.error = error.to_string(),
        }
    }

    fn cycle(&mut self) {
        self.refresh();
        let active: Vec<_> = self
            .devices
            .iter()
            .filter(|d| d.active() && d.flow == Flow::Output)
            .collect();
        let favorites: Vec<_> = active
            .iter()
            .copied()
            .filter(|d| self.preferences.favorites.contains(&d.id))
            .collect();
        let list = if favorites.is_empty() {
            active
        } else {
            favorites
        };
        if !list.is_empty() {
            let next = list
                .iter()
                .position(|d| d.default)
                .map_or(0, |i| (i + 1) % list.len());
            let id = list[next].id.clone();
            self.activate(&id, false);
        }
    }

    fn open(ctx: &egui::Context) {
        ctx.send_viewport_cmd(egui::ViewportCommand::Visible(true));
        ctx.send_viewport_cmd(egui::ViewportCommand::Minimized(false));
        ctx.send_viewport_cmd(egui::ViewportCommand::Focus);
    }

    fn save(&mut self) {
        if let Err(error) = self.preferences.save() {
            self.error = format!(
                "{} · {error}",
                self.preferences.tr(
                    "Не удалось сохранить настройки",
                    "Could not save preferences"
                )
            );
        }
    }

    fn register(&self) {
        self.hotkeys.configure(if self.preferences.hotkeys_enabled {
            self.preferences.bindings.clone()
        } else {
            Vec::new()
        });
    }

    fn endpoint_page(&mut self, ui: &mut egui::Ui, flow: Flow) {
        let p = self.preferences.clone();
        let slot = usize::from(flow == Flow::Input);
        let (heading, hint) = if flow == Flow::Output {
            (
                p.tr("Устройства вывода", "Playback devices"),
                p.tr(
                    "Выберите, где будет звучать системное аудио",
                    "Choose where Windows plays audio",
                ),
            )
        } else {
            (
                p.tr("Устройства записи", "Recording devices"),
                p.tr(
                    "Выберите микрофон для системной записи",
                    "Choose the default microphone",
                ),
            )
        };
        view::title(ui, heading, hint);
        ui.add_space(12.0);
        let mut devices: Vec<_> = self
            .devices
            .iter()
            .filter(|device| {
                device.flow == flow
                    && match device.state {
                        1 => true,
                        2 => p.disabled,
                        _ => p.disconnected,
                    }
            })
            .cloned()
            .collect();
        devices.sort_by_key(|device| {
            (
                !device.default,
                !device.active(),
                !p.favorites.contains(&device.id),
            )
        });

        if devices.is_empty() {
            ui.label(p.tr("Нет доступных устройств", "No devices available"));
        }
        let mut command = None;
        egui::ScrollArea::vertical().id_salt(slot).show(ui, |ui| {
            for device in &devices {
                let favorite = p.favorites.contains(&device.id);
                let startup = p.startup[slot].as_ref() == Some(&device.id);
                let size = (36.0 * ui.ctx().pixels_per_point())
                    .ceil()
                    .clamp(16.0, 256.0) as u32;
                let texture = device.icon.as_ref().and_then(|location| {
                    self.device_icons
                        .entry((location.clone(), size))
                        .or_insert_with(|| {
                            let rgba = device_icon::raster(location, size)?;
                            let image =
                                egui::ColorImage::from_rgba_unmultiplied([size as usize; 2], &rgba);
                            Some(ui.ctx().load_texture(
                                location,
                                image,
                                egui::TextureOptions::LINEAR,
                            ))
                        })
                        .as_ref()
                        .map(egui::TextureHandle::id)
                });
                let row = ui
                    .push_id(&device.id, |ui| {
                        view::device_row(ui, device, &p, favorite, startup, texture)
                    })
                    .inner;
                if row.clicked() && device.active() && !device.default {
                    command = Some(DeviceCommand::Default(device.id.clone()));
                }
                row.context_menu(|ui| {
                    let applicable = device.active();
                    if ui
                        .add_enabled(
                            applicable && !device.default,
                            egui::Button::new(
                                p.tr("Сделать устройством по умолчанию", "Set as default device"),
                            ),
                        )
                        .clicked()
                    {
                        command = Some(DeviceCommand::Default(device.id.clone()));
                        ui.close_menu();
                    }
                    if ui
                        .add_enabled(
                            applicable && !device.communications,
                            egui::Button::new(
                                p.tr("Использовать для связи", "Set as communications device"),
                            ),
                        )
                        .clicked()
                    {
                        command = Some(DeviceCommand::Communications(device.id.clone()));
                        ui.close_menu();
                    }
                    ui.separator();
                    if ui
                        .selectable_label(
                            startup,
                            p.tr("Выбирать при запуске", "Select on startup"),
                        )
                        .clicked()
                    {
                        command = Some(DeviceCommand::Startup(slot, device.id.clone(), startup));
                        ui.close_menu();
                    }
                    if flow == Flow::Output
                        && ui
                            .selectable_label(favorite, p.tr("В избранном", "Favorite output"))
                            .clicked()
                    {
                        command = Some(DeviceCommand::Favorite(device.id.clone(), favorite));
                        ui.close_menu();
                    }
                    if ui
                        .button(p.tr("Назначить горячую клавишу", "Assign shortcut"))
                        .clicked()
                    {
                        command = Some(DeviceCommand::Shortcut(device.id.clone()));
                        ui.close_menu();
                    }
                });
                ui.add_space(4.0);
            }
        });
        if let Some(command) = command {
            match command {
                DeviceCommand::Default(id) => self.activate(&id, false),
                DeviceCommand::Communications(id) => self.activate(&id, true),
                DeviceCommand::Startup(slot, id, selected) => {
                    self.preferences.startup[slot] = (!selected).then_some(id);
                    self.save();
                }
                DeviceCommand::Favorite(id, selected) => {
                    if selected {
                        self.preferences
                            .favorites
                            .retain(|favorite| favorite != &id);
                    } else {
                        self.preferences.favorites.push(id);
                    }
                    self.save();
                }
                DeviceCommand::Shortcut(id) => {
                    let index = self
                        .preferences
                        .bindings
                        .iter()
                        .position(|binding| binding.device == id);
                    let binding = index
                        .map(|i| self.preferences.bindings[i].clone())
                        .unwrap_or(Binding {
                            device: id,
                            ..Default::default()
                        });
                    self.editing = Some((index, binding));
                }
            }
        }
    }

    fn settings_page(&mut self, ui: &mut egui::Ui) {
        let p = self.preferences.clone();
        view::title(
            ui,
            p.tr("Настройки", "Settings"),
            p.tr(
                "Внешний вид и поведение приложения",
                "Appearance and app behavior",
            ),
        );
        ui.add_space(12.0);
        ui.horizontal(|ui| {
            ui.label(p.tr("Язык", "Language"));
            ui.selectable_value(&mut self.preferences.russian, true, "Русский");
            ui.selectable_value(&mut self.preferences.russian, false, "English");
        });
        ui.horizontal(|ui| {
            ui.label(p.tr("Тема", "Theme"));
            ui.selectable_value(&mut self.preferences.theme, 0, p.tr("Системная", "System"));
            ui.selectable_value(&mut self.preferences.theme, 1, p.tr("Светлая", "Light"));
            ui.selectable_value(&mut self.preferences.theme, 2, p.tr("Тёмная", "Dark"));
        });
        ui.add_space(10.0);
        ui.checkbox(
            &mut self.preferences.close_to_tray,
            p.tr("Закрывать окно в трей", "Close window to tray"),
        );
        if ui
            .checkbox(
                &mut self.preferences.autostart,
                p.tr("Запускать вместе с Windows", "Start with Windows"),
            )
            .changed()
        {
            if let Err(error) = settings::autostart(self.preferences.autostart) {
                self.preferences.autostart = p.autostart;
                self.error = error.to_string();
            }
        }
        ui.checkbox(
            &mut self.preferences.minimized,
            p.tr("Запускать в трее", "Start in tray"),
        );
        ui.checkbox(
            &mut self.preferences.dual,
            p.tr(
                "Также переключать устройство связи",
                "Switch communications role as well",
            ),
        );
        ui.checkbox(
            &mut self.preferences.disabled,
            p.tr("Показывать отключённые устройства", "Show disabled devices"),
        );
        ui.checkbox(
            &mut self.preferences.disconnected,
            p.tr(
                "Показывать отсоединённые устройства",
                "Show disconnected devices",
            ),
        );
        ui.checkbox(
            &mut self.preferences.auto_update,
            p.tr(
                "Автоматически проверять обновления",
                "Automatically check for updates",
            ),
        );
        if self.preferences.russian != p.russian {
            let p = &self.preferences;
            self.tray_labels[0].set_text(p.tr("Открыть", "Open"));
            self.tray_labels[1].set_text(p.tr("Следующий выход", "Next output"));
            self.tray_labels[2].set_text(p.tr("Выход", "Quit"));
        }
        if self.preferences != p {
            self.save();
        }
    }

    fn hotkeys_page(&mut self, ui: &mut egui::Ui) {
        let p = self.preferences.clone();
        view::title(
            ui,
            p.tr("Горячие клавиши", "Keyboard shortcuts"),
            p.tr(
                "Переключайте устройства из любого окна",
                "Switch devices from any window",
            ),
        );
        ui.add_space(12.0);
        if ui
            .checkbox(
                &mut self.preferences.hotkeys_enabled,
                p.tr("Глобальные сочетания", "Global shortcuts"),
            )
            .changed()
        {
            self.save();
            self.register();
        }
        if ui.button(p.tr("Добавить", "Add shortcut")).clicked() {
            self.editing = Some((None, Binding::default()));
        }
        egui::ScrollArea::vertical().show(ui, |ui| {
            for (index, binding) in p.bindings.iter().enumerate() {
                ui.horizontal_wrapped(|ui| {
                    let name = self
                        .devices
                        .iter()
                        .find(|d| d.id == binding.device)
                        .map(|d| d.name.as_str())
                        .unwrap_or(p.tr("Недоступное устройство", "Unavailable device"));
                    ui.label(format!("{name}  ·  {}", binding.label()));
                    if ui.button(p.tr("Изменить", "Edit")).clicked() {
                        self.editing = Some((Some(index), binding.clone()));
                    }
                    if ui.button(p.tr("Удалить", "Remove")).clicked() {
                        self.preferences.bindings.remove(index);
                        self.editing = None;
                        self.save();
                        self.register();
                    }
                });
            }
        });
    }

    fn edit_shortcut(&mut self, ctx: &egui::Context) {
        let Some((index, mut binding)) = self.editing.take() else {
            return;
        };
        let p = self.preferences.clone();
        let mut open = true;
        let mut saved = false;
        if self.capturing {
            let press = ctx.input(|input| {
                input.events.iter().find_map(|event| {
                    let egui::Event::Key {
                        key,
                        physical_key,
                        modifiers,
                        pressed: true,
                        repeat: false,
                        ..
                    } = event
                    else {
                        return None;
                    };
                    Some((physical_key.unwrap_or(*key), *modifiers))
                })
            });
            if let Some((key, modifiers)) = press {
                if key == egui::Key::Escape {
                    self.capturing = false;
                    ctx.input_mut(|input| input.consume_key(modifiers, egui::Key::Escape));
                } else if let Some(key) = Binding::key_code(key.name()) {
                    use windows::Win32::UI::Input::KeyboardAndMouse::{
                        GetKeyState, VK_LWIN, VK_RWIN,
                    };
                    let win = unsafe {
                        GetKeyState(VK_LWIN.0.into()) < 0 || GetKeyState(VK_RWIN.0.into()) < 0
                    };
                    if modifiers.ctrl || modifiers.alt || modifiers.shift || win {
                        binding.key = key;
                        binding.ctrl = modifiers.ctrl;
                        binding.alt = modifiers.alt;
                        binding.shift = modifiers.shift;
                        binding.win = win;
                        self.capturing = false;
                    }
                }
                if !self.capturing {
                    self.register();
                }
            }
        }
        let title = p.tr("Горячая клавиша", "Keyboard shortcut");
        let dialog = egui::Modal::new(egui::Id::new("shortcut-editor")).show(ctx, |ui| {
            ui.set_width(350.0);
            ui.heading(title);
            ui.add_space(10.0);
            ui.label(RichText::new(p.tr("Устройство", "Device")).strong());
            let name = self
                .devices
                .iter()
                .find(|d| d.id == binding.device)
                .map(|d| d.name.as_str())
                .unwrap_or(p.tr("Выберите устройство", "Choose a device"));
            egui::ComboBox::from_id_salt("shortcut-device")
                .width(ui.available_width())
                .selected_text(name)
                .show_ui(ui, |ui| {
                    for (flow, label) in [
                        (Flow::Output, p.tr("Вывод", "Playback")),
                        (Flow::Input, p.tr("Запись", "Recording")),
                    ] {
                        ui.label(RichText::new(label).strong());
                        for d in self.devices.iter().filter(|d| d.active() && d.flow == flow) {
                            ui.selectable_value(&mut binding.device, d.id.clone(), &d.name);
                        }
                    }
                });
            ui.add_space(12.0);
            let colors = view::Palette::from_ui(ui);
            egui::Frame::new()
                .fill(colors.selected)
                .corner_radius(8.0)
                .inner_margin(egui::Margin::same(12))
                .show(ui, |ui| {
                    ui.set_width(ui.available_width());
                    if self.capturing {
                        ui.label(
                            RichText::new(p.tr("Нажмите новое сочетание", "Press a new shortcut"))
                                .strong()
                                .color(colors.accent),
                        );
                        ui.label(p.tr(
                            "Ctrl, Alt, Shift или Win + буква, цифра или F-клавиша",
                            "Ctrl, Alt, Shift or Win + letter, number or function key",
                        ));
                        ui.small(p.tr("Esc · отменить ввод", "Esc · cancel capture"));
                    } else {
                        if binding.key != 0 {
                            ui.horizontal_wrapped(|ui| {
                                for key in binding.label().split('+') {
                                    egui::Frame::new()
                                        .fill(colors.panel)
                                        .corner_radius(5.0)
                                        .inner_margin(egui::Margin::symmetric(8, 4))
                                        .show(ui, |ui| {
                                            ui.label(
                                                RichText::new(key).strong().color(colors.text),
                                            );
                                        });
                                }
                            });
                        }
                        ui.add_space(6.0);
                        if ui
                            .button(p.tr("Записать сочетание", "Record shortcut"))
                            .clicked()
                        {
                            self.capturing = true;
                            self.hotkeys.configure(Vec::new());
                        }
                    }
                });
            let duplicate = p.bindings.iter().enumerate().any(|(i, other)| {
                Some(i) != index
                    && other.key == binding.key
                    && other.modifiers() == binding.modifiers()
            });
            if duplicate {
                ui.colored_label(
                    ui.visuals().error_fg_color,
                    p.tr("Сочетание уже назначено", "Shortcut already assigned"),
                );
            }
            ui.add_space(8.0);
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                saved = ui
                    .add_enabled(
                        !self.capturing
                            && !duplicate
                            && !binding.device.is_empty()
                            && binding.key != 0
                            && binding.modifiers() != 0,
                        egui::Button::new(p.tr("Сохранить", "Save")),
                    )
                    .clicked();
                if ui.button(p.tr("Отмена", "Cancel")).clicked() {
                    open = false;
                }
            });
        });
        open &= !dialog.should_close();
        if saved {
            if let Some(index) = index {
                self.preferences.bindings[index] = binding;
            } else {
                self.preferences.bindings.push(binding);
            }
            self.save();
            self.register();
        } else if open {
            self.editing = Some((index, binding));
        } else if std::mem::take(&mut self.capturing) {
            self.register();
        }
    }

    fn about(&mut self, ui: &mut egui::Ui) {
        let p = self.preferences.clone();
        ui.label(
            RichText::new(format!("{TITLE} {}", env!("APP_VERSION")))
                .size(24.0)
                .strong(),
        );
        ui.label(format!("{} · nr084", p.tr("Разработчик", "Developer")));
        ui.label(format!(
            "{} · {}",
            p.tr("Год сборки", "Build year"),
            env!("BUILD_YEAR")
        ));
        ui.monospace(env!("BUILD_RUSTC"));
        ui.label("eframe 0.31.1 · tray-icon 0.20.1 · windows 0.58.0");
        ui.label("serde 1.0.219 · serde_json 1.0.140 · ureq 3.0.11 · sha2 0.10.9");
        ui.hyperlink_to("GitHub", "https://github.com/nr084/audio-switcher-ng");
        ui.separator();
        if ui
            .add_enabled(
                self.updates.can_check(&p),
                egui::Button::new(p.tr("Проверить обновления", "Check for updates")),
            )
            .clicked()
        {
            self.updates.check(&mut self.preferences);
        }
        if let Some(message) = self.updates.message(&p) {
            ui.label(message);
        }
        if let Some(version) = self.updates.available() {
            if ui
                .button(format!("{} {version}", p.tr("Установить", "Install")))
                .clicked()
            {
                self.updates.install();
            }
        }
    }
}

impl eframe::App for App {
    fn update(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        ctx.request_repaint_after(Duration::from_millis(150));
        if ctx.input(|i| i.viewport().close_requested())
            && !self.quitting
            && self.preferences.close_to_tray
            && self.tray.is_some()
        {
            ctx.send_viewport_cmd(egui::ViewportCommand::CancelClose);
            ctx.send_viewport_cmd(egui::ViewportCommand::Visible(false));
        }
        if Instant::now() >= self.next_refresh {
            self.refresh();
        }
        while let Ok(event) = TrayIconEvent::receiver().try_recv() {
            if matches!(
                event,
                TrayIconEvent::Click {
                    button: MouseButton::Left,
                    button_state: MouseButtonState::Up,
                    ..
                }
            ) {
                self.cycle();
            }
        }
        while let Ok(event) = tray_icon::menu::MenuEvent::receiver().try_recv() {
            if event.id == self.menu_open {
                Self::open(ctx);
            } else if event.id == self.menu_next {
                self.cycle();
            } else if event.id == self.menu_exit {
                self.quitting = true;
            }
        }
        while let Ok(event) = self.hotkeys.events.try_recv() {
            match event {
                Ok(id) if self.devices.iter().any(|d| d.id == id && d.active()) => {
                    self.activate(&id, false)
                }
                Ok(_) => {
                    self.error = self
                        .preferences
                        .tr("Устройство недоступно", "Device unavailable")
                        .into()
                }
                Err(error) => self.error = error,
            }
        }
        if self.preferences.auto_update && self.updates.can_check(&self.preferences) {
            self.updates.check(&mut self.preferences);
        }
        if self.updates.poll() {
            self.quitting = true;
        }
        if self.quitting {
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
        }
        ctx.set_theme(match self.preferences.theme {
            1 => egui::ThemePreference::Light,
            2 => egui::ThemePreference::Dark,
            _ => egui::ThemePreference::System,
        });
        let p = self.preferences.clone();
        let surface = if ctx.style().visuals.dark_mode {
            Color32::from_rgb(20, 25, 36)
        } else {
            Color32::from_rgb(245, 248, 253)
        };
        if matches!(self.tab, Tab::Output | Tab::Input) {
            egui::TopBottomPanel::bottom("device-footer")
                .frame(
                    egui::Frame::new()
                        .fill(surface)
                        .inner_margin(egui::Margin::symmetric(16, 9)),
                )
                .show(ctx, |ui| {
                    if ui
                        .link(p.tr("Настройки звука Windows", "Windows sound settings"))
                        .clicked()
                    {
                        if let Err(error) = std::process::Command::new("control.exe")
                            .arg("mmsys.cpl")
                            .spawn()
                        {
                            self.error = error.to_string();
                        }
                    }
                });
        }
        egui::CentralPanel::default()
            .frame(
                egui::Frame::new()
                    .fill(surface)
                    .inner_margin(egui::Margin::symmetric(16, 14)),
            )
            .show(ctx, |ui| {
                let colors = view::Palette::from_ui(ui);
                ui.horizontal_wrapped(|ui| {
                    for (tab, label) in [
                        (Tab::Output, p.tr("Вывод", "Playback")),
                        (Tab::Input, p.tr("Запись", "Recording")),
                        (Tab::Settings, p.tr("Настройки", "Settings")),
                        (Tab::Hotkeys, p.tr("Клавиши", "Hotkeys")),
                        (Tab::About, p.tr("О программе", "About")),
                    ] {
                        let active = self.tab == tab;
                        let label = RichText::new(label).size(13.0).strong().color(if active {
                            colors.accent
                        } else {
                            colors.muted
                        });
                        if ui
                            .add(
                                egui::Button::new(label)
                                    .fill(if active {
                                        colors.selected
                                    } else {
                                        colors.panel
                                    })
                                    .min_size(egui::vec2(0.0, 30.0))
                                    .corner_radius(7.0),
                            )
                            .clicked()
                        {
                            self.tab = tab;
                        }
                    }
                    if self.updates.available().is_some()
                        && self.tab != Tab::About
                        && ui.button(p.tr("Обновление", "Update")).clicked()
                    {
                        self.tab = Tab::About;
                    }
                });
                ui.add_space(13.0);
                if !self.error.is_empty() {
                    ui.horizontal_wrapped(|ui| {
                        ui.colored_label(ui.visuals().error_fg_color, &self.error);
                        if ui.small_button("×").clicked() {
                            self.error.clear();
                        }
                    });
                }
                match self.tab {
                    Tab::Output => self.endpoint_page(ui, Flow::Output),
                    Tab::Input => self.endpoint_page(ui, Flow::Input),
                    Tab::Settings => self.settings_page(ui),
                    Tab::Hotkeys => self.hotkeys_page(ui),
                    Tab::About => self.about(ui),
                }
            });
        self.edit_shortcut(ctx);
    }
}
