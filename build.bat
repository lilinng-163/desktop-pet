@echo off
REM ---------------------------------------------------------------------------
REM Build DesktopPet (Qt 6 + MinGW-w64 + CMake/Ninja) from cmd.exe.
REM
REM   build.bat              configure and build
REM   build.bat --deploy     also copy the Qt runtime next to the executable
REM   build.bat --clean      wipe the build directory first
REM   build.bat --run        launch the pet when the build finishes
REM
REM Override tool locations with environment variables if yours differ:
REM   set QT_ROOT=D:/lib/Qt/6.11.1/mingw_64
REM   set MINGW_BIN=D:/lib/Qt/Tools/mingw1310_64/bin
REM   set CMAKE_BIN=C:/CMakev4.3/bin/cmake.exe
REM   set NINJA_BIN=E:/MinGW/w64devkit/bin/ninja.exe
REM
REM Two Windows-specific notes this file exists to encode:
REM
REM 1. This .bat must keep CRLF line endings.  cmd.exe mis-parses LF-only batch
REM    files, splicing lines together and then trying to run fragments of these
REM    comment lines as commands.  .gitattributes pins the endings.
REM
REM 2. CMake's automatic-moc step passes paths to moc.exe through the Windows
REM    ANSI code page, so a project directory whose name has non-ASCII
REM    characters in it gets mangled and moc fails with
REM    "Cannot create <gibberish>\moc_X.cpp".  Ninja and GCC handle UTF-8 paths
REM    fine, so the script builds through an ASCII directory junction -- no
REM    copying and no administrator rights needed.
REM
REM Keep this file pure ASCII: cmd reads it in the ANSI code page, so non-ASCII
REM bytes here could decode into characters cmd treats as syntax.
REM ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

set "PROJECT_DIR=%~dp0"
if "%PROJECT_DIR:~-1%"=="\" set "PROJECT_DIR=%PROJECT_DIR:~0,-1%"

if not defined QT_ROOT   set "QT_ROOT=D:/lib/Qt/6.11.1/mingw_64"
if not defined MINGW_BIN set "MINGW_BIN=D:/lib/Qt/Tools/mingw1310_64/bin"
if not defined CMAKE_BIN set "CMAKE_BIN=C:/CMakev4.3/bin/cmake.exe"
if not defined NINJA_BIN set "NINJA_BIN=E:/MinGW/w64devkit/bin/ninja.exe"

set "WANT_DEPLOY=0"
set "WANT_CLEAN=0"
set "WANT_RUN=0"
for %%A in (%*) do (
    if /i "%%A"=="--deploy" set "WANT_DEPLOY=1"
    if /i "%%A"=="--clean"  set "WANT_CLEAN=1"
    if /i "%%A"=="--run"    set "WANT_RUN=1"
)

if not exist "%CMAKE_BIN%" (
    echo error: cmake not found at %CMAKE_BIN%
    exit /b 1
)
if not exist "%MINGW_BIN%\g++.exe" (
    echo error: g++ not found at %MINGW_BIN%\g++.exe
    exit /b 1
)
if not exist "%QT_ROOT%\lib\cmake\Qt6\Qt6Config.cmake" (
    echo error: Qt6 not found at %QT_ROOT%
    exit /b 1
)

REM g++.exe can be invoked by absolute path, but the compiler processes it
REM starts (cc1plus/as) still need MinGW's runtime DLLs from the same bin
REM directory.  Do this here so a clean shell builds as reliably as Qt's own
REM configured terminal.
set "PATH=%MINGW_BIN%;%PATH%"

REM --- choose a plain-ASCII path to build through ------------------------------
REM findstr fails when the path contains anything outside space..tilde, which is
REM exactly the non-ASCII case we need to detect.
set "SOURCE_DIR=%PROJECT_DIR%"

echo %PROJECT_DIR%| findstr /r /c:"^[ -~]*$" >nul
if errorlevel 1 (
    REM %~dp0 of the project dir gives the parent, with a trailing backslash.
    for %%P in ("%PROJECT_DIR%") do set "LINK_DIR=%%~dpPdesktop-pet"
    if not exist "!LINK_DIR!" (
        echo ==^> creating junction: !LINK_DIR! -^> %PROJECT_DIR%
        REM mklink /J takes ^<link^> ^<target^>, in that order.
        mklink /J "!LINK_DIR!" "%PROJECT_DIR%" >nul
        if errorlevel 1 (
            echo error: could not create the junction at !LINK_DIR!
            exit /b 1
        )
    )
    set "SOURCE_DIR=!LINK_DIR!"
    echo ==^> non-ASCII project path detected; building through !SOURCE_DIR!
)

if "%WANT_CLEAN%"=="1" (
    if exist "%SOURCE_DIR%\build" (
        echo ==^> removing %SOURCE_DIR%\build
        rmdir /s /q "%SOURCE_DIR%\build"
    )
)

set "DEPLOY_FLAG=OFF"
if "%WANT_DEPLOY%"=="1" set "DEPLOY_FLAG=ON"

REM Note the cd plus *relative* -S . -B build.  Passing the junction path as an
REM absolute -B argument makes CMake canonicalise it back to the real
REM (non-ASCII) directory, and the moc failure comes straight back.  Relative
REM paths anchored inside the junction keep every path ASCII.
cd /d "%SOURCE_DIR%"

echo ==^> configuring
"%CMAKE_BIN%" -S . -B build -G Ninja ^
    -DCMAKE_MAKE_PROGRAM="%NINJA_BIN%" ^
    -DCMAKE_PREFIX_PATH="%QT_ROOT%" ^
    -DCMAKE_CXX_COMPILER="%MINGW_BIN%/g++.exe" ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DPET_DEPLOY_QT=%DEPLOY_FLAG%
if errorlevel 1 exit /b 1

echo ==^> building
"%CMAKE_BIN%" --build build
if errorlevel 1 exit /b 1

set "EXE=%SOURCE_DIR%\build\bin\DesktopPet.exe"
echo ==^> built: %EXE%

if "%WANT_DEPLOY%"=="1" (
    echo ==^> deploying Qt runtime
    "%QT_ROOT%/bin/windeployqt.exe" --no-translations --no-system-d3d-compiler ^
        --no-opengl-sw --no-compiler-runtime "%EXE%"
)

if "%WANT_RUN%"=="1" (
    echo ==^> launching
    start "" "%EXE%"
)

endlocal
