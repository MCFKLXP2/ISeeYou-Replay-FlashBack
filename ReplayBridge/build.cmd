@echo off
setlocal
call "%RB_VC%" >nul || exit /b 1
set Z=vendor\zlib
set M=%Z%\contrib\minizip
set OPT=/nologo /O2 /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /DUNICODE /D_UNICODE /Fo:build\obj\ /I%Z% /I%M% /Ivendor\json /Isrc
echo 5%% Building zlib and MiniZip
cl %OPT% /c /MP /TC /W1 %Z%\*.c %M%\*.c || exit /b 1
echo 25%% Compiling ReplayBridge
set CPP=/std:c++20 /EHsc /W4 /permissive- /Zc:__cplusplus /bigobj
cl %OPT% %CPP% /MP /c src\*.cpp || exit /b 1
rc /nologo /fo build\obj\app.res src\app.rc || exit /b 1
link /nologo /opt:ref /opt:icf /manifest:no /subsystem:windows /out:dist\v2.3.0\ReplayBridge.exe build\obj\*.obj build\obj\app.res || exit /b 1
if "%RB_TEST%"=="no" goto finish
echo 80%% Testing item and world filters
for %%f in (world items) do (
 cl /nologo /O2 /MT /utf-8 %CPP% /DNOMINMAX /Isrc /Fo:build\%%f_test.obj /Fe:build\%%f_test.exe tests\%%f_test.cpp build\obj\items.obj build\obj\world.obj || exit /b 1
 build\%%f_test.exe || exit /b 1
)
:finish
echo 100%% ReplayBridge.exe
