#include "language.h"
#include <QCoreApplication>
#include "ddcutil.h"
#include "hotkey_bridge.h"
#include "logic.h"
#include "settings.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QPalette>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>

#include <cstdio>
#include <functional>
#include <optional>
#include <utility>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#ifndef DISWITCH_VERSION
#define DISWITCH_VERSION "1.2.0"
#endif

namespace {

using namespace diswitch;

constexpr auto TrayTip = "DiSwitch";

QString instanceName() {
#ifdef Q_OS_UNIX
    return QStringLiteral("diswitch-%1").arg(static_cast<qulonglong>(::getuid()));
#else
    return QStringLiteral("diswitch");
#endif
}

// Same look as the Windows build's icon, drawn in code so the executable does
// not depend on an icon theme being present.
QIcon appIcon() {
    QIcon result;
    for (const int size : {16, 20, 24, 32, 48, 64}) {
        QPixmap image(size, size);
        image.fill(Qt::transparent);
        QPainter paint(&image);
        paint.setRenderHint(QPainter::Antialiasing);
        paint.scale(size / 32.0, size / 32.0);
        paint.setPen(Qt::NoPen);
        paint.setBrush(QColor("#1a1725"));
        paint.drawRoundedRect(QRectF(1, 1, 30, 30), 7, 7);
        paint.setPen(QPen(QColor("#ec82ff"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        paint.drawPolyline(QPolygonF{{7, 11}, {24, 11}, {20, 7}});
        paint.drawLine(QPointF(24, 11), QPointF(20, 15));
        paint.setPen(QPen(QColor("#93dfff"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        paint.drawPolyline(QPolygonF{{25, 21}, {8, 21}, {12, 17}});
        paint.drawLine(QPointF(8, 21), QPointF(12, 25));
        paint.end();
        result.addPixmap(image);
    }
    return result;
}

class AccentLine final : public QWidget {
public:
    AccentLine() { setFixedHeight(2); }

    void paintEvent(QPaintEvent *) override {
        QLinearGradient color(0, 0, width(), 0);
        color.setColorAt(0, QColor("#e46ef9"));
        color.setColorAt(0.52, QColor("#8b73fd"));
        color.setColorAt(1, QColor("#71e8ff"));
        QPainter(this).fillRect(rect(), color);
    }
};

class HotkeyEdit final : public QLineEdit {
public:
    HotkeyEdit() {
        setReadOnly(true);
        setAccessibleName(QCoreApplication::translate("DiSwitch", "Key or key combination"));
        setToolTip(QCoreApplication::translate("DiSwitch", "A single key will be captured system-wide."));
        setPlaceholderText(QCoreApplication::translate("DiSwitch", "No shortcut set"));
    }

    const QKeySequence &hotkey() const { return value; }
    bool isRecording() const { return recording; }

    void setHotkey(const QKeySequence &key) {
        recording = false;
        value = key;
        setPlaceholderText(QCoreApplication::translate("DiSwitch", "No shortcut set"));
        setText(key.isEmpty() ? QString() : key.toString(QKeySequence::NativeText));
        if (changed) changed();
    }

    void startRecording() {
        recording = true;
        setFocus(Qt::OtherFocusReason);
        clear();
        setPlaceholderText(QCoreApplication::translate("DiSwitch", "Press a key or shortcut"));
        if (changed) changed();
    }

    std::function<void()> changed;
    std::function<void(const QString &)> hint;

protected:
    bool event(QEvent *event) override {
        if (recording && event->type() == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        if (recording && event->type() == QEvent::KeyPress) {
            keyPressEvent(static_cast<QKeyEvent *>(event));
            return true;
        }
        return QLineEdit::event(event);
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (!recording) {
            QLineEdit::keyPressEvent(event);
            return;
        }
        event->accept();
        if (event->isAutoRepeat()) return;

        const int key = event->key();
        switch (key) {
        case 0:
        case Qt::Key_Shift:
        case Qt::Key_Control:
        case Qt::Key_Meta:
        case Qt::Key_Alt:
        case Qt::Key_AltGr:
        case Qt::Key_Super_L:
        case Qt::Key_Super_R:
        case Qt::Key_Hyper_L:
        case Qt::Key_Hyper_R:
        case Qt::Key_CapsLock:
        case Qt::Key_NumLock:
        case Qt::Key_ScrollLock:
            // Modifier alone is not a shortcut; keep waiting for the main key.
            return;
        default:
            break;
        }

        const QKeySequence sequence(event->keyCombination());
        const QString label = sequence.toString(QKeySequence::NativeText);
        if (label.isEmpty()) return;
        if (hint) hint({});
        setHotkey(sequence);
    }

    void focusOutEvent(QFocusEvent *event) override {
        if (recording && event->reason() != Qt::ActiveWindowFocusReason) setHotkey(value);
        QLineEdit::focusOutEvent(event);
    }

private:
    QKeySequence value;
    bool recording = false;
};

void replyText(QLocalSocket *socket, const QByteArray &text) {
    socket->write(text);
    socket->flush();
}

class TrayApp final : public QObject {
public:
    explicit TrayApp(QApplication &application)
        : app(application),
          hotkey(this, QStringLiteral("toggle"), QCoreApplication::translate("DiSwitch", "Switch input"),
                 [this] { hotkeyTriggered(); }) {
        pool.setMaxThreadCount(1);
        pool.setExpiryTimeout(1500);
        active = loadSettings();
        if (active && !active->ready()) {
            // Keep the old values for the dialog, but leave the hotkey unbound until two targets exist.
            draft = active;
            active.reset();
        }
        toggleAction = menu.addAction(QCoreApplication::translate("DiSwitch", "Switch input"), this,
                                      [this] { switchSignal(); });
        menu.addAction(QCoreApplication::translate("DiSwitch", "Settings"), this, [this] { openSettings(); });
        menu.addSeparator();
        menu.addAction(QCoreApplication::translate("DiSwitch", "Quit"), &app, &QApplication::quit);
        tray.setIcon(app.windowIcon());
        tray.setToolTip(QString::fromLatin1(TrayTip));
        tray.setContextMenu(&menu);
    }

    ~TrayApp() override {
        pool.waitForDone();
        tray.hide();
        delete dialog;
        dialog = nullptr;
    }

    // Registers the local socket used by `diswitch --settings` and `diswitch --switch`.
    bool listen() {
        server = new QLocalServer(this);
        // Socket is created in $XDG_RUNTIME_DIR (or /tmp) with owner-only access.
        server->setSocketOptions(QLocalServer::UserAccessOption);
        connect(server, &QLocalServer::newConnection, this, &TrayApp::acceptCommands);
        if (!server->listen(instanceName())) {
            delete server;
            server = nullptr;
            return false;
        }
        return true;
    }

    // Starts tray integration and applies the saved hotkey. Call after listen() succeeded.
    void start() {
        tray.show();
        updateAction();
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            std::fprintf(stderr, "%s\n", qPrintable(QCoreApplication::translate("DiSwitch", "DiSwitch: no system tray available. Use diswitch --settings and the shortcut.")));
        }
        if (!active) return;

        const QKeySequence saved = QKeySequence::fromString(active->hotkey, QKeySequence::PortableText);
        if (!hotkey.bind(saved)) {
            QMetaObject::invokeMethod(this, [this] {
                notify(QCoreApplication::translate("DiSwitch", "The saved shortcut is unavailable. Choose another in Settings."));
            }, Qt::QueuedConnection);
        }
    }

    // True when both targets are configured and the hotkey/menu can switch the input.
    bool configured() const { return active.has_value(); }

    void openSettings() {
        if (!dialog) createDialog();
        if (!dialog->isVisible()) {
            const Settings prefill = active ? *active : draft.value_or(Settings{});
            hotkeyEdit->setHotkey(QKeySequence::fromString(prefill.hotkey, QKeySequence::PortableText));
            detect(prefill.display, prefill.first, prefill.second);
        }
        dialog->showNormal();
        dialog->raise();
        dialog->activateWindow();
    }

private:
    void notify(const QString &message) {
        tray.showMessage(QString::fromLatin1(TrayTip), message, QSystemTrayIcon::Warning);
    }

    void updateAction() {
        toggleAction->setEnabled(active.has_value() && !switching);
    }

    void hotkeyTriggered() {
        if (dialog && dialog->isVisible() && hotkeyEdit->isRecording()) {
            // Do not fire while the user is re-recording the shortcut.
            hotkeyEdit->setHotkey(active ? QKeySequence::fromString(active->hotkey, QKeySequence::PortableText)
                                         : QKeySequence{});
        } else {
            switchSignal();
        }
    }

    void switchSignal() {
        if (!active || switching) return;
        switching = true;
        updateAction();
        const Settings settings = *active;
        pool.start([this, settings] {
            const ToggleResult result = toggleInput(settings);
            QMetaObject::invokeMethod(this, [this, result] {
                switching = false;
                updateAction();
                if (result.outcome == ToggleOutcome::Switched) return;
                if (result.outcome == ToggleOutcome::InvalidSettings) {
                    notify(QCoreApplication::translate("DiSwitch", "DiSwitch is not configured. Select a display and two inputs in Settings."));
                } else {
                    notify(toggleErrorText(result));
                }
            }, Qt::QueuedConnection);
        });
    }

    void acceptCommands() {
        while (QLocalSocket *socket = server->nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            if (!socket->canReadLine() && socket->bytesAvailable() == 0) socket->waitForReadyRead(500);
            const QString command = QString::fromUtf8(socket->readLine()).trimmed();
            handleCommand(socket, command);
        }
    }

    void handleCommand(QLocalSocket *socket, const QString &command) {
        if (command == QLatin1String("settings")) {
            openSettings();
            replyText(socket, "ok\n");
        } else if (command == QLatin1String("switch")) {
            if (!active) {
                replyText(socket, "error not-configured\n");
            } else if (switching) {
                replyText(socket, "error busy\n");
            } else {
                switchSignal();
                replyText(socket, "ok\n");
            }
        } else {
            replyText(socket, "error unknown-command\n");
        }
    }

    void createDialog() {
        dialog = new QDialog;
        dialog->setWindowTitle(QCoreApplication::translate("DiSwitch", "DiSwitch — Settings"));
        dialog->setMinimumWidth(490);

        auto *root = new QVBoxLayout(dialog);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);
        root->addWidget(new AccentLine);

        auto *content = new QWidget;
        auto *form = new QVBoxLayout(content);
        form->setContentsMargins(25, 22, 25, 22);
        form->setSpacing(9);
        root->addWidget(content);

        auto *header = new QHBoxLayout;
        auto *icon = new QLabel;
        icon->setPixmap(app.windowIcon().pixmap(QSize(38, 38), dialog->devicePixelRatioF()));
        auto *title = new QLabel(QStringLiteral("DiSwitch"));
        title->setObjectName(QStringLiteral("title"));
        header->setSpacing(11);
        header->addWidget(icon);
        header->addWidget(title, 1);
        form->addLayout(header);
        form->addSpacing(12);

        displayBox = new QComboBox;
        displayBox->setAccessibleName(QCoreApplication::translate("DiSwitch", "Display"));
        displayBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        displayBox->setMinimumContentsLength(18);
        detectButton = new QPushButton(QCoreApplication::translate("DiSwitch", "Detect"));
        detectButton->setToolTip(QCoreApplication::translate("DiSwitch", "Find displays that support input switching over DDC/CI"));
        auto *displayRow = new QHBoxLayout;
        displayRow->addWidget(displayBox, 1);
        displayRow->addWidget(detectButton);
        auto *displayLabel = new QLabel(QCoreApplication::translate("DiSwitch", "Display"));
        displayLabel->setBuddy(displayBox);
        form->addWidget(displayLabel);
        form->addLayout(displayRow);
        form->addSpacing(5);

        auto *sourcesLabel = new QLabel(QCoreApplication::translate("DiSwitch", "Target inputs"));
        form->addWidget(sourcesLabel);
        firstBox = new QComboBox;
        secondBox = new QComboBox;
        for (auto *box : {firstBox, secondBox}) {
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMinimumContentsLength(9);
        }
        firstBox->setAccessibleName(QCoreApplication::translate("DiSwitch", "Target input 1"));
        secondBox->setAccessibleName(QCoreApplication::translate("DiSwitch", "Target input 2"));
        auto *firstLabel = new QLabel(QCoreApplication::translate("DiSwitch", "Input 1"));
        firstLabel->setBuddy(firstBox);
        auto *secondLabel = new QLabel(QCoreApplication::translate("DiSwitch", "Input 2"));
        secondLabel->setBuddy(secondBox);
        auto *firstColumn = new QVBoxLayout;
        firstColumn->setSpacing(5);
        firstColumn->addWidget(firstLabel);
        firstColumn->addWidget(firstBox);
        auto *secondColumn = new QVBoxLayout;
        secondColumn->setSpacing(5);
        secondColumn->addWidget(secondLabel);
        secondColumn->addWidget(secondBox);
        auto *sourceRow = new QHBoxLayout;
        sourceRow->setSpacing(12);
        sourceRow->addLayout(firstColumn, 1);
        sourceRow->addLayout(secondColumn, 1);
        form->addLayout(sourceRow);
        auto *sourceHint = new QLabel(QCoreApplication::translate("DiSwitch", "Choose two different inputs. The shortcut switches to the other input."));
        sourceHint->setObjectName(QStringLiteral("hint"));
        sourceHint->setWordWrap(true);
        form->addWidget(sourceHint);
        form->addSpacing(5);

        hotkeyEdit = new HotkeyEdit;
        auto *hotkeyLabel = new QLabel(QCoreApplication::translate("DiSwitch", "Keyboard shortcut"));
        hotkeyLabel->setBuddy(hotkeyEdit);
        auto *recordButton = new QPushButton(QCoreApplication::translate("DiSwitch", "Record"));
        auto *keyRow = new QHBoxLayout;
        keyRow->addWidget(hotkeyEdit, 1);
        keyRow->addWidget(recordButton);
        form->addWidget(hotkeyLabel);
        form->addLayout(keyRow);
        form->addSpacing(7);

        status = new QLabel;
        status->setObjectName(QStringLiteral("status"));
        status->setWordWrap(true);
        status->setMinimumHeight(38);
        form->addWidget(status);

        auto *footer = new QHBoxLayout;
        footer->addStretch();
        saveButton = new QPushButton(QCoreApplication::translate("DiSwitch", "Save settings"));
        saveButton->setObjectName(QStringLiteral("save"));
        saveButton->setAutoDefault(false);
        footer->addWidget(saveButton);
        form->addLayout(footer);

        connect(detectButton, &QPushButton::clicked, this, [this] {
            const Settings current = pending();
            detect(current.display, current.first, current.second);
        });
        connect(displayBox, &QComboBox::currentIndexChanged, this, [this] { fillSources(0, 0); });
        connect(firstBox, &QComboBox::currentIndexChanged, this, [this] { updateSave(); });
        connect(secondBox, &QComboBox::currentIndexChanged, this, [this] { updateSave(); });
        connect(recordButton, &QPushButton::clicked, this, [this] { hotkeyEdit->startRecording(); });
        connect(saveButton, &QPushButton::clicked, this, [this] { save(); });
        hotkeyEdit->changed = [this] { updateSave(); };
        hotkeyEdit->hint = [this](const QString &text) { status->setText(text); };
    }

    void detect(const DisplayInfo &selectedDisplay, int selectedFirst, int selectedSecond) {
        const auto generation = ++scanGeneration;
        detecting = true;
        detectButton->setEnabled(false);
        displayBox->setEnabled(false);
        firstBox->setEnabled(false);
        secondBox->setEnabled(false);
        status->setText(QCoreApplication::translate("DiSwitch", "Detecting displays…"));
        updateSave();
        pool.start([this, generation, selectedDisplay, selectedFirst, selectedSecond] {
            const ProbeResult probe = probeMonitors();
            QMetaObject::invokeMethod(this, [this, generation, selectedDisplay, selectedFirst,
                                            selectedSecond, probe] {
                if (generation != scanGeneration) return;
                detecting = false;
                detectButton->setEnabled(true);
                detected = probe.outcome == ProbeOutcome::Ok ? probe.monitors : QVector<ProbedMonitor>{};
                displayBox->blockSignals(true);
                displayBox->clear();
                displayBox->addItem(QCoreApplication::translate("DiSwitch", "Select a display"), -1);
                int selected = 0;
                for (int index = 0; index < detected.size(); ++index) {
                    const auto &monitor = detected.at(index);
                    QString name = monitor.display.model.trimmed();
                    const QString mfg = monitor.display.mfg.trimmed();
                    if (name.isEmpty()) {
                        name = mfg.isEmpty() ? QCoreApplication::translate("DiSwitch", "Monitor") : mfg;
                    } else if (!mfg.isEmpty() && !name.startsWith(mfg, Qt::CaseInsensitive)) {
                        name = mfg + QLatin1Char(' ') + name;
                    }
                    if (detected.size() > 1) name += QStringLiteral("  ·  %1").arg(index + 1);
                    displayBox->addItem(name, index);
                }
                if (selectedDisplay.isValid()) {
                    QVector<DdcDisplay> displays;
                    displays.reserve(detected.size());
                    for (const auto &monitor : detected) displays.append(monitor.display);
                    const int match = findDisplay(displays, selectedDisplay);
                    if (match >= 0) {
                        const int position = displayBox->findData(match);
                        if (position > 0) selected = position;
                    }
                }
                displayBox->setCurrentIndex(selected);
                displayBox->blockSignals(false);
                displayBox->setEnabled(!detected.isEmpty());
                fillSources(selected ? selectedFirst : 0, selected ? selectedSecond : 0);
                if (probe.outcome == ProbeOutcome::DdcutilMissing) {
                    status->setText(QCoreApplication::translate("DiSwitch", "ddcutil not found. Install the ddcutil package."));
                } else if (probe.outcome == ProbeOutcome::Failed) {
                    status->setText(QCoreApplication::translate("DiSwitch", "Could not start ddcutil detect."));
                } else if (detected.isEmpty()) {
                    status->setText(QCoreApplication::translate("DiSwitch", "No displays with DDC/CI input switching found."));
                } else if (selectedDisplay.isValid() && !selected) {
                    status->setText(QCoreApplication::translate("DiSwitch", "The saved display is unavailable."));
                } else {
                    status->clear();
                }
            }, Qt::QueuedConnection);
        });
    }

    void fillSourceBox(QComboBox *box, const ProbedMonitor *monitor, int selected) {
        box->blockSignals(true);
        box->clear();
        box->addItem(QCoreApplication::translate("DiSwitch", "Select an input"));
        if (monitor) {
            for (const int code : monitor->sources) {
                box->addItem(sourceName(code, monitor->isMsi), code);
            }
        }
        box->setCurrentIndex(selected ? qMax(0, box->findData(selected)) : 0);
        box->blockSignals(false);
        box->setEnabled(monitor != nullptr && !detecting);
    }

    void fillSources(int first, int second) {
        const int index = displayBox->currentData().toInt();
        const ProbedMonitor *monitor =
            index >= 0 && index < detected.size() ? &detected.at(index) : nullptr;
        fillSourceBox(firstBox, monitor, first);
        fillSourceBox(secondBox, monitor, second);
        updateSave();
    }

    Settings pending() const {
        Settings result;
        const int index = displayBox->currentData().toInt();
        if (index >= 0 && index < detected.size()) {
            result.display = toDisplayInfo(detected.at(index).display);
        }
        result.first = firstBox->currentData().toInt();
        result.second = secondBox->currentData().toInt();
        result.hotkey = hotkeyEdit->hotkey().toString(QKeySequence::PortableText);
        return result;
    }

    void updateSave() {
        saveButton->setEnabled(!detecting && !hotkeyEdit->isRecording() && pending().ready());
    }

    void save() {
        const Settings settings = pending();
        if (detecting || hotkeyEdit->isRecording() || !settings.ready()) return;

        const QKeySequence key = hotkeyEdit->hotkey();
        const bool changed = hotkey.current() != key;
        if (changed && !hotkey.bind(key)) {
            status->setText(QCoreApplication::translate("DiSwitch", "This shortcut is in use or reserved by the system. Choose another."));
            return;
        }
        if (!writeSettings(settings)) {
            if (changed) {
                // Put the previous key back so the tray and the file stay in sync.
                const QKeySequence previous = active
                    ? QKeySequence::fromString(active->hotkey, QKeySequence::PortableText)
                    : QKeySequence{};
                if (!previous.isEmpty()) hotkey.bind(previous);
            }
            status->setText(QCoreApplication::translate("DiSwitch", "Could not save settings (%1).")
                                .arg(QDir::toNativeSeparators(configFilePath())));
            return;
        }
        active = settings;
        draft.reset();
        updateAction();
        dialog->accept();
    }

    QApplication &app;
    GlobalHotkey hotkey;
    QMenu menu;
    QSystemTrayIcon tray;
    QThreadPool pool;
    QLocalServer *server = nullptr;
    QDialog *dialog = nullptr;
    std::optional<Settings> active;
    std::optional<Settings> draft;
    QVector<ProbedMonitor> detected;
    QAction *toggleAction = nullptr;
    QComboBox *displayBox = nullptr;
    QComboBox *firstBox = nullptr;
    QComboBox *secondBox = nullptr;
    QPushButton *detectButton = nullptr;
    QPushButton *saveButton = nullptr;
    HotkeyEdit *hotkeyEdit = nullptr;
    QLabel *status = nullptr;
    unsigned scanGeneration = 0;
    bool detecting = false;
    bool switching = false;
};

void applyTheme(QApplication &app) {
    app.setStyle(QStringLiteral("Fusion"));
    QPalette theme;
    theme.setColor(QPalette::Window, QColor("#121219"));
    theme.setColor(QPalette::WindowText, QColor("#f2effa"));
    theme.setColor(QPalette::Base, QColor("#1c1b27"));
    theme.setColor(QPalette::AlternateBase, QColor("#20202c"));
    theme.setColor(QPalette::Text, QColor("#f2effa"));
    theme.setColor(QPalette::Button, QColor("#242331"));
    theme.setColor(QPalette::ButtonText, QColor("#f2effa"));
    theme.setColor(QPalette::Highlight, QColor("#53406d"));
    theme.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    theme.setColor(QPalette::Disabled, QPalette::Text, QColor("#858093"));
    theme.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#858093"));
    theme.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#858093"));
    app.setPalette(theme);
    app.setStyleSheet(QStringLiteral(R"QSS(
        QDialog { background: #121219; }
        QLabel { color: #e6e2f0; }
        QLabel#title { font-size: 30px; font-weight: 700; color: #f9f6fc; }
        QLabel#status { color: #c9b8df; font-size: 12px; }
        QLabel#hint { color: #9c93ae; font-size: 12px; }
        QLineEdit, QComboBox, QPushButton {
            min-height: 34px;
            border: 1px solid #39364b;
            border-radius: 6px;
            padding: 1px 10px;
        }
        QLineEdit, QComboBox { background: #1c1b27; }
        QComboBox QAbstractItemView {
            background: #1c1b27; color: #f2effa; selection-background-color: #53406d;
        }
        QLineEdit:focus, QComboBox:focus, QPushButton:focus { border-color: #c886f0; }
        QPushButton { background: #242331; padding-left: 13px; padding-right: 13px; }
        QPushButton:hover { background: #343044; }
        QPushButton:pressed { background: #1a1924; }
        QPushButton#save {
            background: #e6a3ff; color: #191121; border-color: #e6a3ff; font-weight: 600;
        }
        QPushButton#save:hover { background: #f0c5ff; }
        QPushButton#save:focus { border-color: #ffffff; }
        QPushButton#save:disabled, QPushButton:disabled, QComboBox:disabled {
            background: #1b1a23; color: #827a90; border-color: #302d3e;
        }
        QMenu { background: #191823; color: #f2effa; border: 1px solid #39364b; padding: 5px; }
        QMenu::item { padding: 7px 25px 7px 12px; border-radius: 4px; }
        QMenu::item:selected { background: #3b2b4d; }
        QMenu::item:disabled { color: #827a90; }
        QMenu::separator { height: 1px; background: #353146; margin: 4px 5px; }
    )QSS"));
}

// Sends one command line to the running instance and waits for its single-line reply.
bool forwardToRunning(const QString &name, const QString &command, QString *reply) {
    QLocalSocket socket;
    socket.connectToServer(name, QIODevice::ReadWrite);
    if (!socket.waitForConnected(400)) return false;
    socket.write(command.toUtf8() + '\n');
    if (!socket.waitForBytesWritten(1000)) return false;

    QByteArray data;
    QElapsedTimer timer;
    timer.start();
    while (!data.contains('\n') && timer.elapsed() < 4000) {
        if (socket.bytesAvailable() == 0) {
            if (socket.state() == QLocalSocket::UnconnectedState) break;
            const int remaining = static_cast<int>(4000 - timer.elapsed());
            if (remaining <= 0) break;
            socket.waitForReadyRead(remaining);
        }
        data += socket.readAll();
        if (!data.contains('\n') && socket.bytesAvailable() == 0
            && socket.state() == QLocalSocket::UnconnectedState) {
            break;
        }
    }
    if (reply) *reply = QString::fromUtf8(data).trimmed();
    socket.disconnectFromServer();
    return true;
}

int reportForwarded(bool wantSwitch, const QString &reply) {
    if (!wantSwitch) return 0;
    if (reply.isEmpty() || reply == QLatin1String("ok")) return 0;
    if (reply == QLatin1String("error busy")) {
        std::fprintf(stderr, "%s\n", qPrintable(QCoreApplication::translate("DiSwitch", "DiSwitch: a switch is already in progress.")));
        return 1;
    }
    if (reply == QLatin1String("error not-configured")) {
        std::fprintf(stderr, "%s\n", qPrintable(QCoreApplication::translate("DiSwitch", "DiSwitch is not configured. Open Settings and select a display and two inputs.")));
        return 1;
    }
    std::fprintf(stderr, "DiSwitch: %s\n", qPrintable(reply));
    return 1;
}

// Notification for `diswitch --switch`, when no tray instance is running.
void reportStandalone(const QString &message) {
    std::fprintf(stderr, "DiSwitch: %s\n", qPrintable(message));

    const QString notifySend = QStandardPaths::findExecutable(QStringLiteral("notify-send"));
    if (!notifySend.isEmpty()) {
        QProcess::startDetached(notifySend, {QStringLiteral("-a"), QStringLiteral("DiSwitch"),
                                             QStringLiteral("-u"), QStringLiteral("normal"),
                                             QStringLiteral("DiSwitch"), message});
        return;
    }

    // No libnotify: show a short-lived tray balloon instead.
    QSystemTrayIcon tray;
    tray.setIcon(QApplication::windowIcon());
    tray.show();
    tray.showMessage(QStringLiteral("DiSwitch"), message, QSystemTrayIcon::Warning, 5000);
    QTimer::singleShot(4000, qApp, &QCoreApplication::quit);
    QCoreApplication::exec();
}

} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    installLanguage(app);
    QApplication::setApplicationName(QStringLiteral("diswitch"));
    QApplication::setApplicationDisplayName(QStringLiteral("DiSwitch"));
    QApplication::setOrganizationName(QStringLiteral("DiSwitch"));
    QApplication::setApplicationVersion(QStringLiteral(DISWITCH_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("diswitch"));
    QApplication::setQuitOnLastWindowClosed(false);
    QApplication::setWindowIcon(appIcon());
    applyTheme(app);

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("DiSwitch", "DiSwitch — switch monitor inputs over DDC/CI."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption switchOption(
        QStringLiteral("switch"),
        QCoreApplication::translate("DiSwitch", "Switch input or forward the request to a running instance."));
    const QCommandLineOption settingsOption(
        QStringLiteral("settings"),
        QCoreApplication::translate("DiSwitch", "Open Settings in the running instance or start DiSwitch."));
    parser.addOption(switchOption);
    parser.addOption(settingsOption);
    parser.process(app);

    const bool wantSwitch = parser.isSet(switchOption);
    const bool wantSettings = parser.isSet(settingsOption);
    if (wantSwitch && wantSettings) {
        std::fprintf(stderr, "%s\n", qPrintable(QCoreApplication::translate("DiSwitch", "DiSwitch: --switch and --settings cannot be used together.")));
        return 2;
    }

    const QString name = instanceName();
    const QString command = wantSwitch ? QStringLiteral("switch") : QStringLiteral("settings");

    QString reply;
    if (forwardToRunning(name, command, &reply)) {
        return reportForwarded(wantSwitch, reply);
    }

    if (wantSwitch) {
        // No running instance (e.g. GNOME custom shortcut): perform the switch right here.
        const auto settings = loadSettings();
        if (!settings || !settings->ready()) {
            reportStandalone(QCoreApplication::translate("DiSwitch", "Start DiSwitch and select a display, two inputs and a shortcut first."));
            return 1;
        }
        const ToggleResult result = toggleInput(*settings);
        if (result.outcome == ToggleOutcome::Switched) return 0;
        QString message = toggleErrorText(result);
        if (message.isEmpty()) message = QCoreApplication::translate("DiSwitch", "Could not switch input.");
        if (!result.detail.isEmpty()) {
            message += QStringLiteral(" (%1)").arg(result.detail.simplified().left(160));
        }
        reportStandalone(message);
        return 1;
    }

    TrayApp tray(app);
    if (!tray.listen()) {
        // Another copy may have started while this one was loading.
        if (forwardToRunning(name, command, &reply)) return reportForwarded(wantSwitch, reply);
        // A stale socket left by a crash blocks the name; clear it and retry once.
        QLocalServer::removeServer(name);
        if (!tray.listen()) {
            std::fprintf(stderr, "%s\n", qPrintable(QCoreApplication::translate("DiSwitch", "DiSwitch: could not open the local socket (%1).").arg(name)));
            return 1;
        }
    }
    tray.start();

    // Saved settings: stay in the tray. First run or incomplete settings: show the dialog.
    if (wantSettings || !tray.configured()) tray.openSettings();
    return app.exec();
}
