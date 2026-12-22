@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not defined SENTINEL_VERIFY_DIR set "SENTINEL_VERIFY_DIR=%CD%\build\verify"
set "ROOT=%SENTINEL_VERIFY_DIR%"
for %%M in (Debug Release) do (
  set "SENTINEL_BUILD_DIR=%ROOT%\%%M"
  call build.cmd %%M || goto :fail
  "%ROOT%\%%M\bin\SentinelCLI.exe" --ticks 900 > "%ROOT%\%%M\patrol.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --trace > "%ROOT%\%%M\ai-trace.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --partner > "%ROOT%\%%M\partner.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --crowd > "%ROOT%\%%M\transfer.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --script > "%ROOT%\%%M\script.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --campaign > "%ROOT%\%%M\campaign.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --tactics-trace > "%ROOT%\%%M\tactics.csv" || goto :fail
  "%ROOT%\%%M\bin\SentinelAI.exe" --battle-trace > "%ROOT%\%%M\battle.txt" || goto :fail
  "%ROOT%\%%M\bin\SentinelServer.exe" --trace > "%ROOT%\%%M\network.csv" || goto :fail
  "%ROOT%\%%M\bin\SentinelArena.exe" --trace "assets\relay07\front\policies\final.policy" > "%ROOT%\%%M\league.txt" || goto :fail
)
fc.exe /b "%ROOT%\Debug\patrol.txt" "%ROOT%\Release\patrol.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release patrol traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\ai-trace.txt" "%ROOT%\Release\ai-trace.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release AI traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\partner.txt" "%ROOT%\Release\partner.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release partner traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\transfer.txt" "%ROOT%\Release\transfer.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release crowd traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\script.txt" "%ROOT%\Release\script.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release script traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\campaign.txt" "%ROOT%\Release\campaign.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release campaign traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\battle.txt" "%ROOT%\Release\battle.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release field traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\network.csv" "%ROOT%\Release\network.csv" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release network traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\league.txt" "%ROOT%\Release\league.txt" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release policy traces differ.
  goto :fail
)
fc.exe /b "%ROOT%\Debug\tactics.csv" "%ROOT%\Release\tactics.csv" >nul
if errorlevel 1 (
  echo [ERROR] Debug and Release tactics traces differ.
  goto :fail
)
echo [PASS] Both configurations passed. All ten traces match.
popd
exit /b 0
:fail
popd
exit /b 1
