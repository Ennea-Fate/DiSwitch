#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <optional>

namespace diswitch {

// Monitor identity stored in settings and reported by `ddcutil detect`.
struct DisplayInfo {
    int bus = 0;             // /dev/i2c-N
    QString connector;       // DRM connector, e.g. card1-DP-1
    QString mfg;             // 3-letter PnP id, e.g. MSI
    QString model;           // EDID model name
    int productCode = 0;     // EDID product code, e.g. 0x5dd2
    QString serial;          // EDID "Serial number" (ASCII), may be empty

    bool isValid() const { return bus > 0 || !model.isEmpty(); }
};

struct Settings {
    DisplayInfo display;
    int first = 0;           // target input 1, VCP 0x60 code
    int second = 0;          // target input 2, VCP 0x60 code
    QString hotkey;          // QKeySequence::PortableText

    // Enough data to reopen the settings dialog.
    bool usable() const;

    // Both targets are known and different, so the hotkey has a real destination.
    bool ready() const;
};

// One block of `ddcutil detect` output.
struct DdcDisplay {
    int number = 0;          // "Display N"
    int bus = 0;             // /dev/i2c-N
    QString connector;
    QString mfg;
    QString model;
    int productCode = 0;
    QString serial;
};

QVector<DdcDisplay> parseDetect(const QString &output);
DisplayInfo toDisplayInfo(const DdcDisplay &display);
QVector<int> inputValues(const QString &capabilities);
QString extractCapabilities(const QString &output);
std::optional<int> parseCurrentInput(const QString &output);
int otherSource(int current, int first, int second);
int findDisplay(const QVector<DdcDisplay> &detected, const DisplayInfo &saved);
QString sourceName(int code, bool isMsiE16);
bool isMsiE16(const DdcDisplay &display);

} // namespace diswitch
