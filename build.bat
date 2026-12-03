@echo off
rem ===========================================================================
rem  BatDownloader - compilacion en Windows con Visual Studio 2022
rem
rem  Uso:   build.bat [Release^|Debug] [--clean] [--no-pause] [--no-tools] [--test]
rem
rem  Lo que hace (solo la primera vez descarga cosas):
rem    1. Carga el entorno de Visual Studio (MSVC x64) con vswhere
rem    2. Busca Qt 6 con Qt WebEngine (variable QT_DIR, C:\Qt\6.x\msvc2022_64
rem       o .deps\Qt); si no lo encuentra, lo descarga con aqtinstall en .deps\Qt
rem    3. Configura y compila con CMake + Ninja en build\windows
rem    4. Copia las DLL de Qt junto al ejecutable (windeployqt, incluye WebEngine)
rem    5. Descarga yt-dlp, gallery-dl, ffmpeg y 7-Zip en build\windows\tools
rem       (se salta con --no-tools)
rem    --test ejecuta ademas las pruebas (tests\test_core.cpp)
rem
rem  Variables opcionales:
rem    QT_DIR       carpeta de Qt para MSVC (p. ej. C:\Qt\6.8.3\msvc2022_64)
rem    QT_VERSION   version de Qt a descargar si no hay ninguna (por defecto 6.8.3)
rem ===========================================================================
setlocal EnableExtensions EnableDelayedExpansion

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
cd /d "%ROOT%"

set "CONFIG=Release"
set "CLEAN=0"
set "PAUSE_AT_END=0"
set "NO_TOOLS=0"
set "RUN_TESTS=0"
rem Si se abrio con doble clic (cmd /c ...), espera una tecla al final para poder leer el resultado
set "BD_CMDLINE=%cmdcmdline%"
if /i not "!BD_CMDLINE:/c =!"=="!BD_CMDLINE!" set "PAUSE_AT_END=1"
for %%A in (%*) do (
    if /i "%%~A"=="Debug"      set "CONFIG=Debug"
    if /i "%%~A"=="Release"    set "CONFIG=Release"
    if /i "%%~A"=="--clean"    set "CLEAN=1"
    if /i "%%~A"=="--no-pause" set "PAUSE_AT_END=0"
    if /i "%%~A"=="--no-tools" set "NO_TOOLS=1"
    if /i "%%~A"=="--test"     set "RUN_TESTS=1"
)

set "DEPS=%ROOT%\.deps"
set "BUILD_DIR=%ROOT%\build\windows"
if not defined QT_VERSION set "QT_VERSION=6.8.3"
set "QT_ARCH=win64_msvc2022_64"
set "QT_SUBDIR=msvc2022_64"
rem Modulos de Qt que no vienen en la instalacion basica
set "QT_MODULES=qtwebengine qtwebchannel qtpositioning"

echo.
echo ==== BatDownloader: compilacion %CONFIG% para Windows ====
echo.

rem ---------------------------------------------------------------------------
rem 1) Visual Studio
rem ---------------------------------------------------------------------------
echo [1/5] Buscando Visual Studio...
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo ERROR: no se encontro vswhere.exe. Instala Visual Studio 2022 con
    echo        la carga de trabajo "Desarrollo para el escritorio con C++".
    goto :fail
)
set "VSINSTALL="
set "VSTMP=%TEMP%\batdownloader_vswhere.txt"
"%VSWHERE%" -version [17.0^,18.0^) -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath -latest > "%VSTMP%" 2>nul
set /p VSINSTALL=<"%VSTMP%"
if not defined VSINSTALL (
    "%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%VSTMP%" 2>nul
    set /p VSINSTALL=<"%VSTMP%"
)
del "%VSTMP%" >nul 2>&1
if not defined VSINSTALL (
    echo ERROR: Visual Studio no tiene instalado el compilador de C++ ^(MSVC x64^).
    echo        Abre "Visual Studio Installer" y anade "Desarrollo para el escritorio con C++".
    goto :fail
)
echo       %VSINSTALL%
call "%VSINSTALL%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 -no_logo
if not "%ERRORLEVEL%"=="0" (
    echo ERROR: no se pudo cargar el entorno de Visual Studio.
    goto :fail
)
where cl >nul 2>&1 || (
    echo ERROR: cl.exe no esta disponible tras cargar Visual Studio.
    goto :fail
)
where cmake >nul 2>&1 || (
    echo ERROR: CMake no esta disponible. En "Visual Studio Installer" anade el componente
    echo        "Herramientas de CMake de C++ para Windows" o instala CMake desde https://cmake.org
    goto :fail
)
rem Ninja: el de Visual Studio o, si falta, una copia propia en .deps\ninja
if exist "%DEPS%\ninja\ninja.exe" set "PATH=%DEPS%\ninja;%PATH%"
where ninja >nul 2>&1 || (
    echo       Ninja no esta en Visual Studio; descargandolo en %DEPS%\ninja...
    if not exist "%DEPS%\ninja" mkdir "%DEPS%\ninja"
    powershell -NoProfile -ExecutionPolicy Bypass -Command "$ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol='Tls12'; Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/ninja-build/ninja/releases/latest/download/ninja-win.zip' -OutFile '%DEPS%\ninja\ninja.zip'; Expand-Archive -Force '%DEPS%\ninja\ninja.zip' '%DEPS%\ninja'; Remove-Item '%DEPS%\ninja\ninja.zip'"
    set "PATH=%DEPS%\ninja;!PATH!"
)
where ninja >nul 2>&1 || (
    echo ERROR: Ninja no esta disponible. Instalalo desde https://ninja-build.org
    goto :fail
)
set "NINJA_PATH="
for /f "delims=" %%N in ('where ninja 2^>nul') do if not defined NINJA_PATH set "NINJA_PATH=%%N"

rem ---------------------------------------------------------------------------
rem 2) Qt 6 con WebEngine
rem ---------------------------------------------------------------------------
echo.
echo [2/5] Buscando Qt 6 con Qt WebEngine...
set "QTDIR_FOUND="
if defined QT_DIR call :check_qt "%QT_DIR%"
if not defined QTDIR_FOUND call :check_qt "%DEPS%\Qt\%QT_VERSION%\%QT_SUBDIR%"
if not defined QTDIR_FOUND if exist "C:\Qt" (
    for /f "delims=" %%V in ('dir /b /ad /o-n "C:\Qt\6.*" 2^>nul') do (
        if not defined QTDIR_FOUND call :check_qt "C:\Qt\%%V\msvc2022_64"
        if not defined QTDIR_FOUND call :check_qt "C:\Qt\%%V\msvc2019_64"
    )
)
if not defined QTDIR_FOUND (
    echo       No se encontro Qt con WebEngine. Descargando Qt %QT_VERSION% ^(%QT_ARCH%^) y
    echo       Qt WebEngine en %DEPS%\Qt con aqtinstall. Son unos 1,5 GB y solo se hace una vez...
    if not exist "%DEPS%" mkdir "%DEPS%"
    if not exist "%DEPS%\aqt.exe" (
        powershell -NoProfile -ExecutionPolicy Bypass -Command "$ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol='Tls12'; try { Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/miurahr/aqtinstall/releases/latest/download/aqt.exe' -OutFile '%DEPS%\aqt.exe' } catch { Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/miurahr/aqtinstall/releases/download/Continuous/aqt.exe' -OutFile '%DEPS%\aqt.exe' }"
    )
    if not exist "%DEPS%\aqt.exe" (
        echo ERROR: no se pudo descargar aqt.exe. Instala Qt manualmente desde
        echo        https://www.qt.io/download-qt-installer ^(MSVC 2022 64-bit + Qt WebEngine^)
        echo        y vuelve a ejecutar:  set QT_DIR=C:\Qt\6.x.x\msvc2022_64  ^&^&  build.bat
        goto :fail
    )
    pushd "%DEPS%"
    "%DEPS%\aqt.exe" install-qt windows desktop %QT_VERSION% %QT_ARCH% -m %QT_MODULES% --outputdir "%DEPS%\Qt"
    popd
    call :check_qt "%DEPS%\Qt\%QT_VERSION%\%QT_SUBDIR%"
)
if not defined QTDIR_FOUND (
    echo ERROR: no se pudo obtener Qt 6 con Qt WebEngine.
    goto :fail
)
echo       %QTDIR_FOUND%

rem ---------------------------------------------------------------------------
rem 3) CMake: configurar y compilar
rem ---------------------------------------------------------------------------
echo.
echo [3/5] Compilando...
rem Windows no deja sobrescribir un .exe en uso: si BatDownloader esta abierto se le pide que se cierre
tasklist /FI "IMAGENAME eq BatDownloader.exe" /NH 2>nul | find /I "BatDownloader.exe" >nul
if not errorlevel 1 (
    echo       BatDownloader esta abierto: cerrandolo para poder compilar...
    taskkill /IM BatDownloader.exe >nul 2>&1
    for /L %%I in (1,1,15) do (
        tasklist /FI "IMAGENAME eq BatDownloader.exe" /NH 2>nul | find /I "BatDownloader.exe" >nul && ping -n 2 127.0.0.1 >nul
    )
    tasklist /FI "IMAGENAME eq BatDownloader.exe" /NH 2>nul | find /I "BatDownloader.exe" >nul
    if not errorlevel 1 (
        echo ERROR: BatDownloader sigue abierto. Cierralo ^(Archivo ^> Salir^) y vuelve a compilar.
        goto :fail
    )
)
if "%CLEAN%"=="1" if exist "%BUILD_DIR%" (
    echo       Limpiando %BUILD_DIR%
    rmdir /s /q "%BUILD_DIR%"
)
if exist "%BUILD_DIR%\CMakeCache.txt" if not exist "%BUILD_DIR%\build.ninja" (
    echo       Descartando una configuracion anterior incompleta...
    del /q "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1
    if exist "%BUILD_DIR%\CMakeFiles" rmdir /s /q "%BUILD_DIR%\CMakeFiles"
)
cmake -S "%ROOT%" -B "%BUILD_DIR%" -G Ninja ^
    -DCMAKE_C_COMPILER=cl ^
    -DCMAKE_CXX_COMPILER=cl ^
    -DCMAKE_BUILD_TYPE=%CONFIG% ^
    -DCMAKE_PREFIX_PATH="%QTDIR_FOUND%" ^
    -DCMAKE_MAKE_PROGRAM="%NINJA_PATH%"
if not "%ERRORLEVEL%"=="0" (
    echo ERROR: fallo la configuracion de CMake.
    goto :fail
)
cmake --build "%BUILD_DIR%" --parallel
if not "%ERRORLEVEL%"=="0" (
    echo ERROR: fallo la compilacion.
    goto :fail
)

rem ---------------------------------------------------------------------------
rem 4) DLL de Qt (y Qt WebEngine) junto al ejecutable
rem ---------------------------------------------------------------------------
echo.
echo [4/5] Copiando las bibliotecas de Qt...
set "DEPLOY_MODE=--release"
if /i "%CONFIG%"=="Debug" set "DEPLOY_MODE=--debug"
"%QTDIR_FOUND%\bin\windeployqt.exe" %DEPLOY_MODE% --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime "%BUILD_DIR%\BatDownloader.exe" >nul
if not "%ERRORLEVEL%"=="0" (
    echo ERROR: windeployqt fallo.
    goto :fail
)
if "%RUN_TESTS%"=="1" (
    echo       Ejecutando las pruebas...
    set "PATH=%QTDIR_FOUND%\bin;!PATH!"
    "%BUILD_DIR%\batdownloader_tests.exe"
    if errorlevel 1 (
        echo ERROR: fallaron las pruebas.
        goto :fail
    )
)

rem ---------------------------------------------------------------------------
rem 5) Herramientas externas: yt-dlp, gallery-dl, ffmpeg y 7-Zip
rem ---------------------------------------------------------------------------
echo.
echo [5/5] Herramientas externas...
if "%NO_TOOLS%"=="1" (
    echo       Omitido ^(--no-tools^)
) else (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\scripts\fetch-tools.ps1" -Dest "%BUILD_DIR%\tools" -Cache "%DEPS%\tools"
)

echo.
echo ==== Listo: %BUILD_DIR%\BatDownloader.exe ====
echo      Ejecutalo con run.bat
if "%PAUSE_AT_END%"=="1" pause
endlocal & exit /b 0

rem Comprueba que una carpeta de Qt tenga qmake y Qt WebEngine Widgets
:check_qt
if exist "%~1\bin\qmake.exe" if exist "%~1\lib\cmake\Qt6WebEngineWidgets\Qt6WebEngineWidgetsConfig.cmake" set "QTDIR_FOUND=%~1"
exit /b 0

:fail
echo.
echo ==== La compilacion NO se completo. Revisa los mensajes de arriba. ====
if "%PAUSE_AT_END%"=="1" pause
endlocal & exit /b 1
