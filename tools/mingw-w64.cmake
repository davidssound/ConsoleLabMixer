# mingw-w64.cmake - Compilar per a Windows des del Mac amb MinGW-w64 (brew install mingw-w64). Només el que no fa servir
# JUCE (JUCE 8 no accepta MinGW: "#error MinGW is not supported"): l'ASIO CLM, clmxarxa i les proves.
#   cmake -B build/win -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=tools/mingw-w64.cmake -DJUCE_DIR=build/_deps/juce-src -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/win -j 8 --target ConsoleLabXarxa clmxarxa xarxa_tests mixer_tests
# Els .exe i la .dll surten sense dependències de MinGW (-static): es poden copiar tal qual a un Windows.
# (Les apps i el que es dona es fan a Windows amb Visual Studio: vegeu el README.)
set (CMAKE_SYSTEM_NAME Windows)
set (CMAKE_SYSTEM_PROCESSOR x86_64)
set (CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set (CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
set (CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set (CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set (CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set (CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set (CMAKE_EXE_LINKER_FLAGS_INIT "-static")
set (CMAKE_SHARED_LINKER_FLAGS_INIT "-static")
set (CMAKE_MODULE_LINKER_FLAGS_INIT "-static")
