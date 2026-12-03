# clang-cl-win.cmake - Compilar les apps per a Windows (x64) des del Mac amb clang-cl (el compilador de LLVM que fa
# com el de Visual Studio): per veure que compila, no es pot executar. Les capçaleres i les biblioteques de Windows
# (el Windows SDK i el runtime de C++ de Visual Studio) les baixa xwin (cal acceptar la llicència de Microsoft):
#   brew install llvm lld xwin
#   xwin --accept-license splat --output ~/.xwin
#   cmake -B build/winclang -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=tools/clang-cl-win.cmake -DJUCE_DIR=build/_deps/juce-src -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/winclang -j 8 --target ConsoleLabMixer
# (clang-cl s'assembla molt a MSVC, però no és igual: el que hi compila gairebé sempre compila amb Visual Studio.)
# (JUCE fa el seu juceaide per al Mac, amb el compilador del Mac: no passa per aquí.)
set (CMAKE_SYSTEM_NAME Windows)
set (CMAKE_SYSTEM_VERSION 10.0)
set (CMAKE_SYSTEM_PROCESSOR AMD64)

set (CLM_LLVM "/opt/homebrew/opt/llvm/bin")
set (CLM_LLD "/opt/homebrew/opt/lld/bin")
set (CLM_XWIN "$ENV{HOME}/.xwin")
if (DEFINED ENV{XWIN_DIR})
    set (CLM_XWIN "$ENV{XWIN_DIR}")
endif()

set (CMAKE_C_COMPILER "${CLM_LLVM}/clang-cl")
set (CMAKE_CXX_COMPILER "${CLM_LLVM}/clang-cl")
set (CMAKE_C_COMPILER_TARGET x86_64-pc-windows-msvc)
set (CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)
set (CMAKE_LINKER "${CLM_LLD}/lld-link")
set (CMAKE_AR "${CLM_LLVM}/llvm-lib")
set (CMAKE_RC_COMPILER "${CLM_LLVM}/llvm-rc")
set (CMAKE_MT "${CLM_LLVM}/llvm-mt")

# Les capçaleres de Windows, com a capçaleres del sistema (/imsvc: sense els avisos de dins)
set (clm_inc "")
foreach (d crt/include sdk/include/ucrt sdk/include/um sdk/include/shared sdk/include/winrt)
    string (APPEND clm_inc " /imsvc \"${CLM_XWIN}/${d}\"")
endforeach()
set (CMAKE_C_FLAGS_INIT "--target=x86_64-pc-windows-msvc${clm_inc}")
set (CMAKE_CXX_FLAGS_INIT "--target=x86_64-pc-windows-msvc${clm_inc}")
# (llvm-rc: els .rc fan #include <windows.h>)
set (CMAKE_RC_FLAGS_INIT "/I \"${CLM_XWIN}/crt/include\" /I \"${CLM_XWIN}/sdk/include/ucrt\" /I \"${CLM_XWIN}/sdk/include/um\" /I \"${CLM_XWIN}/sdk/include/shared\"")

set (clm_lib "/libpath:\"${CLM_XWIN}/crt/lib/x86_64\" /libpath:\"${CLM_XWIN}/sdk/lib/um/x86_64\" /libpath:\"${CLM_XWIN}/sdk/lib/ucrt/x86_64\"")
set (CMAKE_EXE_LINKER_FLAGS_INIT "${clm_lib}")
set (CMAKE_SHARED_LINKER_FLAGS_INIT "${clm_lib}")
set (CMAKE_MODULE_LINKER_FLAGS_INIT "${clm_lib}")

# (xwin no baixa les biblioteques de Debug si no es demana amb --include-debug-libs: les proves de CMake, en Release)
set (CMAKE_TRY_COMPILE_CONFIGURATION Release)

set (CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set (CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set (CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
