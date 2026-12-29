#pragma once

#include <QKeySequence>
#include <QString>

#include <functional>

class QObject;

// Global hotkey backend. KDE Plasma (X11 and Wayland) binds the shortcut through
// KGlobalAccel. On other desktops available() is false: DiSwitch keeps the
// recorded key in its settings, while the desktop shortcut runs `diswitch --switch`.
class GlobalHotkey {
public:
    GlobalHotkey(QObject *owner, const QString &actionId, const QString &displayName,
                 std::function<void()> onTriggered);
    ~GlobalHotkey();
    GlobalHotkey(const GlobalHotkey &) = delete;
    GlobalHotkey &operator=(const GlobalHotkey &) = delete;

    bool available() const;
    // Returns false when the key is occupied or rejected by the system.
    bool bind(const QKeySequence &key);
    QKeySequence current() const;

private:
    struct Private;
    Private *d = nullptr;
};
