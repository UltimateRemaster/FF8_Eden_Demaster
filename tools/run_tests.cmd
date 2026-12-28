@echo off
setlocal

rem ============================================================
rem BUILD AND RUN THE DEMASTER'S TESTS (X86, NO GL, NO GAME)
rem The pure logic and the game's files by name always; the file open bridges in the engine's own routines when the game's DLLs are found (GAME_DIR,
rem or the game folder this repository sits in); the extension API of the built DLL when
rem .build\eden\out\FFVIII_EDEN_DEMASTER.dll exists (tools\build_dll.cmd). Output and scratch files stay under
rem .build\tests of this repository.
rem ============================================================
set "REPOSITORY=%~dp0.."
set "OUTPUT=%~dp0..\.build\tests"
set "DLL=%~dp0..\.build\eden\out\FFVIII_EDEN_DEMASTER.dll"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
for /f "usebackq delims=" %%P in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSPATH=%%P"
if not defined VSPATH goto no_vswhere
call "%VSPATH%\Common7\Tools\VsDevCmd.bat" -arch=x86 -no_logo >nul
if errorlevel 1 goto no_vswhere
if not exist "%OUTPUT%" mkdir "%OUTPUT%"

cl /nologo /std:c++20 /EHsc /W4 /permissive- /MT /Fo"%OUTPUT%\\" /Fe"%OUTPUT%\demaster_logic_tests.exe" "%REPOSITORY%\tests\demaster_logic_tests.cpp" "%REPOSITORY%\ff8_demaster\game_files.cpp" >"%OUTPUT%\build.log" 2>&1
if errorlevel 1 goto build_failed
"%OUTPUT%\demaster_logic_tests.exe" "%OUTPUT%\scratch"
if errorlevel 1 exit /b 1

cl /nologo /std:c++20 /EHsc /W4 /permissive- /MT /Fo"%OUTPUT%\\" /Fe"%OUTPUT%\game_files_tests.exe" "%REPOSITORY%\tests\game_files_tests.cpp" "%REPOSITORY%\ff8_demaster\game_files.cpp" >"%OUTPUT%\build.log" 2>&1
if errorlevel 1 goto build_failed
"%OUTPUT%\game_files_tests.exe" "%OUTPUT%\scratch"
if errorlevel 1 exit /b 1

set "VENDOR=%REPOSITORY%\ff8_demaster\vendor"
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /W4 /permissive- /MT /O2 /DNDEBUG /DNOMINMAX /DBX_CONFIG_DEBUG=0 /external:W0 /external:I"%VENDOR%\include" /external:I"%VENDOR%\include\compat\msvc" /Fo"%OUTPUT%\\" /Fe"%OUTPUT%\direct_image_tests.exe" "%REPOSITORY%\tests\direct_image_tests.cpp" /link /LIBPATH:"%VENDOR%\lib\bgfx" bimg_decodeRelease.lib bimgRelease.lib bxRelease.lib psapi.lib >"%OUTPUT%\build.log" 2>&1
if errorlevel 1 goto build_failed
"%OUTPUT%\direct_image_tests.exe"
if errorlevel 1 exit /b 1

if not defined GAME_DIR set "GAME_DIR=%~dp0..\..\.."
if not exist "%GAME_DIR%\FFVIII_EFIGS.dll" goto no_efigs
cl /nologo /std:c++20 /EHsc /W4 /permissive- /MT /O2 /Fo"%OUTPUT%\\" /Fe"%OUTPUT%\engine_file_open_tests.exe" "%REPOSITORY%\tests\engine_file_open_tests.cpp" "%REPOSITORY%\ff8_demaster\game_files.cpp" >"%OUTPUT%\build-file-open.log" 2>&1
if errorlevel 1 goto build_file_open_failed
"%OUTPUT%\engine_file_open_tests.exe" "%GAME_DIR%\FFVIII_EFIGS.dll" "%OUTPUT%\scratch-efigs"
if errorlevel 1 exit /b 1
goto efigs_done
:no_efigs
echo SKIP file open, EFIGS: no FFVIII_EFIGS.dll in GAME_DIR
:efigs_done

if not exist "%GAME_DIR%\FFVIII_JP.dll" goto no_jp
cl /nologo /std:c++20 /EHsc /W4 /permissive- /MT /O2 /DJAPANESE_PATCH /Fo"%OUTPUT%\\" /Fe"%OUTPUT%\engine_file_open_tests_jp.exe" "%REPOSITORY%\tests\engine_file_open_tests.cpp" "%REPOSITORY%\ff8_demaster\game_files.cpp" >"%OUTPUT%\build-file-open.log" 2>&1
if errorlevel 1 goto build_file_open_failed
"%OUTPUT%\engine_file_open_tests_jp.exe" "%GAME_DIR%\FFVIII_JP.dll" "%OUTPUT%\scratch-jp"
if errorlevel 1 exit /b 1
goto jp_done
:no_jp
echo SKIP file open, JP: no FFVIII_JP.dll in GAME_DIR
:jp_done

if not exist "%DLL%" goto no_dll
cl /nologo /std:c++20 /EHsc /W4 /permissive- /MT /Fo"%OUTPUT%\\" /Fe"%OUTPUT%\demaster_extension_tests.exe" "%REPOSITORY%\tests\demaster_extension_tests.cpp" >"%OUTPUT%\build-extension.log" 2>&1
if errorlevel 1 goto build_extension_failed
"%OUTPUT%\demaster_extension_tests.exe" "%DLL%"
exit /b %errorlevel%

:no_dll
echo SKIP extension API: no built DLL at .build\eden\out (tools\build_dll.cmd)
exit /b 0

:build_failed
type "%OUTPUT%\build.log"
echo Build of the logic, game files or direct image tests failed.
exit /b 1

:build_file_open_failed
type "%OUTPUT%\build-file-open.log"
echo Build of the file open test failed.
exit /b 1

:build_extension_failed
type "%OUTPUT%\build-extension.log"
echo Build of the extension API test failed.
exit /b 1

:no_vswhere
echo Visual Studio with the x86 toolchain was not found.
exit /b 1
