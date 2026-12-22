@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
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
if not defined SENTINEL_MODEL_BUILD_DIR set "SENTINEL_MODEL_BUILD_DIR=%CD%\build\model"
set "OUT=%SENTINEL_MODEL_BUILD_DIR%"
cmake -S extensions\local -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=Release || goto :fail
cmake --build "%OUT%" --parallel 6 --target SentinelModel || goto :fail
if not exist "bin\model" mkdir "bin\model" || goto :fail
copy /y "%OUT%\SentinelModel.dll" "bin\model\SentinelModel.dll" >nul || goto :fail
copy /y "third_party\llama.LICENSE" "bin\model\llama.LICENSE" >nul || goto :fail
copy /y "third_party\Qwen.LICENSE" "bin\model\Qwen.LICENSE" >nul || goto :fail
echo [PASS] CPU module built. Put the pinned Qwen GGUF at bin\model\qwen.gguf.
popd
exit /b 0
:missing
echo [ERROR] Install VS 2022 Desktop C++ with CMake, Ninja and Windows SDK.
:fail
popd
exit /b 1
