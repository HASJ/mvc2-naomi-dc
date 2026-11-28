@echo off
rem Starts the C move editor, tools\c\build\move_editor.exe, on the repository this file is in.
rem Arguments are passed on after --repo, as move_editor.bat does: move_editor_c.bat --char 0x1e
setlocal EnableExtensions DisableDelayedExpansion
set "MOVE_EDITOR_EXE=%~dp0tools\c\build\move_editor.exe"
if exist "%MOVE_EDITOR_EXE%" goto run
>&2 echo move_editor_c.bat: "%MOVE_EDITOR_EXE%" is missing.
>&2 echo Build it in "%~dp0" with C:\msys64\mingw32\bin first on the PATH:
>&2 echo     cmake -G Ninja -S tools/c -B tools/c/build -DCMAKE_C_COMPILER=C:/msys64/mingw32/bin/gcc.exe
>&2 echo     cmake --build tools/c/build --target move_editor
exit /b 1
:run
start "" "%MOVE_EDITOR_EXE%" --repo "%~dp0." %*
exit /b %ERRORLEVEL%
