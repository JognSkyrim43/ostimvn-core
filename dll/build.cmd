@echo off
rem Build OStimVN.dll (RelWithDebInfo) with MSVC + Ninja.
rem Paths come from the machine config: environment variables, else the git-ignored local.config.json at the repo root
rem (copy local.config.example.json), else the defaults (extern\ submodules, out\build). tools\config.ps1 resolves them;
rem CMakeLists.txt reads the CommonLib / vcpkg / Magelight keys itself.
rem usage: build.cmd            configure (first time) + build
rem        build.cmd clean      wipe the build folder first
setlocal
set "SRC=%~dp0"
for /f "usebackq delims=" %%L in (`powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\tools\config.ps1" -Emit cmd`) do %%L
if "%OSV_OUT%"=="" (echo config: no build folder & exit /b 1)
set "OUT=%OSV_OUT%"
if "%OSV_VSDEVCMD%"=="" (echo config: Visual Studio 2022 C++ tools not found; set vsDevCmd in local.config.json & exit /b 1)
rem VsDevCmd sets VCPKG_ROOT to Visual Studio's own vcpkg; CMakeLists.txt uses it unless vcpkgRoot is configured
call "%OSV_VSDEVCMD%" -arch=amd64 -host_arch=amd64 >nul || exit /b 1
set "PREPARE_ARGS="
if /i "%~1"=="clean" set "PREPARE_ARGS=-Clean"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\tools\prepare-build.ps1" %PREPARE_ARGS% || exit /b 1
if not exist "%OUT%\build.ninja" (
  cmake -S "%SRC%." -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo || exit /b 1
)
if "%OSV_JOBS%"=="" set "OSV_JOBS=6"
cmake --build "%OUT%" --target OStimVN -j %OSV_JOBS% || exit /b 1
echo BUILD OK: %OUT%\OStimVN.dll
