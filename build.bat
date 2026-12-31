@echo off
chcp 936 >nul
setlocal
cd /d "%~dp0"
title 编译 EgoPay-Cpp

set "VCVARS=E:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
set "CMAKE=E:\CMake\bin\cmake.exe"
set "NINJA_DIR=E:\Rust\w64devkit\w64devkit\bin"
set "VCPKG_TOOLCHAIN=E:/vcpkg/scripts/buildsystems/vcpkg.cmake"
set "VCPKG_TRIPLET=x64-windows-static-md"

if not exist build mkdir build

if not exist "%VCVARS%" goto :no_vcvars
if not exist "%CMAKE%" goto :no_cmake

call "%VCVARS%" >nul
set "PATH=%PATH%;%NINJA_DIR%"

echo [1/2] CMake 配置...
"%CMAKE%" -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_TOOLCHAIN_FILE="%VCPKG_TOOLCHAIN%" -DVCPKG_TARGET_TRIPLET=%VCPKG_TRIPLET%
if errorlevel 1 goto :fail

echo [2/2] 编译中...
"%CMAKE%" --build build -j
if errorlevel 1 goto :fail

echo.
echo BUILD_OK -^> build\egopay.exe
goto :end

:no_vcvars
echo [错误] 未找到 vcvars64.bat: %VCVARS%
goto :fail
:no_cmake
echo [错误] 未找到 cmake: %CMAKE%
goto :fail
:fail
echo.
echo BUILD_FAILED 请查看上方错误信息。
pause
exit /b 1

:end
echo.
pause