#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "language.h"

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPolygonF>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QThreadPool>
#include <QVBoxLayout>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace {

constexpr auto TrayTip = "DiSwitch";
constexpr UINT ModifierMask = MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN;
constexpr std::uint32_t MonitorUnavailable = 0xe0010001;
constexpr std::uint32_t MonitorReadFailed = 0xe0010003;

struct DisplayRow {
    char16_t path[128];
    char16_t name[128];
    std::uint8_t sources[32];
    std::uint8_t sourceCount;
    std::uint8_t isMsiE16;
};
static_assert(sizeof(DisplayRow) == 546);

extern "C" std::uint32_t pk_detect(DisplayRow *, std::uint32_t);
extern "C" std::uint32_t pk_toggle(const char16_t *, std::uint32_t, std::uint8_t, std::uint8_t,
                                   std::uint8_t *);

struct Hotkey {
    UINT modifiers = 0;
    UINT key = 0;
    QString label;

    bool valid() const {
        return key > 0 && key < 255 && key != VK_F12 && (modifiers & ~ModifierMask) == 0
            && !label.isEmpty();
    }

    bool sameKeys(const Hotkey &other) const {
        return key == other.key && modifiers == other.modifiers;
    }
};

struct Settings {
    QString displayPath;
    int first = 0;
    int second = 0;
    Hotkey hotkey;

    // Enough data to reopen the settings dialog, even for older single-input files.
    bool usable() const {
        return !displayPath.isEmpty() && displayPath.size() < 128 && hotkey.valid();
    }

    // Both targets are known and different, so the hotkey has a real destination.
    bool ready() const {
        return usable() && first > 0 && first < 256 && second > 0 && second < 256
            && first != second;
    }
};

QString settingsPath() {
    const auto directory = qEnvironmentVariable("APPDATA");
    if (!directory.isEmpty()) {
        return QDir(directory).filePath(QStringLiteral("DiSwitch/settings.json"));
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
        .filePath(QStringLiteral("settings.json"));
}

std::optional<Settings> loadSettings() {
    QFile file(settingsPath());
    if (!file.exists() && !qEnvironmentVariableIsEmpty("APPDATA")) {
        file.setFileName(QDir(qEnvironmentVariable("APPDATA")).filePath(QStringLiteral("PortKey/settings.json")));
    }
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto json = QJsonDocument::fromJson(file.readAll()).object();
    const auto key = json.value(QStringLiteral("hotkey")).toObject();
    Settings result;
    result.displayPath = json.value(QStringLiteral("display")).toString();
    result.hotkey = {
        static_cast<UINT>(key.value(QStringLiteral("modifiers")).toInt()),
        static_cast<UINT>(key.value(QStringLiteral("virtualKey")).toInt()),
        key.value(QStringLiteral("label")).toString(),
    };
    const auto sources = json.value(QStringLiteral("sources")).toArray();
    if (sources.size() >= 2) {
        result.first = sources.at(0).toInt();
        result.second = sources.at(1).toInt();
    } else if (sources.size() == 1) {
        result.first = sources.at(0).toInt();
    } else {
        // DiSwitch 1.x stored a single target under "source".
        result.first = json.value(QStringLiteral("source")).toInt();
    }
    if (!result.usable()) return std::nullopt;
    return result;
}

bool writeSettings(const Settings &settings) {
    const auto path = settingsPath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const QJsonObject key{
        {QStringLiteral("modifiers"), static_cast<int>(settings.hotkey.modifiers)},
        {QStringLiteral("virtualKey"), static_cast<int>(settings.hotkey.key)},
        {QStringLiteral("label"), settings.hotkey.label},
    };
    const QJsonDocument doc(QJsonObject{
        {QStringLiteral("display"), settings.displayPath},
        {QStringLiteral("sources"), QJsonArray{settings.first, settings.second}},
        {QStringLiteral("hotkey"), key},
    });
    const auto bytes = doc.toJson(QJsonDocument::Indented);
    return file.write(bytes) == bytes.size() && file.commit();
}

QString sourceName(int code, bool isMsiE16) {
    switch (code) {
    case 0x0f: return QStringLiteral("DisplayPort");
    case 0x10: return isMsiE16 ? QStringLiteral("USB‑C") : QStringLiteral("DisplayPort 2");
    case 0x11: return QStringLiteral("HDMI 1");
    case 0x12: return QStringLiteral("HDMI 2");
    case 0x01: return QStringLiteral("VGA 1");
    case 0x02: return QStringLiteral("VGA 2");
    case 0x03: return QStringLiteral("DVI 1");
    case 0x04: return QStringLiteral("DVI 2");
    default:
        return QCoreApplication::translate("DiSwitch", "Input 0x%1").arg(QString::number(code, 16).toUpper());
    }
}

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

    const Hotkey &hotkey() const { return value; }
    bool isRecording() const { return recording; }

    void setHotkey(const Hotkey &key) {
        recording = false;
        value = key;
        setPlaceholderText(QCoreApplication::translate("DiSwitch", "No shortcut set"));
        setText(value.label);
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
        const auto key = event->nativeVirtualKey();
        if (!key || event->isAutoRepeat() || key == VK_PROCESSKEY || key == VK_PACKET
            || key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU
            || key == VK_LWIN || key == VK_RWIN
            || (key >= VK_LSHIFT && key <= VK_RMENU)) return;
        if (key == VK_F12) {
            if (hint) hint(QCoreApplication::translate("DiSwitch", "Windows reserves F12. Choose another key."));
            return;
        }
        UINT modifiers = 0;
        const auto qtModifiers = event->modifiers();
        if (qtModifiers.testFlag(Qt::ShiftModifier)) modifiers |= MOD_SHIFT;
        if (qtModifiers.testFlag(Qt::ControlModifier)) modifiers |= MOD_CONTROL;
        if (qtModifiers.testFlag(Qt::AltModifier)) modifiers |= MOD_ALT;
        if (qtModifiers.testFlag(Qt::MetaModifier)) modifiers |= MOD_WIN;
        const auto label = QKeySequence(event->keyCombination()).toString(QKeySequence::NativeText);
        if (!label.isEmpty()) {
            if (hint) hint({});
            setHotkey({modifiers, key, label});
        }
    }

    void focusOutEvent(QFocusEvent *event) override {
        if (recording && event->reason() != Qt::ActiveWindowFocusReason) setHotkey(value);
        QLineEdit::focusOutEvent(event);
    }

private:
    Hotkey value;
    bool recording = false;
};

class TrayApp final : public QObject, public QAbstractNativeEventFilter {
public:
    explicit TrayApp(QApplication &application) : app(application) {
        pool.setMaxThreadCount(1);
        pool.setExpiryTimeout(1500);
        active = loadSettings();
        if (active && !active->ready()) {
            // Keep the old values for the dialog, but leave the hotkey unbound until two targets exist.
            draft = active;
            active.reset();
        }
        toggleAction = menu.addAction(QCoreApplication::translate("DiSwitch", "Switch input"), this, [this] { switchSignal(); });
        menu.addAction(QCoreApplication::translate("DiSwitch", "Settings"), this, [this] { openSettings(); });
        menu.addSeparator();
        menu.addAction(QCoreApplication::translate("DiSwitch", "Quit"), &app, &QApplication::quit);
        tray.setIcon(app.windowIcon());
        tray.setToolTip(QString::fromLatin1(TrayTip));
        tray.setContextMenu(&menu);
        tray.show();
        app.installNativeEventFilter(this);
        updateAction();

        if (active && !installHotkey(1, active->hotkey)) {
            QMetaObject::invokeMethod(this, [this] {
                notify(QCoreApplication::translate("DiSwitch", "The saved shortcut is unavailable. Choose another in Settings."));
            }, Qt::QueuedConnection);
        } else if (active) {
            hotkeyId = 1;
        }
        if (application.arguments().contains(QStringLiteral("--settings"))) openSettings();
    }

    ~TrayApp() override {
        app.removeNativeEventFilter(this);
        if (hotkeyId) UnregisterHotKey(nullptr, hotkeyId);
        tray.hide();
        pool.waitForDone();
    }

    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override {
        const auto *event = static_cast<MSG *>(message);
        if (event->message != WM_HOTKEY || !hotkeyId
            || event->wParam != static_cast<WPARAM>(hotkeyId)) return false;
        if (dialog && dialog->isVisible() && hotkeyEdit->isRecording()) {
            hotkeyEdit->setHotkey(active ? active->hotkey : Hotkey{});
        } else {
            switchSignal();
        }
        return true;
    }

private:
    static bool installHotkey(int id, const Hotkey &key) {
        return RegisterHotKey(nullptr, id, key.modifiers | MOD_NOREPEAT, key.key) != 0;
    }

    void notify(const QString &message) {
        tray.showMessage(QString::fromLatin1(TrayTip), message, QSystemTrayIcon::Warning);
    }

    void updateAction() {
        toggleAction->setEnabled(active.has_value() && !switching);
    }

    void switchSignal() {
        if (!active || switching) return;
        switching = true;
        updateAction();
        const auto settings = *active;
        pool.start([this, settings] {
            std::uint8_t chosen = 0;
            const auto code = pk_toggle(reinterpret_cast<const char16_t *>(settings.displayPath.utf16()),
                                        static_cast<std::uint32_t>(settings.displayPath.size()),
                                        static_cast<std::uint8_t>(settings.first),
                                        static_cast<std::uint8_t>(settings.second), &chosen);
            QMetaObject::invokeMethod(this, [this, code] {
                switching = false;
                updateAction();
                if (code == MonitorUnavailable) {
                    notify(QCoreApplication::translate("DiSwitch", "The selected display is unavailable. Check the connection and active input."));
                } else if (code == MonitorReadFailed) {
                    notify(QCoreApplication::translate("DiSwitch", "Could not read the current input (VCP 0x60). Switching was cancelled."));
                } else if (code != 0) {
                    notify(QCoreApplication::translate("DiSwitch", "The monitor rejected the DDC/CI command (0x%1).")
                               .arg(QString::number(code, 16).toUpper()));
                }
            }, Qt::QueuedConnection);
        });
    }

    void createDialog() {
        dialog.emplace();
        dialog->setWindowTitle(QCoreApplication::translate("DiSwitch", "DiSwitch — Settings"));
        dialog->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        dialog->setMinimumWidth(490);

        auto *root = new QVBoxLayout(&*dialog);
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
            detect(displayBox->currentData().toString(), firstBox->currentData().toInt(),
                   secondBox->currentData().toInt());
        });
        connect(displayBox, &QComboBox::currentIndexChanged, this, [this] { fillSources(0, 0); });
        connect(firstBox, &QComboBox::currentIndexChanged, this, [this] { updateSave(); });
        connect(secondBox, &QComboBox::currentIndexChanged, this, [this] { updateSave(); });
        connect(recordButton, &QPushButton::clicked, this, [this] { hotkeyEdit->startRecording(); });
        connect(saveButton, &QPushButton::clicked, this, [this] { save(); });
        hotkeyEdit->changed = [this] { updateSave(); };
        hotkeyEdit->hint = [this](const QString &text) { status->setText(text); };
    }

    void openSettings() {
        if (!dialog) createDialog();
        if (!dialog->isVisible()) {
            const Settings prefill = active ? *active : draft.value_or(Settings{});
            hotkeyEdit->setHotkey(prefill.hotkey);
            detect(prefill.displayPath, prefill.first, prefill.second);
        }
        dialog->showNormal();
        dialog->raise();
        dialog->activateWindow();
    }

    void detect(const QString &selectedPath, int selectedFirst, int selectedSecond) {
        const auto generation = ++scanGeneration;
        detecting = true;
        detectButton->setEnabled(false);
        displayBox->setEnabled(false);
        firstBox->setEnabled(false);
        secondBox->setEnabled(false);
        status->setText(QCoreApplication::translate("DiSwitch", "Detecting displays…"));
        updateSave();
        pool.start([this, generation, selectedPath, selectedFirst, selectedSecond] {
            std::array<DisplayRow, 32> rows{};
            const auto count = pk_detect(rows.data(), static_cast<std::uint32_t>(rows.size()));
            QMetaObject::invokeMethod(this, [this, generation, selectedPath, selectedFirst,
                                            selectedSecond, rows, count] {
                if (generation != scanGeneration) return;
                detecting = false;
                detectButton->setEnabled(true);
                detected = rows;
                displayBox->blockSignals(true);
                displayBox->clear();
                displayBox->addItem(QCoreApplication::translate("DiSwitch", "Select a display"));
                int selected = 0;
                for (std::uint32_t index = 0; index < count; ++index) {
                    const auto path = QString::fromUtf16(rows[index].path);
                    QString name = QString::fromUtf16(rows[index].name);
                    if (name.isEmpty()) name = QCoreApplication::translate("DiSwitch", "Monitor");
                    if (count > 1) name += QStringLiteral("  ·  %1").arg(index + 1);
                    displayBox->addItem(name, path);
                    if (path.compare(selectedPath, Qt::CaseInsensitive) == 0) {
                        selected = displayBox->count() - 1;
                    }
                }
                displayBox->setCurrentIndex(selected);
                displayBox->blockSignals(false);
                displayBox->setEnabled(count != 0);
                fillSources(selected ? selectedFirst : 0, selected ? selectedSecond : 0);
                if (count == 0) {
                    status->setText(QCoreApplication::translate("DiSwitch", "No displays with DDC/CI input switching found."));
                } else if (!selectedPath.isEmpty() && !selected) {
                    status->setText(QCoreApplication::translate("DiSwitch", "The saved display is unavailable."));
                } else {
                    status->clear();
                }
            }, Qt::QueuedConnection);
        });
    }

    void fillSourceBox(QComboBox *box, const DisplayRow *row, int selected) {
        box->blockSignals(true);
        box->clear();
        box->addItem(QCoreApplication::translate("DiSwitch", "Select an input"));
        if (row) {
            for (std::uint8_t n = 0; n < row->sourceCount; ++n) {
                const auto code = static_cast<int>(row->sources[n]);
                box->addItem(sourceName(code, row->isMsiE16 != 0), code);
            }
        }
        box->setCurrentIndex(selected ? qMax(0, box->findData(selected)) : 0);
        box->blockSignals(false);
        box->setEnabled(row != nullptr && !detecting);
    }

    void fillSources(int first, int second) {
        const auto index = displayBox->currentIndex() - 1;
        const DisplayRow *row = index >= 0 ? &detected[static_cast<std::size_t>(index)] : nullptr;
        fillSourceBox(firstBox, row, first);
        fillSourceBox(secondBox, row, second);
        updateSave();
    }

    Settings pending() const {
        return {displayBox->currentData().toString(), firstBox->currentData().toInt(),
                secondBox->currentData().toInt(), hotkeyEdit->hotkey()};
    }

    void updateSave() {
        saveButton->setEnabled(!detecting && !hotkeyEdit->isRecording() && pending().ready());
    }

    void save() {
        const auto settings = pending();
        if (detecting || hotkeyEdit->isRecording() || !settings.ready()) return;

        const bool changed = !hotkeyId || !active || !active->hotkey.sameKeys(settings.hotkey);
        const int nextId = hotkeyId == 1 ? 2 : 1;
        if (changed && !installHotkey(nextId, settings.hotkey)) {
            status->setText(QCoreApplication::translate("DiSwitch", "This shortcut is in use or reserved by Windows. Choose another."));
            return;
        }
        if (!writeSettings(settings)) {
            if (changed) UnregisterHotKey(nullptr, nextId);
            status->setText(QCoreApplication::translate("DiSwitch", "Could not save settings in AppData."));
            return;
        }
        if (changed) {
            if (hotkeyId) UnregisterHotKey(nullptr, hotkeyId);
            hotkeyId = nextId;
        }
        active = settings;
        updateAction();
        dialog->accept();
    }

    QApplication &app;
    QMenu menu;
    QSystemTrayIcon tray;
    QThreadPool pool;
    std::optional<QDialog> dialog;
    std::optional<Settings> active;
    std::optional<Settings> draft;
    std::array<DisplayRow, 32> detected{};
    QAction *toggleAction = nullptr;
    QComboBox *displayBox = nullptr;
    QComboBox *firstBox = nullptr;
    QComboBox *secondBox = nullptr;
    QPushButton *detectButton = nullptr;
    QPushButton *saveButton = nullptr;
    HotkeyEdit *hotkeyEdit = nullptr;
    QLabel *status = nullptr;
    unsigned scanGeneration = 0;
    int hotkeyId = 0;
    bool detecting = false;
    bool switching = false;
};

void applyTheme(QApplication &app) {
    app.setStyle(QStringLiteral("Fusion"));
    app.setFont(QFont(QStringLiteral("Segoe UI"), 10));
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

} // namespace

int main(int argc, char **argv) {
    const HANDLE instance = CreateMutexW(nullptr, FALSE, L"Local\\DiSwitch.Tray");
    if (!instance) return 1;
    const bool alreadyRunning = GetLastError() == ERROR_ALREADY_EXISTS;
    if (alreadyRunning) {
        CloseHandle(instance);
        return 0;
    }
    QApplication application(argc, argv);
    installLanguage(application);
    application.setApplicationName(QStringLiteral("DiSwitch"));
    application.setQuitOnLastWindowClosed(false);
    application.setWindowIcon(appIcon());
    applyTheme(application);
    int exitCode;
    {
        TrayApp tray(application);
        exitCode = application.exec();
    }
    CloseHandle(instance);
    return exitCode;
}
