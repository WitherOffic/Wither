@echo off
setlocal
set "WITHER_NO_PAUSE="
if /I "%~1"=="-Mode" set "WITHER_NO_PAUSE=1"
where pwsh.exe >nul 2>nul
if errorlevel 1 goto FindPowerShell
set "PWSH=pwsh.exe"
goto RunRelease
:FindPowerShell
set "PWSH=%ProgramFiles%\PowerShell\7\pwsh.exe"
if exist "%PWSH%" goto RunRelease
set "PWSH="
for /f "usebackq delims=" %%I in (`powershell.exe -NoProfile -Command "Get-AppxPackage OpenAI.Codex* | Sort-Object Version -Descending | ForEach-Object { if($_.InstallLocation) { Join-Path $_.InstallLocation 'dependencies\native\powershell\pwsh.exe' } } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1" 2^>nul`) do set "PWSH=%%I"
if defined PWSH goto RunRelease
echo PowerShell 7.4+ is required. Install PowerShell 7 and retry.
pause
exit /b 1
:RunRelease
"%PWSH%" -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0tools\Publish-Wither.ps1" %*
set "EXIT_CODE=%ERRORLEVEL%"
if not "%EXIT_CODE%"=="0" echo Release command stopped. Review the message above.
if not defined WITHER_NO_PAUSE pause
exit /b %EXIT_CODE%
