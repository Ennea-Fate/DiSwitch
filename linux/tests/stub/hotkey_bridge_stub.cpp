// Windows-only stand-in used to syntax-check main.cpp outside Linux.
// It mirrors the non-KDE behaviour of the real bridge: no system hotkey,
// the key is only remembered in memory.
#include "hotkey_bridge.h"

struct GlobalHotkey::Private {
    bool available = false;
    QKeySequence bound;
};

GlobalHotkey::GlobalHotkey(QObject *, const QString &, const QString &,
                           std::function<void()> onTriggered)
    : d(new Private) {
    Q_UNUSED(onTriggered);
}

GlobalHotkey::~GlobalHotkey() {
    delete d;
}

bool GlobalHotkey::available() const {
    return d->available;
}

bool GlobalHotkey::bind(const QKeySequence &key) {
    if (key.isEmpty()) return false;
    d->bound = key;
    return true;
}

QKeySequence GlobalHotkey::current() const {
    return d->bound;
}
