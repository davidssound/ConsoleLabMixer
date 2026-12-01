#!/bin/zsh
# instal_xarxa.sh - Instal·la la xarxa d'àudio: el driver (ConsoleLabXarxa.driver, a /Library/Audio/Plug-Ins/HAL) i el
# servei de les targetes (Console Lab Xarxa Servei.app, que el launchd engega en entrar i torna a engegar si cau), i
# reinicia el CoreAudio: totes les apps perden el so uns segons. Demana la contrasenya d'administrador (pel driver).
#   tools/instal_xarxa.sh            el de Debug (cmake --build build)
#   tools/instal_xarxa.sh Release    el de Release
#   tools/instal_xarxa.sh --treu     ho desinstal·la (la configuració queda desada al CoreAudio)
# També posa l'eina clmxarxa a /usr/local/bin (un enllaç a la de build/), perquè funcioni des de qualsevol carpeta. El
# servei es queda on és (a build/): si es recompila, el launchd ja engega el nou (tools/instal_xarxa.sh el reinicia).
set -e
cd "$(dirname "$0")/.."
DEST=/Library/Audio/Plug-Ins/HAL/ConsoleLabXarxa.driver
LABEL=com.davidssound.consolelabmixer.xarxaservei
AGENT="$HOME/Library/LaunchAgents/$LABEL.plist"
launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null || true
if [[ "$1" == "--treu" ]]; then
    rm -f "$AGENT"
    sudo rm -rf "$DEST"
    sudo rm -f /usr/local/bin/clmxarxa
    echo "Driver i servei trets."
else
    OUT="build/ConsoleLabMixer_artefacts/${1:-Debug}"
    SRC="$OUT/ConsoleLabXarxa.driver"
    SERVEI="$PWD/$OUT/Console Lab Xarxa Servei.app/Contents/MacOS/Console Lab Xarxa Servei"
    if [[ ! -d "$SRC" || ! -x "$SERVEI" ]]; then
        echo "No trobo el driver o el servei a $OUT: compila'ls primer (cmake --build build)"
        exit 1
    fi
    sudo rm -rf "$DEST"
    sudo cp -R "$SRC" "$DEST"
    sudo chown -R root:wheel "$DEST"
    sudo mkdir -p /usr/local/bin
    sudo ln -sf "$PWD/$OUT/clmxarxa" /usr/local/bin/clmxarxa
    mkdir -p "$HOME/Library/LaunchAgents"
    cat > "$AGENT" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key>
    <string>$LABEL</string>
    <key>ProgramArguments</key>
    <array>
        <string>$SERVEI</string>
    </array>
    <key>RunAtLoad</key>
    <true/>
    <key>KeepAlive</key>
    <true/>
    <key>ProcessType</key>
    <string>Interactive</string>
</dict>
</plist>
EOF
    echo "Driver instal·lat (i l'eina clmxarxa, a /usr/local/bin)."
fi
sudo killall coreaudiod
echo "El CoreAudio torna a engegar sol (uns segons)."
if [[ "$1" != "--treu" ]]; then
    sleep 2
    launchctl bootstrap "gui/$(id -u)" "$AGENT"
    echo "Servei de les targetes engegat (s'engegarà sol cada vegada que entris)."
fi
