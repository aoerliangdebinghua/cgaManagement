@echo off
chcp 936 >nul
setlocal

rem ===== 按你的 Qt 安装位置改这一行 =====
set QMAKE=C:\Qt\5.15.2\msvc2019\bin\qmake.exe

if not exist "%QMAKE%" (
  echo 找不到 qmake: %QMAKE%
  echo 请用记事本改 编译.bat 里的 QMAKE 路径，
  echo 或直接用 Qt Creator 打开 CGAMultiManager.pro 构建。
  pause
  exit /b 1
)

cd /d "%~dp0"
call "%QMAKE%" CGAMultiManager.pro
if errorlevel 1 (
  echo qmake 失败
  pause
  exit /b 1
)

nmake release
if errorlevel 1 (
  echo 编译失败，报错贴给我
  pause
  exit /b 1
)

echo.
echo 完成: %~dp0release\CGAMultiManager.exe
pause
