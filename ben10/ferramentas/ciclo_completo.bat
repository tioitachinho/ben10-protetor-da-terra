@echo off
rem Ciclo completo: recompila o ELF (config\ben10.toml) -> gerado\, atualiza os
rem hardlinks no ps2xRuntime e compila o ps2EntryRunner.exe com clang-cl.
setlocal
set "BASE=%~dp0.."
set "RT=%~dp0PS2Recomp\ps2xRuntime"
del /q "%BASE%\gerado\*.cpp" "%BASE%\gerado\*.h" 2>nul
"%~dp0PS2Recomp\out\build\ps2xRecomp\Release\ps2_recomp.exe" "%BASE%\config\ben10.toml" > "%BASE%\config\recomp_log.txt" 2>&1 || (echo ps2_recomp falhou & exit /b 1)
findstr /C:"Functions processed" /C:"Warnings:" /C:"Unhandled" "%BASE%\config\recomp_log.txt"
for %%F in ("%RT%\src\runner\*.cpp") do if /I not "%%~nxF"=="ben10_game_overrides.cpp" del /q "%%F"
del /q "%RT%\include\ps2_recompiled_functions.h" "%RT%\include\ps2_recompiled_stubs.h" 2>nul
for %%F in ("%BASE%\gerado\*.cpp") do mklink /H "%RT%\src\runner\%%~nxF" "%%F" >nul
for %%F in ("%BASE%\gerado\*.h") do mklink /H "%RT%\include\%%~nxF" "%%F" >nul
call "%~dp0compilar_runtime.bat" > "%~dp0PS2Recomp\out\runtime_clang_build.txt" 2>&1 || (echo compilacao falhou, ver out\runtime_clang_build.txt & exit /b 1)
echo ciclo OK
