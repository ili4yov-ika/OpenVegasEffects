@echo off
REM OpenVegas Effects Windows installer build script
REM Requires: Visual Studio 2022 (or newer) with the C++ x64 toolset, CMake,
REM Qt 6 for MSVC (msvc2022_64), NSIS and a libVLC runtime (VLC installed in
REM Program Files, or OPENVEGAS_VLC_RUNTIME_DIR).
REM
REM Optional environment:
REM   CMAKE_PREFIX_PATH           root of the Qt MSVC kit, e.g. C:\Qt\6.9.3\msvc2022_64
REM                               (unset = C:\Qt\6.9.3\msvc2022_64, else the newest
REM                               C:\Qt\*\msvc2022_64)
REM   OPENVEGAS_VLC_RUNTIME_DIR   prepared libVLC runtime (default: installed VLC)
REM   OPENVEGASEFFECTS_CMAKE_GENERATOR   CMake generator (default: Ninja when found)

setlocal EnableExtensions DisableDelayedExpansion

REM UTF-8 for the console, restored on the way out so we don't leave the
REM caller's shell in a different code page. Some locales end the chcp line
REM with a period ("Aktive Codepage: 850."), so keep the digits only.
set "ORIG_CP="
for /f "tokens=2 delims=:" %%c in ('chcp') do set "ORIG_CP=%%c"
set "ORIG_CP=%ORIG_CP: =%"
set "ORIG_CP=%ORIG_CP:.=%"
chcp 65001 >nul

set "SCRIPT_DIR=%~dp0"
for %%a in ("%SCRIPT_DIR%..") do set "PROJECT_ROOT=%%~fa"
REM Build trees are build\<OS>_<compiler>-<arch>-<configuration>. Deliberately
REM NOT a dev tree from CMakePresets (build\Windows_MSVC-x64-Debug is Debug,
REM build\Windows_MSVC-x64-Release RelWithDebInfo): reusing one would flip its
REM cache and force a full rebuild every time you switch.
set "BUILD_DIR=%PROJECT_ROOT%\build\Windows_MSVC-x64-Release-Installer"
set "INSTALL_DIR=%BUILD_DIR%\install"
set "NSIS_SCRIPT=%SCRIPT_DIR%nsis_installer.nsi"
set "OUTPUT_FILE=%BUILD_DIR%\OpenVegasEffects_Setup.exe"

echo ========================================
echo OpenVegas Effects - Windows Installer Builder
echo ========================================
echo.

set "MAKENSIS="
if exist "%ProgramFiles(x86)%\NSIS\makensis.exe" (
    set "MAKENSIS=%ProgramFiles(x86)%\NSIS\makensis.exe"
) else if exist "%ProgramFiles%\NSIS\makensis.exe" (
    set "MAKENSIS=%ProgramFiles%\NSIS\makensis.exe"
)
if not defined MAKENSIS (
    for /f "delims=" %%i in ('where makensis 2^>nul') do (
        if not defined MAKENSIS set "MAKENSIS=%%i"
    )
)
if not defined MAKENSIS (
    echo [ERROR] NSIS ^(makensis^) not found!
    echo Install NSIS: https://nsis.sourceforge.io/Download
    echo Or add NSIS to PATH
    goto :fail
)

REM The MSVC environment. Without it CMake picks whatever Visual Studio
REM generator it finds first and any Qt kit on PATH - a MinGW Qt with the MSVC
REM compiler, which cannot link. Visual Studio 2022 is preferred (the Qt
REM msvc2022_64 kit is built with it); a newer one is binary compatible.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] vswhere.exe not found - install Visual Studio 2022 with "Desktop development with C++".
    goto :fail
)
for %%i in ("%VSWHERE%") do set "PATH=%%~dpi;%PATH%"
set "VS_INSTALL="
REM Through a file: for /f strips the outer quotes of a quoted command line,
REM which breaks the quoted version range.
set "VS_TEMP=%TEMP%\openvegas-vswhere-%RANDOM%-%RANDOM%.txt"
"%VSWHERE%" -latest -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%VS_TEMP%"
if exist "%VS_TEMP%" set /p VS_INSTALL=<"%VS_TEMP%"
if not defined VS_INSTALL (
    "%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%VS_TEMP%"
    if exist "%VS_TEMP%" set /p VS_INSTALL=<"%VS_TEMP%"
)
if exist "%VS_TEMP%" del /q "%VS_TEMP%"
if not defined VS_INSTALL (
    echo [ERROR] Visual Studio with the C++ x64 toolset was not found.
    goto :fail
)
REM Do not mix with an environment inherited from another Visual Studio.
set "VSCMD_VER="
set "VSINSTALLDIR="
set "VCINSTALLDIR="
set "VCToolsInstallDir="
set "VCToolsRedistDir="
set "VCToolsVersion="
set "INCLUDE="
set "LIB="
set "LIBPATH="
call "%VS_INSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo [ERROR] vcvars64.bat failed: "%VS_INSTALL%\VC\Auxiliary\Build\vcvars64.bat"
    goto :fail
)
echo       MSVC: %VS_INSTALL%
set "CXX=%VCToolsInstallDir%bin\Hostx64\x64\cl.exe"

set "CMAKE_CMD="
if exist "%ProgramFiles%\CMake\bin\cmake.exe" (
    set "CMAKE_CMD=%ProgramFiles%\CMake\bin\cmake.exe"
) else if exist "%ProgramFiles(x86)%\CMake\bin\cmake.exe" (
    set "CMAKE_CMD=%ProgramFiles(x86)%\CMake\bin\cmake.exe"
)
if not defined CMAKE_CMD (
    for /f "delims=" %%i in ('where cmake 2^>nul') do (
        if not defined CMAKE_CMD set "CMAKE_CMD=%%i"
    )
)
if not defined CMAKE_CMD (
    echo [ERROR] CMake not found! Add CMake to PATH or install it.
    goto :fail
)

"%CMAKE_CMD%" -P "%SCRIPT_DIR%ensure_openfx.cmake"
if errorlevel 1 goto :fail

REM The Qt kit for MSVC.
set "QT_ROOT="
if defined CMAKE_PREFIX_PATH (
    if exist "%CMAKE_PREFIX_PATH%\lib\cmake\Qt6\Qt6Config.cmake" set "QT_ROOT=%CMAKE_PREFIX_PATH%"
)
if not defined QT_ROOT if exist "C:\Qt\6.9.3\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake" (
    set "QT_ROOT=C:\Qt\6.9.3\msvc2022_64"
)
if not defined QT_ROOT (
    for /d %%v in ("C:\Qt\6.*") do (
        if exist "%%~fv\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake" set "QT_ROOT=%%~fv\msvc2022_64"
    )
)
if not defined QT_ROOT (
    echo [ERROR] Qt 6 for MSVC ^(msvc2022_64^) not found. Set CMAKE_PREFIX_PATH to the kit root.
    goto :fail
)
set "QT_ROOT_CMAKE=%QT_ROOT:\=/%"
echo       Qt:   %QT_ROOT%

REM Ninja from the environment or Qt's tools; otherwise CMake's default.
set "GENERATOR=%OPENVEGASEFFECTS_CMAKE_GENERATOR%"
set "NINJA_ARG="
if not defined GENERATOR (
    where ninja.exe >nul 2>&1
    if not errorlevel 1 set "GENERATOR=Ninja"
)
if not defined GENERATOR if exist "C:\Qt\Tools\Ninja\ninja.exe" set "GENERATOR=Ninja"
if /i "%GENERATOR%"=="Ninja" (
    where ninja.exe >nul 2>&1
    if errorlevel 1 if exist "C:\Qt\Tools\Ninja\ninja.exe" set "NINJA_ARG=-DCMAKE_MAKE_PROGRAM=C:/Qt/Tools/Ninja/ninja.exe"
)

REM Both icons are mandatory in resources/OpenVegasEffects.rc.
if not exist "%PROJECT_ROOT%\resources\icons\logo.ico" (
    call :make_icon svg_to_ico.py logo.ico
    if errorlevel 1 goto :fail
)
if not exist "%PROJECT_ROOT%\resources\icons\iconfile.ico" (
    call :make_icon make_file_icon.py iconfile.ico
    if errorlevel 1 goto :fail
)

echo [1/5] CMake configure...
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

REM A cache from another generator, compiler or Qt kit cannot be
REM reconfigured in place (CMake refuses a generator change and keeps the
REM cached compiler and Qt paths): start that build tree over.
if not exist "%BUILD_DIR%\CMakeCache.txt" goto :configure
set "STALE="
set "CACHED_QT="
set "CACHED_GENERATOR="
set "CACHED_CXX="
for /f "tokens=2 delims==" %%i in ('findstr /b /c:"Qt6_DIR:" "%BUILD_DIR%\CMakeCache.txt"') do set "CACHED_QT=%%i"
for /f "tokens=2 delims==" %%i in ('findstr /b /c:"CMAKE_GENERATOR:" "%BUILD_DIR%\CMakeCache.txt"') do set "CACHED_GENERATOR=%%i"
for /f "tokens=2 delims==" %%i in ('findstr /b /c:"CMAKE_CXX_COMPILER:" "%BUILD_DIR%\CMakeCache.txt"') do set "CACHED_CXX=%%i"
if /i not "%CACHED_QT%"=="%QT_ROOT_CMAKE%/lib/cmake/Qt6" set "STALE=1"
if defined GENERATOR if /i not "%CACHED_GENERATOR%"=="%GENERATOR%" set "STALE=1"
if defined CACHED_CXX if /i not "%CACHED_CXX:/=\%"=="%CXX%" set "STALE=1"
if defined STALE (
    echo       resetting CMake metadata for a different toolchain
    del /q "%BUILD_DIR%\CMakeCache.txt"
    if exist "%BUILD_DIR%\CMakeFiles" rmdir /s /q "%BUILD_DIR%\CMakeFiles"
)

:configure
set "EXTRA_CMAKE=-UOPENVEGAS_VLC_RUNTIME_DIR"
if defined OPENVEGAS_VLC_RUNTIME_DIR set EXTRA_CMAKE="-DOPENVEGAS_VLC_RUNTIME_DIR=%OPENVEGAS_VLC_RUNTIME_DIR:\=/%"
set "GENERATOR_ARG="
if defined GENERATOR set GENERATOR_ARG=-G "%GENERATOR%"

"%CMAKE_CMD%" -S "%PROJECT_ROOT%" -B "%BUILD_DIR%" %GENERATOR_ARG% %NINJA_ARG% ^
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="%INSTALL_DIR%" ^
    -DCMAKE_PREFIX_PATH="%QT_ROOT_CMAKE%" %EXTRA_CMAKE%
if errorlevel 1 (
    echo [ERROR] CMake configure failed!
    goto :fail
)

set "PRODUCT_VERSION="
for /f "tokens=2 delims==" %%i in ('findstr /b /c:"CMAKE_PROJECT_VERSION:STATIC=" "%BUILD_DIR%\CMakeCache.txt"') do set "PRODUCT_VERSION=%%i"
if not defined PRODUCT_VERSION (
    echo [ERROR] Cannot read the project version from CMakeCache.txt.
    goto :fail
)

echo [2/5] Building...
"%CMAKE_CMD%" --build "%BUILD_DIR%" --config Release --target OpenVegasEffects --parallel
if errorlevel 1 (
    echo [ERROR] Build failed!
    goto :fail
)

echo [3/5] Installing to %INSTALL_DIR%...
REM A fresh prefix, so files of an earlier build do not reach the installer.
if exist "%INSTALL_DIR%" rmdir /s /q "%INSTALL_DIR%"
if exist "%INSTALL_DIR%" (
    echo [ERROR] Cannot clear the staging folder "%INSTALL_DIR%".
    goto :fail
)
"%CMAKE_CMD%" --install "%BUILD_DIR%" --config Release
if errorlevel 1 (
    echo [ERROR] Install failed!
    goto :fail
)

echo [4/5] Copying Qt and MSVC runtime dependencies...
if not exist "%INSTALL_DIR%\bin\OpenVegasEffects.exe" (
    echo [ERROR] OpenVegasEffects.exe not found in %INSTALL_DIR%\bin\
    goto :fail
)
if not exist "%QT_ROOT%\bin\windeployqt.exe" (
    echo [ERROR] windeployqt.exe not found in %QT_ROOT%\bin
    goto :fail
)
REM windeployqt would only add vc_redist.x64.exe, which the installer never
REM runs; the runtime DLLs are copied next to the EXE instead.
"%QT_ROOT%\bin\windeployqt.exe" --release --no-compiler-runtime "%INSTALL_DIR%\bin\OpenVegasEffects.exe"
if errorlevel 1 (
    echo [ERROR] windeployqt failed!
    goto :fail
)
set "CRT_DIR="
if defined VCToolsRedistDir (
    for /d %%d in ("%VCToolsRedistDir%x64\Microsoft.VC*.CRT") do set "CRT_DIR=%%~fd"
)
if not defined CRT_DIR (
    echo [ERROR] MSVC runtime ^(Microsoft.VC*.CRT^) not found under "%VCToolsRedistDir%x64".
    goto :fail
)
copy /y "%CRT_DIR%\*.dll" "%INSTALL_DIR%\bin\" >nul
if errorlevel 1 (
    echo [ERROR] Copying the MSVC runtime failed!
    goto :fail
)

echo [5/5] Creating NSIS installer...
"%MAKENSIS%" /DPRODUCT_VERSION="%PRODUCT_VERSION%" /DBUILD_DIR="%INSTALL_DIR%" /DOUTPUT_FILE="%OUTPUT_FILE%" "%NSIS_SCRIPT%"
if errorlevel 1 (
    echo [ERROR] NSIS installer creation failed!
    goto :fail
)

echo.
echo ========================================
echo Done! Installer: %OUTPUT_FILE%
echo ========================================
if defined ORIG_CP chcp %ORIG_CP% >nul
endlocal
exit /b 0

:fail
if defined ORIG_CP chcp %ORIG_CP% >nul
endlocal
exit /b 1

:make_icon
echo Generating %~2...
for %%i in (python.exe py.exe) do if not "%%~$PATH:i"=="" (
    "%%~$PATH:i" "%SCRIPT_DIR%%~1"
    if errorlevel 1 exit /b 1
    if exist "%PROJECT_ROOT%\resources\icons\%~2" exit /b 0
    echo [ERROR] %~1 did not create %~2.
    exit /b 1
)
echo [ERROR] Python is needed to regenerate %~2.
exit /b 1
