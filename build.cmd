@echo off
rem one command. no cmake, no msbuild, no 4 GB visual studio install.
rem expects fasm in tools\fasm (see README). put it there yourself, you're an adult.
set INCLUDE=%~dp0tools\fasm\INCLUDE
"%~dp0tools\fasm\FASM.EXE" "%~dp0tm.asm" "%~dp0tm.exe"
