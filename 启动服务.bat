@echo off
chcp 936 >nul
cd /d "%~dp0"
title EgoPay-Cpp

if not exist "build\egopay.exe" (
  echo [错误] 未找到 build\egopay.exe
  echo 请先双击 build.bat 完成编译。
  pause
  exit /b 1
)

if "%~1"=="" (
  set "EGO_ARGS=-port 8081 -db egopay-data.json"
) else (
  set "EGO_ARGS=%*"
)

echo 正在启动 EgoPay-Cpp ...
echo 后台地址: http://127.0.0.1:8081/admin.html （默认 admin/admin）
echo 关闭本窗口即停止服务。
echo.
"build\egopay.exe" %EGO_ARGS%

echo.
echo 服务已退出，按任意键关闭窗口。
pause >nul