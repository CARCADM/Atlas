@echo off
setlocal
set "WORKSPACE=%~1"
if not defined WORKSPACE set "WORKSPACE=project"

call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b %errorlevel%
set "PATH=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

pushd "%~dp0" || exit /b 1
cmake -S "%WORKSPACE%" -B build/playground -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%CD%\SDK" || goto finish
cmake --build build/playground || goto finish
for %%D in (msvcp140.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll) do (
    cmake -E copy_if_different "Runtime/%%D" "build/playground/Release/%%D" || goto finish
)
echo Built "%CD%\build\playground\Release\Playground.exe"

:finish
set "BUILD_RESULT=%errorlevel%"
popd
exit /b %BUILD_RESULT%
