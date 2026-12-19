# Audio-Switcher-ng

Переключайте динамики, наушники и микрофоны из трея Windows. Открытая утилита на C17 и Win32 для Windows 10 и 11.

[Сайт проекта и скриншоты](https://nr084.github.io/audio-switcher-ng/) · [Последний релиз](https://github.com/nr084/audio-switcher-ng/releases/latest) · [MIT](LICENSE) · [English](#english)

[![Вкладка вывода Audio-Switcher-ng в тёмной теме](docs/screenshots/playback.png)](https://nr084.github.io/audio-switcher-ng/#screens-title)

## Скачать

| Windows | Установщик |
| --- | --- |
| 64-разрядная, Intel / AMD | [x64](https://github.com/nr084/audio-switcher-ng/releases/latest/download/Audio-Switcher-ng-setup-x64.exe) |
| 32-разрядная | [x86](https://github.com/nr084/audio-switcher-ng/releases/latest/download/Audio-Switcher-ng-setup-x86.exe) |
| Windows на Arm | [ARM64](https://github.com/nr084/audio-switcher-ng/releases/latest/download/Audio-Switcher-ng-setup-arm64.exe) |

Для всех пользователей установщик выбирает Program Files. При установке только для текущего пользователя путь по умолчанию — `%LOCALAPPDATA%\Programs\Audio-Switcher-ng`.

## Управление

- **Один клик по трею** переключает активные выходы. При наличии доступных избранных выходов переключение идёт по ним.
- **Двойной клик** открывает окно. **Правый клик** показывает выходы и микрофоны с отметками устройств по умолчанию.
- Правый клик по устройству в окне открывает настройки связи, выбора при запуске, избранного и горячих клавиш. Значок устройства можно изменить в его свойствах в классической панели «Звук» Windows.
- В интерфейсе доступны два языка, светлая, тёмная и системная темы и поддержка HiDPI.
- Автоматическая проверка обновлений выполняется не чаще одного раза за 24 часа. Ручная проверка доступна во вкладке «О программе». Перед запуском нового установщика проверяются размер и SHA-256.

## Сборка и участие

Понадобятся Visual Studio Build Tools с MSVC и Windows SDK, UPX в `.tools/upx` и Inno Setup в `.tools/inno`. Команды выполняются в PowerShell 7 из корня проекта.

```powershell
.\scripts\Initialize-Msvc.ps1
.\scripts\Build.ps1 -Verify
.\scripts\Build.ps1 -Architecture x64
```

Без `-Architecture` собираются все три установщика в `dist/<версия>`. В режиме `-Verify` проверяется отзывчивость окна при задержке аудиопотока.

[Сообщить об ошибке](https://github.com/nr084/audio-switcher-ng/issues/new) · [Предложить изменение](https://github.com/nr084/audio-switcher-ng/pulls). В отчёте об ошибке укажите версию программы, сборку Windows, архитектуру и шаги для воспроизведения.

## Публикация релиза

1. Обновите версию в `native/app.h`.
2. Выполните `.\scripts\Build.ps1 -Screenshots`. Команда обновит PNG в `docs/screenshots` и версию на сайте. Скриншоты создаются отрисовщиком приложения с демонстрационными устройствами.
3. Проверьте README, галерею и описание изменений. Выполните `.\scripts\Build.ps1 -Verify` и `.\scripts\Build.ps1`. Сборка установщиков требует скриншоты и метаданные текущей версии.
4. Опубликуйте исходники, сайт из `main:/docs` и стабильный релиз `v<версия>` с тремя установщиками. Проверьте доступность файлов и SHA-256 в метаданных GitHub Releases. Правила публикации описаны в [PROJECT-RULES.txt](PROJECT-RULES.txt).

## English

Audio-Switcher-ng is a native Windows 10 and 11 utility for switching playback and recording devices from the tray. Left-click to cycle through active outputs or favorites, double-click to open the window, or right-click to pick a device. Global shortcuts, system device icons, dark mode and HiDPI are supported.

[Downloads and screenshots](https://nr084.github.io/audio-switcher-ng/) · [Issues](https://github.com/nr084/audio-switcher-ng/issues) · [MIT license](LICENSE)

Maintained by nr084.
