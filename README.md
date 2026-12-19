# Audio-Switcher-ng

Утилита nr084 для Windows 10 и 11 на C17 и Win32. Установщики выпускаются для x86, x64 и ARM64.

- Один клик в трее переключает активные выходы. Если среди них есть избранные, переключение идёт по ним. Двойной клик открывает окно и запрашивает фокус.
- Правый клик в трее открывает список выходов и микрофонов с отметками устройств по умолчанию. Там же доступны «Переключить», «Открыть» и «Выход».
- Значки устройств берутся из панели «Звук» Windows. Чтобы изменить значок в списке и трее, откройте свойства устройства и нажмите «Сменить значок».
- На вкладке устройства правый клик открывает настройки связи, выбора при запуске, избранного и горячих клавиш. На вкладке «Клавиши» сочетание записывается непосредственно с клавиатуры.
- Интерфейс поддерживает русский и английский языки, системную, светлую и тёмную темы, а также DPI монитора. Из версии 1.0 импортируются настройки, избранное и горячие клавиши.
- Автоматическая проверка обновлений выполняется не чаще одного раза за 24 часа. Ручная проверка не ограничена интервалом. Перед запуском нового установщика проверяются размер и SHA-256 из метаданных релиза GitHub.

## Установка

Для всех пользователей установщик по умолчанию выбирает Program Files. При выборе установки только для текущего пользователя программа устанавливается в `%LOCALAPPDATA%\Programs\Audio-Switcher-ng`.

## Сборка

Скрипт копирует из Visual Studio Build Tools и Windows SDK необходимые компоненты в `.tools`. Распакуйте UPX в `.tools/upx`, Inno Setup в `.tools/inno`.

```powershell
.\scripts\Initialize-Msvc.ps1
.\scripts\Build.ps1
```

Установщики записываются в `dist/<версия>`. Параметр `-Architecture x64` собирает одну архитектуру. Параметр `-Verify` проверяет, что окно отвечает, пока поток обработки звука искусственно задержан.

## Страница и релизы

Исходник GitHub Pages находится в `docs`. Для обновлений нужен стабильный релиз вида `v1.1`, файлы `Audio-Switcher-ng-setup-x86.exe`, `Audio-Switcher-ng-setup-x64.exe`, `Audio-Switcher-ng-setup-arm64.exe` и SHA-256 в метаданных GitHub Releases. Правила репозитория описаны в `PROJECT-RULES.txt`.

## English

Audio-Switcher-ng is a native Windows 10 and 11 utility written in C. Left-click the tray icon to switch active outputs or favorites. Double-click to open the window. Right-click for playback and recording devices. The app supports global shortcuts, system icons and HiDPI. Installers are available for x86, x64 and ARM64. Automatic update checks run at most once per 24 hours. Manual checks are available from About.

Developer · nr084
