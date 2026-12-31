@echo off
set "PATH=C:\Windows\System32;C:\Windows;C:\Windows\System32\Wbem"
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /O2 /EHsc /std:c++20 /utf-8 /Foplugin\test\ plugin\test\guard_test.cpp /Fe:plugin\test\guard_test.exe >nul || exit /b 1
plugin\test\guard_test.exe
