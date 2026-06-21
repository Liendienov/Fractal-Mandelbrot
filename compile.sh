g++ -std=c++23 -O2 mandelbrot_interactive.cpp -o mandelbrot.exe \
    -static-libgcc -static-libstdc++ -s \
    -lvulkan-1 \
    -lglfw3 \
    -lgdi32 -lopengl32 -luser32 -lkernel32 -lwinmm -lgdiplus -limm32 \
    -lole32 -loleaut32 -lshell32 -lshlwapi -lversion -lws2_32 -ladvapi32