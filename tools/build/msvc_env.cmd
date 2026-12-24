@echo off
rem Runs a command with the MSVC x64 tools, ninja and sccache on PATH, for the opt-in
rem Ninja presets in CMakePresets.json (build/msvc, the Visual Studio build, needs none of this):
rem   tools\build\msvc_env.cmd cmake --preset ninja
rem   tools\build\msvc_env.cmd cmake --build --preset ninja --target quest_test
rem ninja.exe and sccache.exe are the portable release exes in %USERPROFILE%\tools\bin (no installer).
rem The sccache cache defaults to E:\swbfo_build\sccache, 10 GB (C: is nearly full).
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo msvc_env: no Visual Studio with the C++ tools found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%USERPROFILE%\tools\bin;%PATH%"
if not defined SCCACHE_DIR set "SCCACHE_DIR=E:\swbfo_build\sccache"
if not defined SCCACHE_CACHE_SIZE set "SCCACHE_CACHE_SIZE=10G"
%*
