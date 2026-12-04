@echo off
rem The game with the new Direct3D 11 renderer (work in progress: docs\RENDERER-D3D11.md).
rem This copy only; the installation in wo-beta-mod is not touched.
set WO4K_RENDERER=d3d11
cd /d "%~dp0"
start "" Play.exe %*
