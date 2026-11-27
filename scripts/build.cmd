@echo off
rem Build with clang-cl + Ninja (the Vulkan renderer needs GNU C extensions).
rem   scripts\build.cmd            build build\ (Release)
setlocal
set ROOT=%~dp0..
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not defined VULKAN_SDK set VULKAN_SDK=C:\VulkanSDK\1.4.363.0
if not exist "%ROOT%\build\build.ninja" (
  cmake -S "%ROOT%" -B "%ROOT%\build" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_C_COMPILER="C:/Program Files/LLVM/bin/clang-cl.exe" -DCMAKE_CXX_COMPILER="C:/Program Files/LLVM/bin/clang-cl.exe" -DCMAKE_LINKER="C:/Program Files/LLVM/bin/lld-link.exe" ^
    -DVULKAN_SDK_DIR="%VULKAN_SDK%" || exit /b 1
)
cmake --build "%ROOT%\build"
