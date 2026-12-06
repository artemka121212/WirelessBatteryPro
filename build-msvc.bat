@echo off
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "VS_PATH="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VS_PATH=%%i"
)
if not defined VS_PATH if exist "C:\Program Files\Microsoft Visual Studio\18\Community" set "VS_PATH=C:\Program Files\Microsoft Visual Studio\18\Community"
if not defined VS_PATH (
    echo ERROR: Visual Studio installation not found.
    exit /b 1
)

call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build

set "COMMON_FLAGS=/nologo /std:c++17 /EHsc /O2 /MT /utf-8 /W3 /wd4244 /wd4267 /wd4996 /DNOMINMAX /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00"

if /i "%~1"=="test" goto :run_tests

rc.exe /nologo /I res /fo build\app.res res\app.rc || exit /b 1

cl.exe %COMMON_FLAGS% /Fo:build\ /Fe:WirelessBattery.exe ^
    src\*.cpp src\drivers\*.cpp build\app.res ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:NO /OPT:REF /OPT:ICF ^
    hid.lib setupapi.lib cfgmgr32.lib ole32.lib oleaut32.lib comctl32.lib gdi32.lib dwmapi.lib shell32.lib runtimeobject.lib ws2_32.lib user32.lib advapi32.lib || exit /b 1

echo Built WirelessBattery.exe
exit /b 0

:run_tests
echo Running unit tests...
cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\steelseries_mouse_test.exe tests\steelseries_mouse_test.cpp src\drivers\steelseries.cpp /link /SUBSYSTEM:CONSOLE user32.lib advapi32.lib || exit /b 1
build\steelseries_mouse_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\rapoo_protocol_test.exe tests\rapoo_protocol_test.cpp /link /SUBSYSTEM:CONSOLE || exit /b 1
build\rapoo_protocol_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\rapoo_driver_test.exe tests\rapoo_driver_test.cpp src\drivers\rapoo.cpp /link /SUBSYSTEM:CONSOLE user32.lib advapi32.lib || exit /b 1
build\rapoo_driver_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\ninjutso_driver_test.exe tests\ninjutso_driver_test.cpp src\drivers\ninjutso.cpp /link /SUBSYSTEM:CONSOLE user32.lib advapi32.lib || exit /b 1
build\ninjutso_driver_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\vaxee_driver_test.exe tests\vaxee_driver_test.cpp src\drivers\vaxee.cpp /link /SUBSYSTEM:CONSOLE user32.lib advapi32.lib || exit /b 1
build\vaxee_driver_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\keychron_driver_test.exe tests\keychron_driver_test.cpp src\drivers\keychron.cpp /link /SUBSYSTEM:CONSOLE user32.lib advapi32.lib || exit /b 1
build\keychron_driver_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\galaxy_buds_protocol_test.exe tests\galaxy_buds_protocol_test.cpp /link /SUBSYSTEM:CONSOLE || exit /b 1
build\galaxy_buds_protocol_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\logitech_g435_0adf_test.exe tests\logitech_g435_0adf_test.cpp /link /SUBSYSTEM:CONSOLE || exit /b 1
build\logitech_g435_0adf_test.exe || exit /b 1

cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\nullify_and_keychron_kbd_test.exe tests\nullify_and_keychron_kbd_test.cpp src\drivers\misc_mice.cpp src\drivers\keychron_kbd.cpp src\drivers\actions_headset.cpp /link /SUBSYSTEM:CONSOLE user32.lib advapi32.lib || exit /b 1
build\nullify_and_keychron_kbd_test.exe || exit /b 1

if exist tests\v2_features_test.cpp (
    cl.exe %COMMON_FLAGS% /I src /Fo:build\ /Fe:build\v2_features_test.exe tests\v2_features_test.cpp src\drivers\generic.cpp src\drivers\kysona.cpp src\drivers\glorious.cpp src\drivers\keychron_kbd.cpp src\analytics.cpp /link /SUBSYSTEM:CONSOLE setupapi.lib hid.lib ole32.lib user32.lib advapi32.lib || exit /b 1
    build\v2_features_test.exe || exit /b 1
)

echo All unit tests passed!
exit /b 0
