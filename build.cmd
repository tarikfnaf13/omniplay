@echo off
rem NOTE: the CMake cache was created on a mapped drive (the path has an o-umlaut). Before building run:  subst O: "<this folder>"  and start this script as  cmd /c "cd /d O: && call O:build.cmd"
rem Builds OmniPlay Native (Release) and runs the tests. Needs Visual Studio (C++), CMake and Ninja.
rem vcvars64.bat chokes on some PATH entries (parentheses), so it runs with a minimal PATH; CMake and
rem Ninja are found with "where" first and added back afterwards.
setlocal
for /f "delims=" %%i in ('where cmake') do if not defined CMAKE_DIR set "CMAKE_DIR=%%~dpi"
for /f "delims=" %%i in ('where ninja') do if not defined NINJA_DIR set "NINJA_DIR=%%~dpi"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
"%VSWHERE%" -latest -products * -property installationPath > "%TEMP%\omniplay-vs.txt"
set /p VS=<"%TEMP%\omniplay-vs.txt"
set "PATH=%SystemRoot%\system32;%SystemRoot%;%SystemRoot%\System32\WindowsPowerShell\v1.0"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%PATH%;%CMAKE_DIR%;%NINJA_DIR%"
cd /d "%~dp0"
cmake --preset windows-release %CMAKE_FRESH% || exit /b 1
cmake --build --preset windows-release || exit /b 1
build\release\bin\omniplay_tests.exe
