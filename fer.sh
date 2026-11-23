# Compila de zero (Xcode). Després: build/ConsoleLabMixer_artefacts/Debug/Console Lab Mixer.app
rm -rf build
cmake -B build -G Xcode
cmake --build build
