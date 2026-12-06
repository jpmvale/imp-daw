#!/bin/sh
# Instala o Imp para o seu usuário: aparece no menu de aplicativos, com ícone.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$HOME/.local/bin" "$HOME/.local/share/applications" "$HOME/.local/share/icons/hicolor/256x256/apps"
cp "$here/Imp" "$HOME/.local/bin/Imp"
cp "$here/imp.png" "$HOME/.local/share/icons/hicolor/256x256/apps/imp.png"
sed "s|^Exec=Imp|Exec=$HOME/.local/bin/Imp|" "$here/imp.desktop" > "$HOME/.local/share/applications/imp.desktop"
command -v update-desktop-database >/dev/null && update-desktop-database "$HOME/.local/share/applications" || true
echo "Imp instalado. Procure por Imp no menu de aplicativos."
