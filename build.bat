@echo off
setlocal

for %%I in ("%~dp0.") do set "ROOT=%%~fI"
set "BUILD_DIR=%ROOT%\build"
set "CONFIG=Release"
set "APP_NAME=VengeModManager.exe"
set "OUTPUT_DIR=%BUILD_DIR%\bin\%CONFIG%"

echo [1/5] Stopping running app if needed...
taskkill /IM "%APP_NAME%" /F >nul 2>nul

echo [2/5] Preparing Visual Studio build environment...
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Could not find vswhere.exe
  exit /b 1
)

for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
if not defined VSINSTALL (
  echo Could not find a Visual Studio C++ toolchain.
  exit /b 1
)

call "%VSINSTALL%\Common7\Tools\VsDevCmd.bat" -host_arch=x64 -arch=x64
if errorlevel 1 exit /b %errorlevel%

echo [3/6] Ensuring Python build dependencies...
python -c "import jinja2" >nul 2>nul
if errorlevel 1 (
  python -m pip install --user jinja2
  if errorlevel 1 exit /b %errorlevel%
)

echo [4/6] Configuring CMake...
cmake -S "%ROOT%" -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64
if errorlevel 1 exit /b %errorlevel%

echo [5/6] Building %CONFIG%...
cmake --build "%BUILD_DIR%" --config %CONFIG%
if errorlevel 1 exit /b %errorlevel%

echo [6/6] Build complete.
echo Output: "%OUTPUT_DIR%\%APP_NAME%"
endlocal
