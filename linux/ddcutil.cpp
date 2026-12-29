#include <QCoreApplication>
#include "ddcutil.h"

#include <QProcess>
#include <QStringList>

namespace diswitch {

namespace {

constexpr int LaunchTimeoutMs = 3000;
constexpr int DetectTimeoutMs = 20000;
constexpr int CommandTimeoutMs = 12000;

// Order advertised by the MSI MAG 322UP QD-OLED E16 when the capabilities
// string cannot be read (same fallback as the Windows build).
const QVector<int> MsiE16Sources{0x11, 0x12, 0x0f, 0x10};

struct RunResult {
    bool launched = true;
    bool timedOut = false;
    int exitCode = -1;
    QString out;
    QString err;
};

QString ddcutilProgram() {
    // Test hook: point DISWITCH_DDCUTIL at a simulator script/binary.
    const QString override = qEnvironmentVariable("DISWITCH_DDCUTIL");
    return override.isEmpty() ? QStringLiteral("ddcutil") : override;
}

RunResult runDdcutil(const QStringList &arguments, int timeoutMs) {
    QProcess process;
    process.start(ddcutilProgram(), arguments);
    if (!process.waitForStarted(LaunchTimeoutMs)) {
        return {false, false, -1, {}, process.errorString()};
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        return {true, true, -1, QString::fromUtf8(process.readAllStandardOutput()),
                QString::fromUtf8(process.readAllStandardError())};
    }
    const int exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    return {true, false, exitCode, QString::fromUtf8(process.readAllStandardOutput()),
            QString::fromUtf8(process.readAllStandardError())};
}

bool succeeded(const RunResult &run) {
    return run.launched && !run.timedOut && run.exitCode == 0;
}

} // namespace

ProbeResult probeMonitors() {
    ProbeResult result;
    const auto detect = runDdcutil({QStringLiteral("detect")}, DetectTimeoutMs);
    if (!detect.launched) {
        result.outcome = ProbeOutcome::DdcutilMissing;
        result.detail = detect.err;
        return result;
    }
    if (detect.timedOut) {
        result.outcome = ProbeOutcome::Failed;
        result.detail = QCoreApplication::translate("DiSwitch", "ddcutil detect timed out");
        return result;
    }

    result.outcome = ProbeOutcome::Ok;
    for (const auto &display : parseDetect(detect.out)) {
        ProbedMonitor monitor;
        monitor.display = display;
        monitor.isMsi = isMsiE16(display);
        const QString bus = QString::number(display.bus);

        const auto caps = runDdcutil(
            {QStringLiteral("--bus"), bus, QStringLiteral("--terse"), QStringLiteral("capabilities")},
            CommandTimeoutMs);
        if (succeeded(caps)) {
            monitor.sources = inputValues(extractCapabilities(caps.out));
        }

        if (monitor.sources.isEmpty() && monitor.isMsi) {
            const auto read = runDdcutil(
                {QStringLiteral("--bus"), bus, QStringLiteral("--terse"), QStringLiteral("getvcp"),
                 QStringLiteral("60")},
                CommandTimeoutMs);
            if (succeeded(read) && parseCurrentInput(read.out).has_value()) {
                monitor.sources = MsiE16Sources;
            }
        }

        if (!monitor.sources.isEmpty()) result.monitors.append(monitor);
    }
    return result;
}

ToggleResult toggleInput(const Settings &settings) {
    if (!settings.ready()) return {ToggleOutcome::InvalidSettings, 0, {}};

    const auto detect = runDdcutil({QStringLiteral("detect")}, DetectTimeoutMs);
    if (!detect.launched) return {ToggleOutcome::DdcutilMissing, 0, detect.err};
    if (detect.timedOut) return {ToggleOutcome::MonitorUnavailable, 0, {}};

    const auto displays = parseDetect(detect.out);
    const int index = findDisplay(displays, settings.display);
    if (index < 0) return {ToggleOutcome::MonitorUnavailable, 0, {}};
    const QString bus = QString::number(displays.at(index).bus);

    const auto read = runDdcutil(
        {QStringLiteral("--bus"), bus, QStringLiteral("--terse"), QStringLiteral("getvcp"),
         QStringLiteral("60")},
        CommandTimeoutMs);
    if (!read.launched) return {ToggleOutcome::DdcutilMissing, 0, read.err};
    if (!succeeded(read)) return {ToggleOutcome::ReadFailed, 0, read.err.trimmed()};
    const auto current = parseCurrentInput(read.out);
    if (!current) return {ToggleOutcome::ReadFailed, 0, read.err.trimmed()};

    const int target = otherSource(*current, settings.first, settings.second);
    const QString value = QStringLiteral("0x%1").arg(target, 2, 16, QLatin1Char('0'));
    const auto write = runDdcutil(
        {QStringLiteral("--bus"), bus, QStringLiteral("--noverify"), QStringLiteral("setvcp"),
         QStringLiteral("60"), value},
        CommandTimeoutMs);
    if (!write.launched) return {ToggleOutcome::DdcutilMissing, target, write.err};
    if (!succeeded(write)) return {ToggleOutcome::WriteFailed, target, write.err.trimmed()};
    return {ToggleOutcome::Switched, target, {}};
}

QString toggleErrorText(const ToggleResult &result) {
    switch (result.outcome) {
    case ToggleOutcome::Switched:
    case ToggleOutcome::InvalidSettings:
        return {};
    case ToggleOutcome::MonitorUnavailable:
        return QCoreApplication::translate("DiSwitch", "The selected display is unavailable. Check the connection and active input.");
    case ToggleOutcome::DdcutilMissing:
        return QCoreApplication::translate("DiSwitch", "ddcutil not found. Install the ddcutil package.");
    case ToggleOutcome::ReadFailed:
        return QCoreApplication::translate("DiSwitch", "Could not read the current input (VCP 0x60). Switching was cancelled.");
    case ToggleOutcome::WriteFailed:
        return QCoreApplication::translate("DiSwitch", "The monitor rejected the DDC/CI command.");
    }
    return {};
}

} // namespace diswitch
