#pragma once

#include "logic.h"

#include <QString>
#include <QVector>

namespace diswitch {

enum class ToggleOutcome {
    Switched,
    MonitorUnavailable,
    DdcutilMissing,
    ReadFailed,
    WriteFailed,
    InvalidSettings,
};

struct ToggleResult {
    ToggleOutcome outcome = ToggleOutcome::InvalidSettings;
    int target = 0;          // input code written to VCP 0x60, when known
    QString detail;          // stderr of ddcutil, for diagnostics
};

struct ProbedMonitor {
    DdcDisplay display;
    QVector<int> sources;
    bool isMsi = false;
};

enum class ProbeOutcome {
    Ok,
    DdcutilMissing,
    Failed,
};

struct ProbeResult {
    ProbeOutcome outcome = ProbeOutcome::Failed;
    QVector<ProbedMonitor> monitors;
    QString detail;
};

// Runs `ddcutil detect`, then queries the capabilities of every monitor.
// Blocking: call from a worker thread.
ProbeResult probeMonitors();

// Reads the active input (VCP 0x60) and switches to the other of the two targets.
// Blocking: call from a worker thread. Uses the ddcutil executable from PATH.
ToggleResult toggleInput(const Settings &settings);

// Human-readable error for notifications and CLI, empty when the switch succeeded.
QString toggleErrorText(const ToggleResult &result);

} // namespace diswitch
