cmake_minimum_required (VERSION 3.22)
project (ConsoleLabMixer VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

if (APPLE)
    # Binari universal (Apple Silicon + Intel) i compatible amb macOS 11 o superior
    set (CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

# ---- JUCE ---------------------------------------------------------------------
# Si ja tens JUCE descarregat:  cmake -B build -DJUCE_DIR=/camí/a/JUCE
set (JUCE_DIR "" CACHE PATH "Carpeta local de JUCE (opcional)")
if (JUCE_DIR)
    add_subdirectory ("${JUCE_DIR}" JUCE)
else()
    include (FetchContent)
    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.13
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable (JUCE)
endif()

# ---- L'app ----------------------------------------------------------------------
juce_add_gui_app (ConsoleLabMixer
    PRODUCT_NAME   "Console Lab Mixer"
    COMPANY_NAME   "DavidsSound"
    BUNDLE_ID      com.davidssound.consolelabmixer
    ICON_BIG       "${CMAKE_CURRENT_SOURCE_DIR}/resources/icona.png"      # (la fa resources/icona.py)
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Console Lab Mixer fa servir les entrades de la targeta de so com a entrades del mesclador.")
target_sources (ConsoleLabMixer PRIVATE src/MixerMain.cpp src/MultiCard.cpp ui/Graphs.cpp)
target_include_directories (ConsoleLabMixer PRIVATE core src ui)
target_compile_definitions (ConsoleLabMixer PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=1
    JUCE_APPLICATION_NAME_STRING="Console Lab Mixer"
    JUCE_APPLICATION_VERSION_STRING="0.1.0")
target_link_libraries (ConsoleLabMixer
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_devices
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Proves del nucli (sense JUCE): des de tests/ ------------------------------
option (CLMIXER_BUILD_TESTS "Compila les proves del nucli" ON)
if (CLMIXER_BUILD_TESTS)
    add_executable (mixer_tests tests/mixer_tests.cpp)
    target_include_directories (mixer_tests PRIVATE core)
    target_compile_definitions (mixer_tests PRIVATE _USE_MATH_DEFINES)
    enable_testing()
    add_test (NAME mixer_tests COMMAND mixer_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/tests)
endif()

# ---- El nostre codi, optimitzat també en Debug --------------------------------
# El so és tot als nostres fitxers (el motor són capçaleres). Sense optimitzar (Debug: -O0) fa ~5 vegades més feina i
# a 96 kHz no arriba a temps. Les opcions dels fitxers van després de les del target (les de JUCE posen -O0 en Debug), i
# guanyen. En Release no canvia res. Per depurar pas a pas: -DCLMIXER_FAST_DEBUG=OFF. (No a MSVC: /O2 i /RTC1.)
option (CLMIXER_FAST_DEBUG "Compila el nostre codi optimitzat també en Debug" ON)
if (CLMIXER_FAST_DEBUG AND NOT MSVC)
    file (GLOB CLMIXER_OUR_SOURCES CONFIGURE_DEPENDS src/*.cpp ui/*.cpp tests/*.cpp)
    set_source_files_properties (${CLMIXER_OUR_SOURCES} PROPERTIES COMPILE_OPTIONS "-O3")
endif()
