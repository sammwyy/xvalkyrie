@echo off
setlocal
rem the script's folder, before shift moves %0 to the arguments
set "ROOT=%~dp0"
set "CONFIG=Release"
set "CONFIG_LOWER=release"
set "RUN_TESTS=0"
set "VULKAN=ON"
set "DXVK=OFF"
set "RECONFIGURE=0"
set "TARGET="
if not defined JOBS set "JOBS=%NUMBER_OF_PROCESSORS%"
if not defined JOBS set "JOBS=4"

:parse
if "%~1"=="" goto build
if /I "%~1"=="Debug" (
    set "CONFIG=Debug"
    set "CONFIG_LOWER=debug"
    shift
    goto parse
)
if /I "%~1"=="Release" (
    set "CONFIG=Release"
    set "CONFIG_LOWER=release"
    shift
    goto parse
)
if /I "%~1"=="--vulkan" (
    set "VULKAN=ON"
    set "DXVK=ON"
    shift
    goto parse
)
if /I "%~1"=="--test" (
    set "RUN_TESTS=1"
    shift
    goto parse
)
if /I "%~1"=="--reconfigure" (
    set "RECONFIGURE=1"
    shift
    goto parse
)
if /I "%~1"=="--target" (
    if "%~2"=="" goto usage
    set "TARGET=%~2"
    shift
    shift
    goto parse
)
if /I "%~1"=="-h" goto help
if /I "%~1"=="--help" goto help
echo Unknown option: %~1 1>&2

:usage
echo Usage: build.cmd [Debug^|Release] [--test] [--vulkan] [--reconfigure] [--target NAME] 1>&2
exit /b 2

:help
echo Usage: build.cmd [Debug^|Release] [--test] [--vulkan] [--reconfigure] [--target NAME]
exit /b 0

:build
pushd "%ROOT%"
if errorlevel 1 exit /b 1

set "OUT_DIR=%CD%\build\windows"
set "USE_NINJA=0"
where ninja >nul 2>nul
if not errorlevel 1 (
    where cl >nul 2>nul
    if errorlevel 1 (
        if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
            for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
                if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
            )
        )
    )
    where cl >nul 2>nul
    if not errorlevel 1 set "USE_NINJA=1"
)

if "%USE_NINJA%"=="1" (
    set "TMP_DIR=tmp\windows\%CONFIG_LOWER%"
) else (
    set "TMP_DIR=tmp\windows\msbuild"
)

set "CACHE=%TMP_DIR%\CMakeCache.txt"
if not exist "%CACHE%" set "RECONFIGURE=1"
if "%RECONFIGURE%"=="0" (
    findstr /x /c:"XV_DXVK:BOOL=%DXVK%" "%CACHE%" >nul || set "RECONFIGURE=1"
    findstr /x /c:"XV_VULKAN:BOOL=%VULKAN%" "%CACHE%" >nul || set "RECONFIGURE=1"
)

if "%RECONFIGURE%"=="1" (
    if "%USE_NINJA%"=="1" (
        cmake -S . -B "%TMP_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% -DXV_OUTPUT_DIR="%OUT_DIR%" -DXV_VULKAN=%VULKAN% -DXV_DXVK=%DXVK% -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
    ) else (
        cmake -S . -B "%TMP_DIR%" -G "Visual Studio 17 2022" -A x64 -DXV_OUTPUT_DIR="%OUT_DIR%" -DXV_VULKAN=%VULKAN% -DXV_DXVK=%DXVK%
    )
    if errorlevel 1 goto fail
)

set "BUILD_TARGETS="
if not "%TARGET%"=="" set "BUILD_TARGETS=--target %TARGET%"
if "%RUN_TESTS%"=="1" (
    if "%TARGET%"=="" (
        set "BUILD_TARGETS=--target xvalkyrie xvboot xv_tests"
    )
)

if "%USE_NINJA%"=="1" (
    cmake --build "%TMP_DIR%" --parallel %JOBS% %BUILD_TARGETS%
) else (
    cmake --build "%TMP_DIR%" --config %CONFIG% --parallel %JOBS% %BUILD_TARGETS% -- /nologo /v:minimal /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true /p:CL_MPCount=%JOBS%
)
if errorlevel 1 goto fail

if "%RUN_TESTS%"=="1" (
    ctest --test-dir "%TMP_DIR%" -C %CONFIG% --output-on-failure --parallel %JOBS%
    if errorlevel 1 goto fail
)

echo Built: %OUT_DIR%\xvalkyrie.exe and %OUT_DIR%\xvboot.exe
popd
exit /b 0

:fail
set "EXITCODE=%errorlevel%"
popd
exit /b %EXITCODE%
