@echo off
rem Draws UniqueCounter's real windows (src/ui) into tests\ui_preview\out\*.png, without POE2Fixer
rem or the game, and drives the HUD with a fake mouse. Exit code 0: every mouse check passed.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d %~dp0
set P=..\..
set U=%P%\Plugins\UniqueCounter
if not exist obj mkdir obj
if not exist out mkdir out
rem The Russian texts take the place of the built-in English ones.
if not exist obj\ru\lang mkdir obj\ru\lang
if not exist obj\ru\src mkdir obj\ru\src
copy /y %U%\lang\ru.json obj\ru\lang\en.json >nul
node %P%\tools\gen_lang.js obj\ru >nul
copy /y obj\ru\src\lang_en.generated.h lang_preview.generated.h >nul
if not exist resources\currency mkdir resources\currency
xcopy /e /i /y /q %P%\..\resources\currency\poe2 resources\currency\poe2 >nul
cl /nologo /std:c++20 /EHsc /O2 /MD /MP /utf-8 /DPLUGIN_EXPORTS /D_CRT_SECURE_NO_WARNINGS /I %P%\POEFixer ui_preview.cpp %U%\src\UniqueTracker.cpp %U%\src\ui\Hud.cpp %U%\src\ui\StatsPage.cpp %U%\src\ui\SettingsPage.cpp %U%\src\ui\UiCommon.cpp %U%\src\ui\IconCache.cpp %P%\POEFixer\imgui\imgui.cpp %P%\POEFixer\imgui\imgui_draw.cpp %P%\POEFixer\imgui\imgui_tables.cpp %P%\POEFixer\imgui\imgui_widgets.cpp /Foobj\ /Fe:ui_preview.exe >obj\build.log || (type obj\build.log & exit /b 2)
.\ui_preview.exe out
