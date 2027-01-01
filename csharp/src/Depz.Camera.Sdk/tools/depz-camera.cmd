@echo off
rem SPDX-License-Identifier: Apache-2.0
rem Prepares and checks this computer for DEPZ cameras: depz-camera.cmd check
set "DEPZ_RID=win-x64"
if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" if exist "%~dp0..\runtimes\win-arm64\native\depz-camera.exe" set "DEPZ_RID=win-arm64"
set "DEPZ_CAMERA_COMMAND=%~0"
rem a path with a space is typed in quotes
if not "%DEPZ_CAMERA_COMMAND: =%"=="%DEPZ_CAMERA_COMMAND%" set DEPZ_CAMERA_COMMAND="%DEPZ_CAMERA_COMMAND%"
"%~dp0..\runtimes\%DEPZ_RID%\native\depz-camera.exe" %*
