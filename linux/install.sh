#!/usr/bin/env bash
# Builds DiSwitch and installs it for the current user:
#   ~/.local/bin/diswitch
#   ~/.local/share/applications/diswitch.desktop
#   ~/.local/share/icons/hicolor/scalable/apps/diswitch.svg
#   ~/.config/autostart/diswitch.desktop   (runs `diswitch` without arguments)
set -euo pipefail

SOURCE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${DISWITCH_BUILD_DIR:-$SOURCE_DIR/build}"
PREFIX="$HOME/.local"
BIN_DIR="$PREFIX/bin"
APP_DIR="$PREFIX/share/applications"
ICON_DIR="$PREFIX/share/icons/hicolor/scalable/apps"
AUTOSTART_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"

missing=()
for tool in cmake c++ make; do
    command -v "$tool" >/dev/null 2>&1 || missing+=("$tool")
done
if ((${#missing[@]} > 0)); then
    echo "Не найдены инструменты: ${missing[*]}" >&2
    echo "Установите зависимости (Nobara/Fedora):" >&2
    echo "  sudo dnf install gcc-c++ cmake make qt6-qtbase-devel qt6-qttools-devel qt6-qtwayland kf6-kglobalaccel-devel ddcutil" >&2
    exit 1
fi
if ! command -v ddcutil >/dev/null 2>&1; then
    echo "Предупреждение: ddcutil не найден. Установите: sudo dnf install ddcutil" >&2
fi

cmake -S "$SOURCE_DIR" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$BUILD_DIR" --parallel "$(nproc 2>/dev/null || echo 2)"

install -Dm755 "$BUILD_DIR/diswitch" "$BIN_DIR/diswitch"

render() {
    local template
    template="$(<"$1")"
    printf '%s\n' "${template//@DISWITCH_BIN@/$BIN_DIR/diswitch}"
}

mkdir -p "$APP_DIR" "$ICON_DIR" "$AUTOSTART_DIR"
render "$SOURCE_DIR/packaging/diswitch.desktop.in" > "$APP_DIR/diswitch.desktop"
chmod 644 "$APP_DIR/diswitch.desktop"
render "$SOURCE_DIR/packaging/diswitch-autostart.desktop.in" > "$AUTOSTART_DIR/diswitch.desktop"
chmod 644 "$AUTOSTART_DIR/diswitch.desktop"
install -Dm644 "$SOURCE_DIR/packaging/diswitch.svg" "$ICON_DIR/diswitch.svg"

# Best-effort cache refresh so the launcher icon and menu entry appear immediately.
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t "$PREFIX/share/icons/hicolor" >/dev/null 2>&1 || true
fi

echo
echo "DiSwitch установлен: $BIN_DIR/diswitch"
echo "Автозапуск:        $AUTOSTART_DIR/diswitch.desktop"
echo "Настройки:         $BIN_DIR/diswitch --settings"
case ":${PATH:-}:" in
    *":$BIN_DIR:"*) ;;
    *) echo "Совет: добавьте $BIN_DIR в PATH (например, в ~/.bashrc), чтобы работала команда diswitch." ;;
esac
