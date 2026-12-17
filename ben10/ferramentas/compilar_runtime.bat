@echo off
rem Compila o ps2xRuntime + codigo recompilado (ps2EntryRunner.exe) com clang-cl + Ninja.
rem O runtime usa __attribute__ do GCC/Clang, entao o MSVC puro (cl.exe) nao serve.
rem RelWithDebInfo: mesmo nivel de otimizacao, com PDB para o perfilador (PS2X_PROFILE).
rem LTO desligado: com 16 mil funcoes geradas ele precisaria de muitos GB de RAM no link.
setlocal
set "BASE=%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%BASE%llvm\clang+llvm-23.1.7-x86_64-pc-windows-msvc\bin;C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "SRC=%BASE%PS2Recomp"
set "OUT=%BASE%PS2Recomp\out\runtime-clang"
cmake -S "%SRC%" -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=lld-link -DPS2X_BUILD_RECOMP=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_RUNTIME=ON -DPS2X_ENABLE_LTO=OFF -DPS2X_ENABLE_RUNTIME_LOGS=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_ENABLE_IOP_RPC_TRACE=OFF "-DPS2X_PGS_DIR=%BASE%parallel-gs" || exit /b 1
cmake --build "%OUT%" --target ps2EntryRunner %*
