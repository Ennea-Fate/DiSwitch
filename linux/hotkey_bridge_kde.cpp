#include "hotkey_bridge.h"

#include <KGlobalAccel>
#include <QAction>
#include <QCoreApplication>

namespace {

bool isKdeSession() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"), Qt::CaseInsensitive)
        || qEnvironmentVariableIsSet("KDE_FULL_SESSION");
}

} // namespace

struct GlobalHotkey::Private {
    QAction *action = nullptr;
    bool available = false;
    QKeySequence bound;
};

GlobalHotkey::GlobalHotkey(QObject *owner, const QString &actionId, const QString &displayName,
                           std::function<void()> onTriggered)
    : d(new Private) {
    d->available = isKdeSession();
    d->action = new QAction(displayName, owner);
    d->action->setObjectName(actionId);
    // KGlobalAccel keeps shortcuts under <component>/<action>; the component is
    // QCoreApplication::applicationName() ("diswitch") unless overridden here.
    d->action->setProperty("componentName", QStringLiteral("diswitch"));
    d->action->setProperty("componentDisplayName", QStringLiteral("DiSwitch"));
    QObject::connect(d->action, &QAction::triggered, owner,
                     [callback = std::move(onTriggered)] { callback(); });
}

GlobalHotkey::~GlobalHotkey() {
    delete d;
}

bool GlobalHotkey::available() const {
    return d->available;
}

bool GlobalHotkey::bind(const QKeySequence &key) {
    if (key.isEmpty()) return false;
    if (!d->available || !d->action) {
        // No KGlobalAccel in this session; the key is recorded for `diswitch --switch`.
        d->bound = key;
        return true;
    }

    const QList<QKeySequence> keys{key};
    // NoAutoloading: our settings.json is the source of truth, so always apply
    // the key explicitly and persist it into kglobalshortcutsrc.
    KGlobalAccel::self()->setDefaultShortcut(d->action, keys, KGlobalAccel::NoAutoloading);
    KGlobalAccel::self()->setShortcut(d->action, keys, KGlobalAccel::NoAutoloading);
    const QList<QKeySequence> active = KGlobalAccel::self()->shortcut(d->action);
    if (!active.contains(key)) {
        // The key is taken by another component or rejected: put our previous key back.
        if (!d->bound.isEmpty()) {
            const QList<QKeySequence> previous{d->bound};
            KGlobalAccel::self()->setDefaultShortcut(d->action, previous, KGlobalAccel::NoAutoloading);
            KGlobalAccel::self()->setShortcut(d->action, previous, KGlobalAccel::NoAutoloading);
        }
        return false;
    }
    d->bound = key;
    return true;
}

QKeySequence GlobalHotkey::current() const {
    return d->bound;
}
