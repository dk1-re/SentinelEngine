@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
set "MODE=Release"
if /i "%~1"=="Debug" set "MODE=Debug"
if not "%~1"=="" if /i not "%~1"=="Release" if /i not "%~1"=="Debug" (
  echo Usage: build.cmd [Release^|Debug]
  popd
  exit /b 2
)
set "VSROOT="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :missing
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT goto :missing
set "VSCMD_SKIP_SENDTELEMETRY=1"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || goto :missing
set "CMAKE_ROOT_VS=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%CMAKE_ROOT_VS%\CMake\bin;%CMAKE_ROOT_VS%\Ninja;%PATH%"
where cmake.exe >nul 2>&1 || goto :missing
where ninja.exe >nul 2>&1 || goto :missing
if not defined SENTINEL_BUILD_DIR set "SENTINEL_BUILD_DIR=%CD%\build\win-%MODE%"
set "OUT=%SENTINEL_BUILD_DIR%"
if not defined SENTINEL_GPU_TESTS set "SENTINEL_GPU_TESTS=ON"
cmake -S . -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=%MODE% -DBUILD_TESTING=ON -DSENTINEL_BUILD_LAB=ON -DSENTINEL_BUILD_GL=ON -DSENTINEL_GPU_TESTS=%SENTINEL_GPU_TESTS% -DSENTINEL_WARNINGS_AS_ERRORS=ON || goto :fail
cmake --build "%OUT%" --parallel 6 || goto :fail
ctest --test-dir "%OUT%" -j 4 --output-on-failure --no-tests=error || goto :fail
"%OUT%\bin\SentinelCLI.exe" --ticks 900 || goto :fail
if /i "%MODE%"=="Release" (
  if not exist "bin" mkdir "bin"
  copy /y "%OUT%\bin\SentinelLab.exe" "bin\SentinelLab.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelCLI.exe" "bin\SentinelCLI.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelRelay.exe" "bin\SentinelRelay.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelAI.exe" "bin\SentinelAI.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelEditor.exe" "bin\SentinelEditor.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelFront.exe" "bin\SentinelFront.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelServer.exe" "bin\SentinelServer.exe" >nul || goto :fail
  copy /y "%OUT%\bin\SentinelArena.exe" "bin\SentinelArena.exe" >nul || goto :fail
  copy /y "%OUT%\bin\sentinel_arena.dll" "bin\sentinel_arena.dll" >nul || goto :fail
  copy /y "%OUT%\bin\sentinel_tactics.dll" "bin\sentinel_tactics.dll" >nul || goto :fail
)
echo [PASS] %MODE% build and tests. Executables in "%OUT%\bin".
popd
exit /b 0

:missing
echo [ERROR] Install Visual Studio 2022 Desktop development with C++, Windows SDK and CMake tools.
:fail
popd
exit /b 1
