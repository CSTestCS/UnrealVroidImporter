@echo off
rem ---------------------------------------------------------------------------
rem  VRoid Importer - one-time build so the plugin can be used in Blueprint-only projects.
rem
rem  Usage:
rem    BuildPlugin.bat "<UE 4.27 folder>"                       build only
rem    BuildPlugin.bat "<UE 4.27 folder>" engine                build + install into the engine
rem    BuildPlugin.bat "<UE 4.27 folder>" "<project folder>"    build + install into that project's Plugins folder
rem
rem  Example:
rem    BuildPlugin.bat "C:\Program Files\Epic Games\UE_4.27" engine
rem
rem  Requires Visual Studio 2019 (or 2017) with the "Game development with C++" workload, once.
rem ---------------------------------------------------------------------------
setlocal

if "%~1"=="" (
	echo Usage: %~nx0 "<UE 4.27 folder>" [engine ^| "<project folder>"]
	exit /b 1
)

set "ENGINE_DIR=%~1"
set "RUNUAT=%ENGINE_DIR%\Engine\Build\BatchFiles\RunUAT.bat"
set "PLUGIN_FILE=%~dp0..\VRoidImporter.uplugin"
set "OUTPUT_DIR=%~dp0..\..\..\Build\VRoidImporter"

if not exist "%RUNUAT%" (
	echo Could not find "%RUNUAT%". Pass the folder that contains "Engine", e.g. "C:\Program Files\Epic Games\UE_4.27".
	exit /b 1
)

if exist "%OUTPUT_DIR%" rmdir /s /q "%OUTPUT_DIR%"

echo Building VRoid Importer into "%OUTPUT_DIR%" ...
call "%RUNUAT%" BuildPlugin -Plugin="%PLUGIN_FILE%" -Package="%OUTPUT_DIR%" -TargetPlatforms=Win64 -Rocket
if errorlevel 1 (
	echo.
	echo Build FAILED. Check the log above.
	exit /b 1
)

if "%~2"=="" goto done

if /i "%~2"=="engine" (
	set "INSTALL_DIR=%ENGINE_DIR%\Engine\Plugins\Marketplace\VRoidImporter"
) else (
	set "INSTALL_DIR=%~2\Plugins\VRoidImporter"
)

echo Installing into "%INSTALL_DIR%" ...
if exist "%INSTALL_DIR%" rmdir /s /q "%INSTALL_DIR%"
xcopy "%OUTPUT_DIR%" "%INSTALL_DIR%\" /e /i /q /y >nul
if errorlevel 1 (
	echo Copy failed. Installing into the engine folder may need an administrator command prompt.
	exit /b 1
)

:done
echo.
echo Done. Built plugin: "%OUTPUT_DIR%"
echo Enable "VRoid Importer" in Edit ^> Plugins if it is not enabled yet, then restart the editor.
exit /b 0
