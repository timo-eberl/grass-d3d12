@echo off
setlocal

:: Compile the shaders into headers for easy inclusion
dxc -T vs_6_5 -E vs_main -Fh vs_main.h shaders.hlsl -O3
dxc -T gs_6_5 -E gs_main -Fh gs_main.h shaders.hlsl -O3
dxc -T ms_6_5 -E ms_main -Fh ms_main.h shaders.hlsl -O3
dxc -T ps_6_5 -E ps_main -Fh ps_main.h shaders.hlsl -O3

:: Compile the C++ application
cl /W3 /WX- /std:c++17 /EHsc /MD /Zi main.cpp /link d3d12.lib dxgi.lib user32.lib /out:grass_bench.exe

endlocal
