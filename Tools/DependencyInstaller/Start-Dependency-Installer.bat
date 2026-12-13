@echo off
setlocal
cd /d "%~dp0"
echo 正在打开 HXEngine 依赖安装向导...
start "" "HXEngine-Dependencies.html"
where py >nul 2>nul
if %errorlevel%==0 (
    start "" py "HXEngine-Dependency-Installer.py"
) else (
    where python >nul 2>nul
    if %errorlevel%==0 (
        start "" python "HXEngine-Dependency-Installer.py"
    ) else (
        echo 未找到 Python 3，请先安装 Python 3.9+，或只使用网页版下载链接。
        pause
    )
)
endlocal
