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
- **Звезда рядом с выходом** добавляет его в избранное. Повторный клик по жёлтой звезде удаляет его из списка.
- Правый клик по устройству в окне открывает настройки связи, выбора при запуске, избранного и горячих клавиш. Значок устройства можно изменить в его свойствах в классической панели «Звук» Windows.
- В интерфейсе доступны два языка, светлая, тёмная и системная темы и поддержка HiDPI.
- Автоматическая проверка обновлений выполняется не чаще одного раза за 24 часа. Ручная проверка доступна из трея и во вкладке «О программе». Перед тихим обновлением проверяются размер и SHA-256 установщика.

## Обратная связь

[Сообщить об ошибке](https://github.com/nr084/audio-switcher-ng/issues/new) · [Предложить изменение](https://github.com/nr084/audio-switcher-ng/pulls). В отчёте об ошибке укажите версию программы, сборку Windows, архитектуру и шаги для воспроизведения.


## English

Audio-Switcher-ng is a native Windows 10 and 11 utility for switching playback and recording devices from the tray. Left-click to cycle through active outputs or favorites, double-click to open the window, or right-click to pick a device. Global shortcuts, system device icons, dark mode and HiDPI are supported.

[Downloads and screenshots](https://nr084.github.io/audio-switcher-ng/) · [Issues](https://github.com/nr084/audio-switcher-ng/issues) · [MIT license](LICENSE)

Maintained by nr084.
