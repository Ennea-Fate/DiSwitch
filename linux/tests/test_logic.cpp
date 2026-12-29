// Unit tests for the pure logic plus end-to-end tests of the ddcutil wrapper.
//
// The test executable doubles as a fake `ddcutil`: when DISWITCH_FAKE_DIR is set
// in the environment it prints canned responses from that directory instead of
// running the test suite. ddcutil.cpp is pointed at the test executable through
// DISWITCH_DDCUTIL, so no real monitor or ddcutil installation is required.

#include "ddcutil.h"
#include "logic.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>

using namespace diswitch;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        ++g_checks;                                                                      \
        if (!(condition)) {                                                              \
            ++g_failures;                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);   \
        }                                                                                \
    } while (0)

#define CHECK_INT(actual, expected)                                                      \
    do {                                                                                 \
        ++g_checks;                                                                      \
        const long long a_ = static_cast<long long>(actual);                             \
        const long long e_ = static_cast<long long>(expected);                           \
        if (a_ != e_) {                                                                  \
            ++g_failures;                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s (%lld != %lld)\n", __FILE__,      \
                         __LINE__, #actual, #expected, a_, e_);                          \
        }                                                                                \
    } while (0)

namespace {

const char *DetectTwoDisplays =
    "Display 1\n"
    "   I2C bus:  /dev/i2c-6\n"
    "   DRM_connector:           card1-DP-1\n"
    "   EDID synopsis:\n"
    "      Mfg id:               MSI - Micro-Star International Co., Ltd.\n"
    "      Model:                MAG 322UP QD-OLED E16\n"
    "      Product code:         24018\n"
    "      Serial number:        D1234567\n"
    "      Binary serial number: 1234\n"
    "      Manufacture year:     2024\n"
    "   VCP version:         2.1\n"
    "\n"
    "Display 2\n"
    "   I2C bus:  /dev/i2c-8\n"
    "   DRM connector:           card1-HDMI-A-1\n"
    "   EDID synopsis:\n"
    "      Mfg id:               DEL - Dell Inc.\n"
    "      Model:                DELL U2720Q\n"
    "      Product code:         0x4123\n"
    "      Serial number:        ABC123\n"
    "   VCP version:         2.1\n";

const char *Capabilities =
    "Unparsed capabilities string: (prot(monitor)type(lcd)model(MAG 322UP QD-OLED E16)"
    "cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14 16 18 1A 52 60(0F 10 11 12) 62 6C "
    "6E D6 AC AE B6 C6 C8 C9 D6(01 04 05) E0(00 01) F2)MCCS_VER(2.1)mswhql(1))\n";

Settings msiSettings() {
    Settings settings;
    settings.display.bus = 6;
    settings.display.connector = QStringLiteral("card1-DP-1");
    settings.display.mfg = QStringLiteral("MSI");
    settings.display.model = QStringLiteral("MAG 322UP QD-OLED E16");
    settings.display.productCode = 0x5dd2;
    settings.display.serial = QStringLiteral("D1234567");
    settings.first = 0x0f;
    settings.second = 0x10;
    settings.hotkey = QStringLiteral("Ctrl+Alt+F11");
    return settings;
}

// ----- fake ddcutil -------------------------------------------------------

QByteArray readFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.readAll();
}

void writeFile(const QString &path, const QByteArray &data) {
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(data);
}

void printOut(const QByteArray &data) {
    std::fwrite(data.constData(), 1, static_cast<size_t>(data.size()), stdout);
    std::fflush(stdout);
}

int fakeDdcutil(int argc, char **argv) {
    const QDir dir(qEnvironmentVariable("DISWITCH_FAKE_DIR"));
    QStringList args;
    for (int index = 1; index < argc; ++index) args << QString::fromLocal8Bit(argv[index]);

    const QString logPath = dir.filePath(QStringLiteral("calls.log"));
    {
        QFile log(logPath);
        if (log.open(QIODevice::WriteOnly | QIODevice::Append)) {
            log.write(args.join(QLatin1Char(' ')).toUtf8() + '\n');
        }
    }

    const auto exitCodeFor = [&dir](const QString &name) {
        const QByteArray text = readFile(dir.filePath(name)).trimmed();
        return text.isEmpty() ? 0 : text.toInt();
    };

    if (args.contains(QStringLiteral("detect"))) {
        printOut(readFile(dir.filePath(QStringLiteral("detect.txt"))));
        return exitCodeFor(QStringLiteral("detect.exit"));
    }

    // `--bus N` selects `name-N.txt` when present, otherwise `name.txt`.
    const int busAt = args.indexOf(QStringLiteral("--bus"));
    const QString bus = busAt >= 0 && busAt + 1 < args.size() ? args.at(busAt + 1) : QString();
    const auto busFile = [&dir, &bus](const QString &base) {
        if (!bus.isEmpty()) {
            const QByteArray specific = readFile(dir.filePath(base + QLatin1Char('-') + bus + QStringLiteral(".txt")));
            if (!specific.isEmpty()) return specific;
        }
        return readFile(dir.filePath(base + QStringLiteral(".txt")));
    };

    if (args.contains(QStringLiteral("capabilities"))) {
        const QByteArray caps = busFile(QStringLiteral("caps"));
        if (caps.isEmpty()) {
            std::fprintf(stderr, "Error: capabilities not available\n");
            return 1;
        }
        printOut(caps);
        return 0;
    }
    if (args.contains(QStringLiteral("getvcp"))) {
        const QByteArray out = busFile(QStringLiteral("getvcp"));
        if (out.isEmpty()) {
            std::fprintf(stderr, "Error: getvcp failed\n");
            return 1;
        }
        printOut(out);
        return exitCodeFor(QStringLiteral("getvcp.exit"));
    }
    if (args.contains(QStringLiteral("setvcp"))) {
        if (QFile::exists(dir.filePath(QStringLiteral("setvcp.fail")))) {
            std::fprintf(stderr, "Error: DDC/CI write failed\n");
            return 1;
        }
        return 0;
    }
    return 2;
}

struct FakeEnvironment {
    QTemporaryDir dir;

    FakeEnvironment() {
        qputenv("DISWITCH_DDCUTIL", QCoreApplication::applicationFilePath().toLocal8Bit());
        qputenv("DISWITCH_FAKE_DIR", dir.path().toLocal8Bit());
    }
    ~FakeEnvironment() {
        qunsetenv("DISWITCH_FAKE_DIR");
        qunsetenv("DISWITCH_DDCUTIL");
    }
    FakeEnvironment(const FakeEnvironment &) = delete;
    FakeEnvironment &operator=(const FakeEnvironment &) = delete;

    void put(const QString &name, const QByteArray &data) const {
        writeFile(dir.filePath(name), data);
    }
    void remove(const QString &name) const {
        QFile::remove(dir.filePath(name));
    }
    QByteArray read(const QString &name) const {
        return readFile(dir.filePath(name));
    }
    QString log() const {
        return QString::fromUtf8(read(QStringLiteral("calls.log")));
    }
};

void standardFakeFiles(FakeEnvironment &fake) {
    fake.put(QStringLiteral("detect.txt"), DetectTwoDisplays);
    fake.put(QStringLiteral("caps.txt"), Capabilities);
    fake.put(QStringLiteral("getvcp.txt"), "VCP 60 SNC x0f\n");
}

// ----- parsing ------------------------------------------------------------

void testParseDetect() {
    const auto displays = parseDetect(QString::fromLatin1(DetectTwoDisplays));
    CHECK_INT(displays.size(), 2);
    if (displays.size() == 2) {
        const auto &msi = displays.at(0);
        CHECK_INT(msi.number, 1);
        CHECK_INT(msi.bus, 6);
        CHECK(msi.connector == QStringLiteral("card1-DP-1"));
        CHECK(msi.mfg == QStringLiteral("MSI"));
        CHECK(msi.model == QStringLiteral("MAG 322UP QD-OLED E16"));
        CHECK_INT(msi.productCode, 0x5dd2);
        CHECK(msi.serial == QStringLiteral("D1234567"));

        const auto &dell = displays.at(1);
        CHECK_INT(dell.number, 2);
        CHECK_INT(dell.bus, 8);
        CHECK(dell.connector == QStringLiteral("card1-HDMI-A-1"));
        CHECK(dell.mfg == QStringLiteral("DEL"));
        CHECK(dell.model == QStringLiteral("DELL U2720Q"));
        CHECK_INT(dell.productCode, 0x4123);
        CHECK(dell.serial == QStringLiteral("ABC123"));
    }

    // A block without an I2C bus cannot be addressed and is skipped.
    const QString broken = QStringLiteral(
        "Display 1\n"
        "   EDID synopsis:\n"
        "      Model:                Ghost\n"
        "Display 2\n"
        "   I2C bus:  /dev/i2c-3\n"
        "   DDC communication failed\n"
        "   EDID synopsis:\n"
        "      Mfg id:               DEL - Dell Inc.\n"
        "      Model:                DELL U2720Q\n");
    const auto partial = parseDetect(broken);
    CHECK_INT(partial.size(), 1);
    if (partial.size() == 1) {
        CHECK_INT(partial.at(0).bus, 3);
        CHECK(partial.at(0).model == QStringLiteral("DELL U2720Q"));
        CHECK_INT(partial.at(0).productCode, 0);
    }
    CHECK(parseDetect(QString()).isEmpty());
}

void testCapabilities() {
    const QString extracted = extractCapabilities(QString::fromLatin1(Capabilities));
    CHECK(extracted.startsWith(QStringLiteral("(prot(monitor)")));

    const auto values = inputValues(extracted);
    CHECK_INT(values.size(), 4);
    if (values.size() == 4) {
        CHECK_INT(values.at(0), 0x0f);
        CHECK_INT(values.at(1), 0x10);
        CHECK_INT(values.at(2), 0x11);
        CHECK_INT(values.at(3), 0x12);
    }

    // The first vcp(...) block is the one ddcutil reports; here it carries 60(...) itself.
    const QString compact = QStringLiteral(
        "VCP(10 60(0f 10 11 12) 62)\nvcp ( 60( 0F,10 ) )");
    CHECK_INT(inputValues(compact).size(), 4);
    // Only the first vcp(...) block is inspected: a later block with 60(...) is ignored.
    const QString twoBlocks = QStringLiteral("vcp(02 10 12) vcp(60(0f 10))");
    CHECK(inputValues(twoBlocks).isEmpty());
    const QString spaced = QStringLiteral("vcp(02 60( 0f 10 11) 62)");
    CHECK_INT(inputValues(spaced).size(), 3);
    CHECK(inputValues(QStringLiteral("vcp(02 10 12)")).isEmpty());
    CHECK(inputValues(QStringLiteral("no capabilities here")).isEmpty());
    CHECK(extractCapabilities(QStringLiteral("nothing")).isEmpty());
}

void testParseCurrentInput() {
    CHECK(parseCurrentInput(QStringLiteral("VCP 60 SNC x0f\n")) == std::optional<int>(0x0f));
    CHECK(parseCurrentInput(QStringLiteral("VCP 60 SNC x00 x10\n")) == std::optional<int>(0x10));
    // Complex NC: mh ml sh sl -> current value is sl (the last field).
    CHECK(parseCurrentInput(QStringLiteral("VCP 60 CNC x00 x0f x00 x12\r\n")) == std::optional<int>(0x12));
    CHECK(parseCurrentInput(QStringLiteral("VCP 60 C 16 100\n")) == std::optional<int>(16));
    CHECK(!parseCurrentInput(QStringLiteral("VCP 60 C\n")).has_value());
    CHECK(!parseCurrentInput(QStringLiteral("VCP 60 ERR\n")).has_value());
    CHECK(!parseCurrentInput(QStringLiteral("VCP 60 T x00\n")).has_value());
    CHECK(!parseCurrentInput(QStringLiteral("VCP 10 C 50 100\n")).has_value());
    CHECK(!parseCurrentInput(QString()).has_value());
    CHECK(!parseCurrentInput(QStringLiteral("DDC communication failed\n")).has_value());

    CHECK(parseCurrentInput(QStringLiteral(
              "VCP code 0x60 (Input Source): DisplayPort-1 (sl=0x0f)\n"))
          == std::optional<int>(0x0f));
    CHECK(parseCurrentInput(QStringLiteral(
              "VCP code 0x60 (Input Source): USB-C (sl=0x10)"))
          == std::optional<int>(0x10));
    CHECK(parseCurrentInput(QStringLiteral(
              "VCP code 0x60 (Input Source): HDMI-1 (0x11)"))
          == std::optional<int>(0x11));
    // Unrelated feature lines must not be mistaken for the input source.
    CHECK(!parseCurrentInput(QStringLiteral(
              "VCP code 0x10 (Brightness): current value = 50, max value = 100 (0x32)"))
              .has_value());
}

void testOtherSource() {
    CHECK_INT(otherSource(0x0f, 0x0f, 0x10), 0x10);
    CHECK_INT(otherSource(0x10, 0x0f, 0x10), 0x0f);
    CHECK_INT(otherSource(0x11, 0x0f, 0x10), 0x0f); // outside the pair -> first target
    CHECK_INT(otherSource(0x12, 0x12, 0x11), 0x11);
}

void testFindDisplay() {
    const auto displays = parseDetect(QString::fromLatin1(DetectTwoDisplays));
    const DisplayInfo first = toDisplayInfo(displays.at(0));
    const DisplayInfo second = toDisplayInfo(displays.at(1));

    CHECK_INT(findDisplay(displays, first), 0);
    CHECK_INT(findDisplay(displays, second), 1);

    // Same monitor moved to another I2C bus: found by unique model + serial.
    DisplayInfo moved = first;
    moved.bus = 9;
    CHECK_INT(findDisplay(displays, moved), 0);

    // Bus reused by another monitor: bus match alone is not enough.
    DisplayInfo reused = first;
    reused.bus = 8;
    reused.model = QStringLiteral("Other");
    CHECK_INT(findDisplay(displays, reused), -1);

    // Bus 8 now hosts a different monitor, but the MSI model still identifies display 0.
    DisplayInfo movedToOtherBus = first;
    movedToOtherBus.bus = 8;
    CHECK_INT(findDisplay(displays, movedToOtherBus), 0);

    // Same model, but the serial belongs to another unit: never match blindly.
    DisplayInfo clone = first;
    clone.bus = 8;
    clone.serial = QStringLiteral("SOMEONE-ELSE");
    CHECK_INT(findDisplay(displays, clone), -1);

    // Absent monitor.
    DisplayInfo absent = first;
    absent.bus = 4;
    absent.model = QStringLiteral("Gone");
    absent.serial.clear();
    CHECK_INT(findDisplay(displays, absent), -1);

    CHECK_INT(findDisplay(displays, DisplayInfo{}), -1);
    CHECK_INT(findDisplay({}, first), -1);

    // Two identical monitors on different buses: only the exact bus decides.
    DdcDisplay a;
    a.bus = 4;
    a.model = QStringLiteral("Same");
    DdcDisplay b = a;
    b.bus = 5;
    const QVector<DdcDisplay> twins{a, b};
    DisplayInfo saved = toDisplayInfo(a);
    CHECK_INT(findDisplay(twins, saved), 0);
    saved.bus = 5;
    CHECK_INT(findDisplay(twins, saved), 1);
    saved.bus = 7; // ambiguous away from both buses
    CHECK_INT(findDisplay(twins, saved), -1);
}

void testSourceNames() {
    CHECK(isMsiE16(DdcDisplay{1, 6, {}, {}, QStringLiteral("MAG 322UP QD-OLED E16"), 0, {}}));
    CHECK(isMsiE16(DdcDisplay{1, 6, {}, {}, {}, 0x5dd2, {}}));
    CHECK(!isMsiE16(DdcDisplay{1, 8, {}, QStringLiteral("DEL"), QStringLiteral("DELL U2720Q"),
                               0x4123, {}}));

    CHECK(sourceName(0x0f, true) == QStringLiteral("DisplayPort"));
    CHECK(sourceName(0x10, true) == QStringLiteral("USB‑C"));
    CHECK(sourceName(0x10, false) == QStringLiteral("DisplayPort 2"));
    CHECK(sourceName(0x11, true) == QStringLiteral("HDMI 1"));
    CHECK(sourceName(0x12, true) == QStringLiteral("HDMI 2"));
    CHECK(sourceName(0x1f, true) == QStringLiteral("Input 0x1F"));
}

void testSettingsJson() {
    const Settings original = msiSettings();
    const auto parsed = settingsFromJson(settingsToJson(original));
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK_INT(parsed->display.bus, 6);
        CHECK(parsed->display.connector == original.display.connector);
        CHECK(parsed->display.mfg == original.display.mfg);
        CHECK(parsed->display.model == original.display.model);
        CHECK_INT(parsed->display.productCode, 0x5dd2);
        CHECK(parsed->display.serial == original.display.serial);
        CHECK_INT(parsed->first, 0x0f);
        CHECK_INT(parsed->second, 0x10);
        CHECK(parsed->hotkey == original.hotkey);
        CHECK(parsed->ready());
    }

    // Legacy single target: dialog can reopen and prefill "Вход 1", but not ready to switch.
    const auto legacy = settingsFromJson(QByteArrayLiteral(
        "{\"display\":{\"bus\":6,\"model\":\"MAG 322UP QD-OLED E16\"},"
        "\"sources\":[15],\"hotkey\":\"F13\"}"));
    CHECK(legacy.has_value());
    if (legacy) {
        CHECK(legacy->usable());
        CHECK(!legacy->ready());
        CHECK_INT(legacy->first, 0x0f);
        CHECK_INT(legacy->second, 0);
    }
    const auto legacyField = settingsFromJson(QByteArrayLiteral(
        "{\"display\":{\"bus\":6,\"model\":\"MAG 322UP QD-OLED E16\"},"
        "\"source\":15,\"hotkey\":\"F13\"}"));
    CHECK(legacyField.has_value());
    if (legacyField) {
        CHECK_INT(legacyField->first, 0x0f);
        CHECK(!legacyField->ready());
    }

    // Two identical targets are not "ready".
    Settings same = original;
    same.second = same.first;
    CHECK(same.usable());
    CHECK(!same.ready());

    // Missing hotkey or display is unusable.
    Settings noHotkey = original;
    noHotkey.hotkey.clear();
    CHECK(!noHotkey.usable());
    CHECK(!settingsFromJson(settingsToJson(noHotkey)).has_value());
    Settings noDisplay = original;
    noDisplay.display = DisplayInfo{};
    CHECK(!settingsFromJson(settingsToJson(noDisplay)).has_value());

    CHECK(!settingsFromJson(QByteArray("not json")).has_value());
    CHECK(!settingsFromJson(QByteArray("[]")).has_value());
    CHECK(!settingsFromJson(QByteArray("{}")).has_value());
}

void testSettingsFiles() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    if (!temp.isValid()) return;
    const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", temp.path().toLocal8Bit());

    const QString path = configFilePath();
    CHECK(path.startsWith(QDir(temp.path()).absolutePath()));
    CHECK(path.endsWith(QStringLiteral("/diswitch/settings.json")));
    CHECK(!loadSettings().has_value());

    const Settings settings = msiSettings();
    const auto legacyDir = QDir(temp.path()).filePath(QStringLiteral("portkey"));
    CHECK(QDir().mkpath(legacyDir));
    QFile legacy(legacyDir + QStringLiteral("/settings.json"));
    CHECK(legacy.open(QIODevice::WriteOnly));
    Settings previousSettings = settings;
    previousSettings.first = 0x11;
    CHECK(legacy.write(settingsToJson(previousSettings)) > 0);
    legacy.close();
    auto migrated = loadSettings();
    CHECK(migrated && migrated->first == 0x11);
    CHECK(!QFile::exists(path));
    CHECK(writeSettings(settings));
    CHECK(QFile::exists(path));
    const auto loaded = loadSettings();
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK_INT(loaded->first, 0x0f);
        CHECK_INT(loaded->second, 0x10);
        CHECK(loaded->hotkey == settings.hotkey);
    }

    if (previous.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
    else qputenv("XDG_CONFIG_HOME", previous);
}

// ----- ddcutil wrapper with the fake executable ---------------------------

void testToggle() {
    // 1. Active input is target 1 -> switches to target 2.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::Switched);
        CHECK_INT(result.target, 0x10);
        CHECK(toggleErrorText(result).isEmpty());
        const QStringList calls = fake.log().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        CHECK_INT(calls.size(), 3);
        if (calls.size() == 3) {
            CHECK(calls.at(0) == QStringLiteral("detect"));
            CHECK(calls.at(1) == QStringLiteral("--bus 6 --terse getvcp 60"));
            CHECK(calls.at(2) == QStringLiteral("--bus 6 --noverify setvcp 60 0x10"));
        }
    }

    // 2. Active input is target 2 -> switches back to target 1.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        fake.put(QStringLiteral("getvcp.txt"), "VCP 60 SNC x00 x10\n");
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::Switched);
        CHECK_INT(result.target, 0x0f);
        CHECK(fake.log().contains(QStringLiteral("setvcp 60 0x0f")));
    }

    // 3. Active input is outside the pair -> first target.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        fake.put(QStringLiteral("getvcp.txt"), "VCP 60 SNC x11\n");
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::Switched);
        CHECK_INT(result.target, 0x0f);
        CHECK(fake.log().contains(QStringLiteral("setvcp 60 0x0f")));
    }

    // 4. Current input cannot be parsed ("VCP 60 ERR") -> abort, never write blindly.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        fake.put(QStringLiteral("getvcp.txt"), "VCP 60 ERR\n");
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::ReadFailed);
        CHECK_INT(result.target, 0);
        CHECK(!fake.log().contains(QStringLiteral("setvcp")));
        CHECK(!toggleErrorText(result).isEmpty());
    }

    // 5. getvcp exits with an error -> ReadFailed, no write.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        fake.put(QStringLiteral("getvcp.exit"), "1");
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::ReadFailed);
        CHECK(!fake.log().contains(QStringLiteral("setvcp")));
    }

    // 6. Saved display is not connected -> MonitorUnavailable, no further commands.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        Settings settings = msiSettings();
        settings.display.bus = 4;
        settings.display.model = QStringLiteral("Some Other Monitor");
        settings.display.serial.clear();
        const auto result = toggleInput(settings);
        CHECK(result.outcome == ToggleOutcome::MonitorUnavailable);
        CHECK(fake.log().trimmed() == QStringLiteral("detect"));
    }

    // 7. setvcp fails -> WriteFailed with the attempted target.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        fake.put(QStringLiteral("setvcp.fail"), "1");
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::WriteFailed);
        CHECK_INT(result.target, 0x10);
        CHECK(result.detail.contains(QStringLiteral("DDC/CI write failed")));
        CHECK(!toggleErrorText(result).isEmpty());
    }

    // 8. Settings without two distinct targets are rejected before touching ddcutil.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        Settings settings = msiSettings();
        settings.second = 0;
        const auto result = toggleInput(settings);
        CHECK(result.outcome == ToggleOutcome::InvalidSettings);
        CHECK(!QFile::exists(fake.dir.filePath(QStringLiteral("calls.log"))));
    }

    // 9. ddcutil executable missing.
    {
        FakeEnvironment fake;
        qputenv("DISWITCH_DDCUTIL", QByteArray("C:/definitely/not/here/ddcutil"));
        const auto result = toggleInput(msiSettings());
        CHECK(result.outcome == ToggleOutcome::DdcutilMissing);
        CHECK(!toggleErrorText(result).isEmpty());
    }
}

void testProbe() {
    // Capabilities advertise four inputs for the MSI monitor; the Dell on bus 8
    // does not list VCP 60 and is therefore not offered.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        fake.put(QStringLiteral("caps-8.txt"),
                 "(prot(monitor)type(lcd)vcp(02 10 12 14 16 18 1A 52 62 6C))\n");
        const auto probe = probeMonitors();
        CHECK(probe.outcome == ProbeOutcome::Ok);
        CHECK_INT(probe.monitors.size(), 1);
        if (probe.monitors.size() == 1) {
            const auto &msi = probe.monitors.at(0);
            CHECK(msi.isMsi);
            CHECK_INT(msi.display.bus, 6);
            CHECK_INT(msi.sources.size(), 4);
            if (msi.sources.size() == 4) {
                CHECK_INT(msi.sources.at(0), 0x0f);
                CHECK_INT(msi.sources.at(3), 0x12);
            }
        }
        CHECK(fake.log().contains(QStringLiteral("--bus 6 --terse capabilities")));
        CHECK(fake.log().contains(QStringLiteral("--bus 8 --terse capabilities")));
    }

    // A non-MSI monitor without VCP 60 is dropped; the same capabilities on both buses.
    {
        FakeEnvironment fake;
        standardFakeFiles(fake);
        const auto probe = probeMonitors();
        CHECK(probe.outcome == ProbeOutcome::Ok);
        CHECK_INT(probe.monitors.size(), 2);
        if (probe.monitors.size() == 2) {
            CHECK(probe.monitors.at(1).display.model == QStringLiteral("DELL U2720Q"));
            CHECK(!probe.monitors.at(1).isMsi);
            CHECK_INT(probe.monitors.at(1).sources.size(), 4);
        }
    }

    // Capabilities unreadable on MSI E16, but VCP 0x60 answers -> fallback list.
    {
        FakeEnvironment fake;
        fake.put(QStringLiteral("detect.txt"), DetectTwoDisplays);
        fake.put(QStringLiteral("getvcp.txt"), "VCP 60 SNC x0f\n");
        const auto probe = probeMonitors();
        CHECK(probe.outcome == ProbeOutcome::Ok);
        CHECK_INT(probe.monitors.size(), 1);
        if (probe.monitors.size() == 1) {
            CHECK(probe.monitors.at(0).isMsi);
            const QVector<int> expected{0x11, 0x12, 0x0f, 0x10};
            CHECK(probe.monitors.at(0).sources == expected);
        }
    }

    // Capabilities unreadable and getvcp fails -> MSI monitor is not offered.
    {
        FakeEnvironment fake;
        fake.put(QStringLiteral("detect.txt"), DetectTwoDisplays);
        fake.put(QStringLiteral("getvcp.txt"), "VCP 60 ERR\n");
        const auto probe = probeMonitors();
        CHECK(probe.outcome == ProbeOutcome::Ok);
        CHECK(probe.monitors.isEmpty());
    }

    // ddcutil missing.
    {
        FakeEnvironment fake;
        qputenv("DISWITCH_DDCUTIL", QByteArray("C:/definitely/not/here/ddcutil"));
        const auto probe = probeMonitors();
        CHECK(probe.outcome == ProbeOutcome::DdcutilMissing);
        CHECK(probe.monitors.isEmpty());
    }
}

} // namespace

int main(int argc, char **argv) {
    if (!qEnvironmentVariableIsEmpty("DISWITCH_FAKE_DIR")) {
        return fakeDdcutil(argc, argv);
    }

    QCoreApplication app(argc, argv);
    QTemporaryDir configHome;
    qputenv("XDG_CONFIG_HOME", configHome.path().toLocal8Bit());

    testParseDetect();
    testCapabilities();
    testParseCurrentInput();
    testOtherSource();
    testFindDisplay();
    testSourceNames();
    testSettingsJson();
    testSettingsFiles();
    testToggle();
    testProbe();

    if (g_failures == 0) {
        std::printf("diswitch tests: %d checks passed\n", g_checks);
        return 0;
    }
    std::fprintf(stderr, "diswitch tests: %d of %d checks failed\n", g_failures, g_checks);
    return 1;
}
