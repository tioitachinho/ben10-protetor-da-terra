@echo off
rem Build de publicacao (Release, sem PDB) numa pasta propria: out\runtime-release.
rem Diferencas para o compilar_runtime.bat (build de desenvolvimento):
rem  - CMAKE_BUILD_TYPE=Release (mesma otimizacao, sem informacao de depuracao);
rem  - o exe abre jogo\SLES_549.52 sozinho (PS2X_DEFAULT_BOOT_ELF), relativo a pasta do exe,
rem    entao o jogador so da dois cliques no exe;
rem  - sem janela de console (PS2X_SHOW_WINDOWS_CONSOLE=OFF): o log vai para logs\ultima_partida.txt.
rem  - PS2X_PUBLICACAO=ON: menu com emblema original (sem a arte do relogio da serie).
rem Depois rode ferramentas\montar_pacote.ps1 para montar a pasta do jogador.
setlocal
set "BASE=%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%BASE%llvm\clang+llvm-23.1.7-x86_64-pc-windows-msvc\bin;C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "SRC=%BASE%PS2Recomp"
set "OUT=%BASE%PS2Recomp\out\runtime-release"
cmake -S "%SRC%" -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=lld-link -DPS2X_BUILD_RECOMP=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_RUNTIME=ON -DPS2X_ENABLE_LTO=OFF -DPS2X_ENABLE_RUNTIME_LOGS=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_ENABLE_IOP_RPC_TRACE=OFF -DPS2X_SHOW_WINDOWS_CONSOLE=OFF -DPS2X_PUBLICACAO=ON "-DPS2X_DEFAULT_BOOT_ELF=jogo/SLES_549.52" "-DPS2X_PGS_DIR=%BASE%parallel-gs" || exit /b 1
cmake --build "%OUT%" --target ps2EntryRunner %*
