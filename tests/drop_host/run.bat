@echo off
rem Drop Counter against a scripted game, from the drop to its sound. Exit code 0: all passed.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d %~dp0
set P=..\..
set U=%P%\Plugins\UniqueCounter\src
if not exist obj mkdir obj
if exist obj\drop_host.exe del obj\drop_host.exe
cl /nologo /std:c++20 /EHsc /O2 /MD /MP /utf-8 /W3 /DPLUGIN_EXPORTS /D_CRT_SECURE_NO_WARNINGS /I %P%\POEFixer drop_host.cpp %U%\UniqueTracker.cpp %U%\Sound.cpp %U%\ui\Hud.cpp %U%\ui\StatsPage.cpp %U%\ui\SettingsPage.cpp %U%\ui\UiCommon.cpp %U%\ui\IconCache.cpp %P%\POEFixer\imgui\imgui.cpp %P%\POEFixer\imgui\imgui_draw.cpp %P%\POEFixer\imgui\imgui_tables.cpp %P%\POEFixer\imgui\imgui_widgets.cpp /Foobj\ /Fe:obj\drop_host.exe >obj\build.log || (type obj\build.log & exit /b 2)
.\obj\drop_host.exe obj\work
