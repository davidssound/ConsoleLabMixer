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

# ---- Les dues apps: el control (la interfície) i el motor (el so) ------------------------------------------------
# Console Lab Mixer (src/MixerMain.cpp): les pàgines, els diàlegs i els menús. Es connecta al motor per la xarxa (TCP;
# Link.h). Console Lab Mixer Motor (src/MotorMain.cpp): el xou, la targeta, els plugins, el MIDI i el timecode, la
# gravació. Les dues surten a la mateixa carpeta (el control troba el motor al costat i l'engega si cal).
# El control també porta el motor a dins (MotorServer.h), només per a les captures (--shot) i les proves.
function (clmixer_app target product bundle)
    juce_add_gui_app (${target}
        PRODUCT_NAME   "${product}"
        COMPANY_NAME   "DavidsSound"
        BUNDLE_ID      ${bundle}
        ICON_BIG       "${CMAKE_CURRENT_SOURCE_DIR}/resources/icona.png"      # (la fa resources/icona.py)
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "Console Lab Mixer fa servir les entrades de la targeta de so com a entrades del mesclador.")
    target_link_libraries (${target} PRIVATE CLMResources)
    target_include_directories (${target} PRIVATE core src ui)
    target_compile_definitions (${target} PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_AU=1
        JUCE_APPLICATION_NAME_STRING="${product}"
        JUCE_APPLICATION_VERSION_STRING="0.1.0"
        JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1   # (Mac: cada zona es pinta per separat; sense, macOS les
                                                               # ajunta i els mesuradors repinten totes les tires senceres)
        _USE_MATH_DEFINES)                                  # (M_PI a MSVC)
    if (WIN32)
        target_compile_definitions (${target} PRIVATE JUCE_ASIO=1)    # (JUCE 8 porta l'SDK d'ASIO)
        target_sources (${target} PRIVATE src/WinRealtime.cpp)       # (els fils de les tires: MMCSS)
        target_link_libraries (${target} PRIVATE avrt)
    endif()
    target_link_libraries (${target}
        PRIVATE
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_audio_devices
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
    # (les dues apps a la mateixa carpeta: ConsoleLabMixer_artefacts/<Debug|Release>)
    set_target_properties (${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ConsoleLabMixer_artefacts/$<CONFIG>")
endfunction()

juce_add_binary_data (CLMResources SOURCES resources/icona.png)          # (la icona, per a la pantalla de càrrega)
clmixer_app (ConsoleLabMixer "Console Lab Mixer" com.davidssound.consolelabmixer)
target_sources (ConsoleLabMixer PRIVATE src/MixerMain.cpp src/MultiCard.cpp ui/Graphs.cpp)
clmixer_app (ConsoleLabMixerMotor "Console Lab Mixer Motor" com.davidssound.consolelabmixer.motor)
target_sources (ConsoleLabMixerMotor PRIVATE src/MotorMain.cpp src/MultiCard.cpp ui/Graphs.cpp)
add_dependencies (ConsoleLabMixer ConsoleLabMixerMotor)                  # (compilar el control compila també el motor)

# ---- El plugin generador d'LTC (VST3, AU i app autònoma): plugins/ltcgen/ --------------
# En compilar-lo es copia a ~/Library/Audio/Plug-Ins (VST3 i Components). L'app autònoma: ConsoleLabMixer_artefacts/.../Standalone
option (CLMIXER_BUILD_PLUGINS "Compila el plugin generador d'LTC" ON)
if (CLMIXER_BUILD_PLUGINS)
    set (CLMIXER_COPY_PLUGIN FALSE)                     # (a Windows la carpeta de VST3 demana administrador)
    if (APPLE)
        set (CLMIXER_COPY_PLUGIN TRUE)
    endif()
    juce_add_plugin (CLMLtcGen
        PRODUCT_NAME              "CLM Generador LTC"
        COMPANY_NAME              "DavidsSound"
        BUNDLE_ID                 com.davidssound.clmltcgen
        PLUGIN_MANUFACTURER_CODE  Dvsd
        PLUGIN_CODE               Ltcg
        FORMATS                   VST3 AU Standalone
        IS_SYNTH                  FALSE
        NEEDS_MIDI_INPUT          FALSE
        NEEDS_MIDI_OUTPUT         FALSE
        IS_MIDI_EFFECT            FALSE
        VST3_CATEGORIES           Fx Tools Generator
        AU_MAIN_TYPE              kAudioUnitType_Effect
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "El Generador LTC obre la targeta de so (no fa servir el que hi entra)."
        COPY_PLUGIN_AFTER_BUILD   ${CLMIXER_COPY_PLUGIN})
    target_sources (CLMLtcGen PRIVATE plugins/ltcgen/LtcGen.cpp)
    target_include_directories (CLMLtcGen PRIVATE core ui)
    target_compile_definitions (CLMLtcGen PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries (CLMLtcGen
        PRIVATE
            juce::juce_audio_utils
            juce::juce_audio_processors
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# ---- Proves del nucli (sense JUCE): des de tests/ ------------------------------
option (CLMIXER_BUILD_TESTS "Compila les proves del nucli" ON)
if (CLMIXER_BUILD_TESTS)
    add_executable (mixer_tests tests/mixer_tests.cpp)
    target_include_directories (mixer_tests PRIVATE core)
    target_compile_definitions (mixer_tests PRIVATE _USE_MATH_DEFINES)
    enable_testing()
    add_test (NAME mixer_tests COMMAND mixer_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/tests)
endif()

# ---- La xarxa d'àudio (xarxa/, només Mac): el driver, l'eina clmxarxa i les proves --------------------------------
# El driver (ConsoleLabXarxa.driver, un AudioServerPlugIn de CoreAudio) surt al costat de les apps i s'instal·la amb
# tools/instal_xarxa.sh (demana la contrasenya d'administrador). Sense JUCE.
if (APPLE)
    add_library (ConsoleLabXarxa MODULE xarxa/XarxaDriver.cpp)
    set_target_properties (ConsoleLabXarxa PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION driver
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/xarxa/Info.plist"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ConsoleLabMixer_artefacts/$<CONFIG>"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.davidssound.consolelabmixer.xarxa)
    target_link_libraries (ConsoleLabXarxa PRIVATE "-framework CoreAudio" "-framework CoreFoundation")

    add_executable (clmxarxa xarxa/clmxarxa.cpp)
    target_link_libraries (clmxarxa PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
    set_target_properties (clmxarxa PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ConsoleLabMixer_artefacts/$<CONFIG>")

    # El gestor (Console Lab Xarxa.app): la matriu. És l'app que obre "Configura..." a Configuració d'Àudio MIDI
    juce_add_gui_app (ConsoleLabXarxaGestor
        PRODUCT_NAME   "Console Lab Xarxa"
        COMPANY_NAME   "DavidsSound"
        BUNDLE_ID      com.davidssound.consolelabmixer.gestorxarxa
        ICON_BIG       "${CMAKE_CURRENT_SOURCE_DIR}/resources/icona.png")
    target_sources (ConsoleLabXarxaGestor PRIVATE xarxa/gestor/GestorMain.cpp)
    target_include_directories (ConsoleLabXarxaGestor PRIVATE ui xarxa)
    target_compile_definitions (ConsoleLabXarxaGestor PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_APPLICATION_NAME_STRING="Console Lab Xarxa"
        JUCE_APPLICATION_VERSION_STRING="0.1.0")
    target_link_libraries (ConsoleLabXarxaGestor
        PRIVATE
            juce::juce_gui_basics
            "-framework CoreAudio"
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
    set_target_properties (ConsoleLabXarxaGestor PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ConsoleLabMixer_artefacts/$<CONFIG>")

    # El servei de les targetes (Console Lab Xarxa Servei.app, sense finestra): l'engega el launchd en entrar
    add_executable (ConsoleLabXarxaServei MACOSX_BUNDLE xarxa/servei/ServeiMain.cpp)
    set_target_properties (ConsoleLabXarxaServei PROPERTIES
        OUTPUT_NAME "Console Lab Xarxa Servei"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/xarxa/servei/Info.plist"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ConsoleLabMixer_artefacts/$<CONFIG>"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.davidssound.consolelabmixer.xarxaservei)
    target_link_libraries (ConsoleLabXarxaServei PRIVATE "-framework CoreAudio" "-framework CoreFoundation")

    if (CLMIXER_BUILD_TESTS)
        add_executable (xarxa_tests tests/xarxa_tests.cpp xarxa/XarxaDriver.cpp)        # (el driver, compilat a dins)
        target_compile_definitions (xarxa_tests PRIVATE XARXA_TESTS=1)
        target_link_libraries (xarxa_tests PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
        add_test (NAME xarxa_tests COMMAND xarxa_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    endif()
endif()

# ---- MSVC: les fonts són UTF-8 (sense /utf-8, U ("...") rep els accents malmesos) i MixerMain.cpp és gran (/bigobj)
if (MSVC)
    foreach (t ConsoleLabMixer ConsoleLabMixerMotor CLMLtcGen mixer_tests)
        if (TARGET ${t})
            target_compile_options (${t} PRIVATE /utf-8 /bigobj)
        endif()
    endforeach()
endif()

# ---- El nostre codi, optimitzat també en Debug --------------------------------
# El so és tot als nostres fitxers (el motor són capçaleres). Sense optimitzar (Debug: -O0) fa ~5 vegades més feina i
# a 96 kHz no arriba a temps. Les opcions dels fitxers van després de les del target (les de JUCE posen -O0 en Debug), i
# guanyen. En Release no canvia res. Per depurar pas a pas: -DCLMIXER_FAST_DEBUG=OFF. (No a MSVC: /O2 i /RTC1.)
option (CLMIXER_FAST_DEBUG "Compila el nostre codi optimitzat també en Debug" ON)
if (CLMIXER_FAST_DEBUG AND NOT MSVC)
    file (GLOB CLMIXER_OUR_SOURCES CONFIGURE_DEPENDS src/*.cpp ui/*.cpp tests/*.cpp plugins/*/*.cpp xarxa/*.cpp xarxa/*/*.cpp)
    set_source_files_properties (${CLMIXER_OUR_SOURCES} PROPERTIES COMPILE_OPTIONS "-O3")
    # JUCE també (-O2): la interfície és quasi tota codi de JUCE (dibuixar, el text), i a -O0 va unes 3 vegades més lenta
    file (GLOB CLMIXER_JUCE_SOURCES CONFIGURE_DEPENDS "${JUCE_MODULES_DIR}/*/juce_*.cpp" "${JUCE_MODULES_DIR}/*/juce_*.mm")
    set_source_files_properties (${CLMIXER_JUCE_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2")
endif()
