# Wireless Battery Pro

**[English](README.md) · [Русский](README.ru.md) · [中文](README.zh-CN.md)**

Уровень заряда вашей беспроводной мыши, гарнитуры, клавиатуры, геймпада, наушников и телефона — прямо на панели задач Windows, с современным всплывающим окном (Flyout) в стиле Windows 11, аналитикой расхода/зарядки и полным отсутствием фоновых служб или телеметрии.

![Wireless Battery Pro на панели задач](docs/screenshot.png)

> **Хотите просто пользоваться?** Скачайте **[WirelessBattery-Setup](https://github.com/artemka121212/WirelessBatteryPro/releases/latest)** (или portable-архив) из последнего релиза и запустите. Права администратора, дополнительные рантаймы и фирменный софт производителей не требуются.

---

## Возможности

- **Минимальный вес и нативность**: чистый C++ / Win32 (`WirelessBattery.exe`), без .NET/Electron, без фоновых служб Windows и без сетевой телеметрии.
- **Без громоздкого софта вендоров**: общается с устройствами напрямую через HID, Bluetooth, BLE, RFCOMM и системные API Windows. G HUB, Synapse, iCUE, GG и NGenuity можно закрыть.
- **Виджет на панели задач + микро-индикаторы**: отображает иконки устройств и `%` рядом с системным треем, поддерживает цветную 2-пиксельную полоску заряда под каждым устройством (зелёный / янтарный / красный / голубой при зарядке), светлую и тёмную тему Windows, DPI-масштабирование и подложку для прозрачных тем панели задач (например, Windhawk Taskbar Styler).
- **Режим иконок в трее**: автоматический (на вертикальной панели задач) или ручной режим отдельных иконок в трее с чётким отображением процента и полоски заряда.
- **Интерактивный Flyout (левый клик)**:
  - карточки устройств с живым таймером актуальности (*Обновлено только что / X с назад*), напряжением в мВ (если поддерживается), прогресс-баром и графиком истории (спарклайн с заливкой);
  - **правый клик по любой карточке** открывает меню быстрых действий: переименовать устройство, скрыть, скопировать полную телеметрию в буфер обмена или добавить `VID:PID` в `IgnoreDevices`;
  - клавиша `F5` принудительно обновляет данные, `Esc` закрывает панель.
- **Умная аналитика заряда**: локальная история (`data/battery_history.tsv` рядом с exe) с линейной регрессией (OLS), отсечением начального плато 100%, фильтрацией кратковременного шума, расчётом скорости разряда/зарядки (`%/ч`) и оценкой оставшегося времени.
- **Переименование устройств**: задайте удобное имя любому устройству из меню трея или меню карточки (`HKCU\Software\WirelessBattery\DeviceNames`).
- **Гибкие уведомления**: настраиваемый порог низкого заряда (`10%`, `15%`, `20%`, `25%`), критическое предупреждение на `10%` и опциональное уведомление о **полном заряде 100%** (`FullChargeNotify`).
- **Настраиваемый интервал опроса и Bluetooth HID**: выбор интервала (`15 сек`, `30 сек`, `60 сек`, `2 мин`, `5 мин`), подстановка реальных имён Bluetooth из Windows для Bluetooth HID устройств и сохранение последнего значения для спящей периферии.
- **CLI для автоматизации**: `--list`, `--json` (включая `drainPerHour` и `estMinutesLeft`), `--dump` (диагностика HID-коллекций) и `--quit`.

---

## Поддерживаемые устройства

| Бренд / категория | Поддерживаемое оборудование и протоколы |
|---|---|
| **Logitech** | Мыши и клавиатуры Unifying, Bolt, Lightspeed (включая PRO X3 SUPERSTRIKE `046D:C54F`) и Nano по USB или BT (HID++ 1.0/2.0); гарнитуры G533, G535, G633/G635/G733/G933/G935, G PRO/PRO X, G435 (`046D:0ADF`) |
| **Razer** | Беспроводные мыши, клавиатуры и донглы; гарнитуры BlackShark V2 HyperSpeed / V2 Pro (2023) / V3 / V3 Pro / V3 X; Barracuda X (2022) (`1532:0550`) |
| **SteelSeries** | Arctis 1/7/7+/9/Pro/Pro Wireless, Arctis Nova 3P/5/7/7X/7P/Pro Wireless (`1038:225D`), GameBuds; мыши Aerox 3/5/9 Wireless, Prime Wireless, Rival 3 Wireless Gen 2, Rival 650, Rival Pro |
| **Corsair** | Void / Void Pro / Void Elite / HS70 / HS80; устройства Bragi (Virtuoso, Void V2, HS80 MAX, мыши и клавиатуры Slipstream, включая `1B1C:2B00` и `1B1C:1BDC`) |
| **HyperX** | Cloud II Wireless, Cloud II Core, Cloud III Wireless, Cloud III S Wireless, Cloud Alpha / Alpha 2 Wireless, Cloud Flight / Flight S, Cloud Stinger Core Wireless |
| **ASUS ROG** | Клавиатуры Strix Scope II 96 (RX), Azoth, Falchion; мыши Keris, Harpe, Gladius, Chakram, Spatha, Pugio, Strix Impact; гарнитура ROG Pelta; Omni Receiver |
| **Glorious / Hitscan / G-Wolves** | Glorious Model O / O- / D / D- / O 2 / D 2 PRO; Hitscan Hyperlight X / N; G-Wolves Fenrir / HTX / HTS / HSK / HTR / Lycan / WARG / VUK |
| **Kysona / Pulsar / ATK / VXE / MCHOSE / LAMZU** | Kysona, Pulsar (вкл. X2 V3 / X2 V3 eS), ATK / VXE (Dragonfly R1, F1, NK NANO `373B:1216`, N9 Pro/Ultra), LAMZU (Maya/Thorn/Atlantis/Inca/Paro), MCHOSE (L7/M7/A7/K7/G3 V2 и клавиатуры M HUB) |
| **Keychron / Endgame / WLMouse / VAXEE / ZOWIE** | Мыши Keychron (2.4G / 4K / 8K / Nape Pro) и клавиатуры BT/USB-C; Endgame Gear OP1w 4k / XM2w 4k; WLMouse Beast X / YING / Sword X; VAXEE 4K / NP-01S V2; ZOWIE EC-CW / DW / U2 |
| **Redragon / Rapoo / Delux / Ajazz / Attack Shark / др.** | Redragon (Compx и Areson `25A7`), Rapoo VT (Nordic 54L и legacy `BB`), Motospeed / Delux / Ajazz / Attack Shark (Rongyuan и Xenta), Incott, Wraith W1, Ninjutso Sora V2, Sprime PM1, DAREU EM901X, Cooler Master MM712/MM731, Fantech Helios Go XD5, Royal Kludge MG6 Pro, клавиатуры AULA и SONiX 2.4G |
| **Аудио и TWS-наушники** | Apple AirPods / Beats (BLE proximity pairing), Samsung Galaxy Buds (RFCOMM SPP), Sony INZONE H5 / H9 II / Buds, Jabra Link 380/390, JBL Quantum 520–950, Fractal Design Scape, MOONDROP GM01 Pro, а также все гарнитуры из встроенного [HeadsetControl](https://github.com/Sapd/HeadsetControl) |
| **Геймпады и смартфоны** | PlayStation DualShock 4 / DualSense / DualSense Edge, Steam Controller, Xbox контроллеры (WinRT WGI % + XInput fallback), GameSir (Nova / G7 Pro / Cyclone 2), Flydigi Vader 5 Pro, Android-смартфоны через Microsoft «Связь с телефоном» |
| **Универсальные механизмы** | Любые Bluetooth / BLE устройства, отдающие заряд в параметрах Windows, и стандартные HID-устройства с Battery Strength (`0x06/0x20`, `0x85/0x65`) |

---

## Установка

### Вариант 1 — Готовый релиз (рекомендуется)
1. Скачайте **`WirelessBattery-Setup-<version>.exe`** или **`WirelessBattery-<version>-portable.zip`** из [последнего релиза](https://github.com/artemka121212/WirelessBatteryPro/releases/latest).
2. Запустите установщик (устанавливается для текущего пользователя без прав администратора) или распакуйте portable-архив и запустите `WirelessBattery.exe`.

### Вариант 2 — Скрипты PowerShell (установка / удаление)
Если вы собрали проект локально или распаковали portable-папку:

```powershell
# Инициализировать настройки по умолчанию в HKCU, включить автозапуск и запустить
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-WirelessBatteryPro.ps1

# Остановить процесс, убрать автозапуск и очистить настройки из реестра
powershell -NoProfile -ExecutionPolicy Bypass -File .\Uninstall-WirelessBatteryPro.ps1
```

### Примечания
- **SmartScreen**: неподписанный `.exe` может вызвать окно SmartScreen (*Подробнее → Выполнить в любом случае*) — либо соберите программу самостоятельно из исходников.
- **Исключение проблемных устройств**: добавьте `VID:PID` через запятую в `HKCU\Software\WirelessBattery\IgnoreDevices` (или нажмите ПКМ по карточке → *Игнорировать устройство*). Графические планшеты пропускаются автоматически.
- **Режим иконок в трее на Windows 11**: закрепите нужные иконки в *Параметры → Персонализация → Панель задач → Другие значки области уведомлений*.

---

## Командная строка

```text
WirelessBattery.exe --list   # вывести найденные устройства и их заряд и выйти
WirelessBattery.exe --json   # вывести JSON-массив с %, мВ и аналитикой расхода/зарядки
WirelessBattery.exe --dump   # вывести все HID-коллекции (для добавления новых устройств)
WirelessBattery.exe --quit   # корректно завершить запущенный экземпляр
```

---

## Сборка из исходников

### Вариант A — MSVC (Visual Studio 2022 / Build Tools + Windows 10/11 SDK)
Внешние зависимости не требуются:

```bat
build-msvc.bat        & rem сборка WirelessBattery.exe
build-msvc.bat test   & rem сборка и запуск всех 10 наборов модульных тестов
```

### Вариант B — MinGW-w64 / MSYS2
Установите `mingw-w64-x86_64-gcc` и `make`, затем выполните:

```bat
make          & rem или build.bat
make test
```

> `WirelessBattery.exe` работает и без `headsetcontrol.exe`. Наличие `headsetcontrol.exe` рядом (или в `PATH`) расширяет список поддерживаемых гарнитур.

---

## Linux (экспериментально)

Поддерживается сборка под Linux (`hidraw` + `GTK4 StatusNotifierItem`) в `linux/` и `src/linux/`:

```sh
./build-linux.sh
./build-linux.sh test
./wireless-battery --list
```

Для доступа к HID без root используйте правило `linux/99-wireless-battery.rules`.

---

## Приватность и безопасность

- **100% локальная работа**: никаких сетевых запросов, отправок телеметрии или фоновых служб.
- **Только чтение (Read-Only)**: драйверы запрашивают исключительно статус батареи и никогда не меняют DPI, подсветку, макросы или прошивку устройств.
- **Хранение в профиле пользователя**: настройки лежат в `HKCU\Software\WirelessBattery`, а история для графиков — локально в `data\battery_history.tsv` (исключено из Git).

---

## Благодарности и лицензия

Основано на [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) и [HeadsetControl](https://github.com/Sapd/HeadsetControl), с использованием протоколов из OpenRazer, Solaar, `hid-kysona`, `hid-playstation`, SDL, G-Helper, GalaxyBudsClient и сообщества открытого ПО.

Лицензия: **[GNU General Public License v3.0 or later](LICENSE)**.
