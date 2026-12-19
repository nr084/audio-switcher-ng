# Audio-Switcher-ng

Утилита nr084 для переключения системного звука в Windows 10 и 11. В качестве архитектур поставки используются x86, x64 и ARM64.

- Одинарный клик по значку в трее выбирает следующий активный выход. Если отмечены доступные избранные выходы, переключение идёт по ним. Значок и подсказка показывают текущий выход.
- На вкладках «Вывод» и «Запись» клик по строке сразу меняет системное устройство. Правый клик открывает меню устройства связи, выбора при запуске и горячих клавиш. На вкладке вывода через это меню можно добавить устройство в избранное.
- Список и трей используют значок, заданный в классической панели «Звук» Windows. Откройте свойства устройства и нажмите «Сменить значок», чтобы выбрать другой.
- В настройках доступны русский и английский языки, системная, светлая и тёмная темы, автозапуск, старт в трее и фильтры списка устройств. Интерфейс учитывает масштаб Windows.
- На вкладке «Клавиши» выберите устройство, нажмите «Записать сочетание» и введите его с клавиатуры. Windows может зарезервировать отдельные сочетания.
- Приложение проверяет GitHub Releases не чаще одного раза за 24 часа, включая ручную проверку. При наличии новой версии во вкладке «О программе» можно скачать и запустить установщик. Перед запуском проверяются размер и SHA-256 из метаданных GitHub.

## Сборка

Поместите Rustup в `.tools/cargo/bin`, установите Rust с переменными `RUSTUP_HOME=.tools/rustup` и `CARGO_HOME=.tools/cargo`. Поместите UPX в `.tools/upx`, Inno Setup в `.tools/inno`. Установленные компоненты Visual Studio Build Tools и Windows SDK служат источником для локальной копии.

```powershell
.\scripts\Initialize-Msvc.ps1
.\scripts\Build.ps1
```

Сборка обновляет канал stable и создаёт в `dist/<версия>` переносимый EXE и установщик для каждой архитектуры. Параметр `-Architecture x64` собирает одну архитектуру.

## Страница и релиз

Исходник GitHub Pages находится в `docs`. Для обновлений понадобится публичный стабильный релиз с тегом вида `v1.0` и файлами `Audio-Switcher-ng-setup-x86.exe`, `Audio-Switcher-ng-setup-x64.exe` и `Audio-Switcher-ng-setup-arm64.exe`. GitHub должен вернуть SHA-256 для каждого файла. Сборка не публикует код, страницу или релизы.

## English

Audio-Switcher-ng switches system playback and recording devices on Windows 10 and 11. Left-click the tray icon to cycle through active outputs or active favorites. Use the main window to set communications and startup devices, enable global shortcuts, and select the language or theme. Updates are checked at most once per 24 hours. An available update can be installed from the About tab.

Developer · nr084
