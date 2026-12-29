#include <QCoreApplication>
#include "logic.h"

#include <QKeySequence>
#include <QRegularExpression>
#include <QStringList>

namespace diswitch {

bool Settings::usable() const {
    return display.isValid() && !hotkey.isEmpty()
        && !QKeySequence::fromString(hotkey, QKeySequence::PortableText).isEmpty();
}

bool Settings::ready() const {
    return usable() && first > 0 && first < 256 && second > 0 && second < 256 && first != second;
}

namespace {

bool isHexDigit(QChar ch) {
    const ushort value = ch.unicode();
    return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f')
        || (value >= 'A' && value <= 'F');
}

QString fieldValue(const QString &line) {
    const int colon = line.indexOf(QLatin1Char(':'));
    return colon < 0 ? QString() : line.mid(colon + 1).trimmed();
}

std::optional<int> parseTerseNumber(const QString &token) {
    QString text = token.trimmed();
    if (text.isEmpty()) return std::nullopt;
    if (text.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) text = text.mid(2);
    else if (text.startsWith(QLatin1Char('x'), Qt::CaseInsensitive)) text = text.mid(1);
    bool ok = false;
    const int value = text.toInt(&ok, 16);
    if (!ok) return std::nullopt;
    return value;
}

} // namespace

QVector<DdcDisplay> parseDetect(const QString &output) {
    static const QRegularExpression displayHeading(QStringLiteral("^Display\\s+(\\d+)$"));
    static const QRegularExpression busPattern(QStringLiteral("/dev/i2c-(\\d+)"));
    static const QRegularExpression productHex(QStringLiteral("0x([0-9a-fA-F]+)"));

    QVector<DdcDisplay> result;
    DdcDisplay current;
    bool inside = false;

    const auto flush = [&] {
        if (inside && current.bus > 0) result.append(current);
        current = DdcDisplay{};
        inside = false;
    };

    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;

        const auto heading = displayHeading.match(line);
        if (heading.hasMatch()) {
            flush();
            inside = true;
            current.number = heading.captured(1).toInt();
            continue;
        }
        if (!inside) continue;

        if (line.startsWith(QStringLiteral("I2C bus:"))) {
            const auto match = busPattern.match(line);
            if (match.hasMatch()) current.bus = match.captured(1).toInt();
        } else if (line.startsWith(QStringLiteral("DRM_connector:"))
                   || line.startsWith(QStringLiteral("DRM connector:"))) {
            current.connector = fieldValue(line);
        } else if (line.startsWith(QStringLiteral("Mfg id:"))) {
            // "MSI - Micro-Star International Co., Ltd." -> "MSI"
            current.mfg = fieldValue(line).section(QLatin1Char(' '), 0, 0);
        } else if (line.startsWith(QStringLiteral("Model:"))) {
            current.model = fieldValue(line);
        } else if (line.startsWith(QStringLiteral("Product code:"))) {
            const QString value = fieldValue(line);
            const auto match = productHex.match(value);
            if (match.hasMatch()) {
                current.productCode = match.captured(1).toInt(nullptr, 16);
            } else {
                current.productCode = value.section(QLatin1Char(' '), 0, 0).toInt();
            }
        } else if (line.startsWith(QStringLiteral("Serial number:"))) {
            current.serial = fieldValue(line);
        }
    }
    flush();
    return result;
}

DisplayInfo toDisplayInfo(const DdcDisplay &display) {
    DisplayInfo info;
    info.bus = display.bus;
    info.connector = display.connector;
    info.mfg = display.mfg;
    info.model = display.model;
    info.productCode = display.productCode;
    info.serial = display.serial;
    return info;
}

QVector<int> inputValues(const QString &capabilities) {
    // Same algorithm as the Windows build: locate "vcp(", then the "60(...)" entry.
    const QString text = capabilities.toLower().simplified();
    QString rest;
    int from = 0;
    while (true) {
        const int at = text.indexOf(QStringLiteral("vcp"), from);
        if (at < 0) return {};
        int cursor = at + 3;
        while (cursor < text.size() && text.at(cursor) == QLatin1Char(' ')) ++cursor;
        if (cursor < text.size() && text.at(cursor) == QLatin1Char('(')) {
            rest = text.mid(cursor + 1);
            break;
        }
        from = at + 3;
    }

    while (true) {
        rest = rest.trimmed();
        int end = 0;
        while (end < rest.size() && isHexDigit(rest.at(end))) ++end;
        if (end == 0) return {};
        const QString feature = rest.left(end);
        rest = rest.mid(end).trimmed();
        if (rest.startsWith(QLatin1Char('('))) {
            const int close = rest.indexOf(QLatin1Char(')'));
            if (close < 0) return {};
            if (feature == QStringLiteral("60")) {
                QVector<int> values;
                const QStringList tokens =
                    rest.mid(1, close - 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString &token : tokens) {
                    bool ok = false;
                    const int value = token.toInt(&ok, 16);
                    if (ok && value > 0 && value < 256 && !values.contains(value) && values.size() < 32) {
                        values.append(value);
                    }
                }
                return values;
            }
            rest = rest.mid(close + 1);
        }
    }
}

QString extractCapabilities(const QString &output) {
    // `ddcutil --terse capabilities` prints "Unparsed capabilities string: (prot(...))".
    const int start = output.indexOf(QLatin1Char('('));
    if (start < 0) return {};
    return output.mid(start).trimmed();
}

std::optional<int> parseCurrentInput(const QString &output) {
    static const QRegularExpression terse(
        QStringLiteral("^VCP\\s+60\\s+(SNC|CNC|C|T|ERR)\\b(.*)$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression normalSimple(
        QStringLiteral("\\(\\s*sl\\s*=\\s*(?:0[xX]|x)?([0-9a-fA-F]+)\\s*\\)"));
    static const QRegularExpression normalLegacy(
        QStringLiteral("\\((?:0[xX]|x)?([0-9a-fA-F]+)\\)\\s*$"));

    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;

        const auto match = terse.match(line);
        if (match.hasMatch()) {
            const QString type = match.captured(1).toUpper();
            const QStringList parts =
                match.captured(2).trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (type == QStringLiteral("ERR") || type == QStringLiteral("T")) return std::nullopt;
            if (type == QStringLiteral("SNC") || type == QStringLiteral("CNC")) {
                if (parts.isEmpty()) continue;
                // Non-continuous: "x<sl>" for simple/extended NC, "x<mh> x<ml> x<sh> x<sl>"
                // for complex NC. In both cases the current value is the last field.
                return parseTerseNumber(parts.last());
            }
            if (type == QStringLiteral("C")) {
                if (parts.isEmpty()) continue;
                // Continuous features are printed in decimal: "VCP 10 C 50 100".
                bool ok = false;
                const int value = parts.first().toInt(&ok, 10);
                return ok ? std::optional<int>(value) : std::nullopt;
            }
            continue;
        }

        // Fallback for the human-readable output of older ddcutil versions:
        //   VCP code 0x60 (Input Source): DisplayPort-1 (sl=0x0f)
        //   VCP code 0x60 (Input Source): DisplayPort-1 (0x0f)
        if (!line.contains(QStringLiteral("VCP code 0x60"), Qt::CaseInsensitive)
            && !line.contains(QStringLiteral("VCP code x60"), Qt::CaseInsensitive)) {
            continue;
        }
        const auto simple = normalSimple.match(line);
        if (simple.hasMatch()) return parseTerseNumber(simple.captured(1));
        const auto legacy = normalLegacy.match(line);
        if (legacy.hasMatch()) return parseTerseNumber(legacy.captured(1));
    }
    return std::nullopt;
}

int otherSource(int current, int first, int second) {
    return current == first ? second : first;
}

bool isMsiE16(const DdcDisplay &display) {
    return display.productCode == 0x5dd2
        || display.model.contains(QStringLiteral("MAG 322U"), Qt::CaseInsensitive);
}

int findDisplay(const QVector<DdcDisplay> &detected, const DisplayInfo &saved) {
    if (!saved.isValid()) return -1;

    const auto serialMatches = [&saved](const DdcDisplay &display) {
        return saved.serial.isEmpty() || display.serial.isEmpty()
            || saved.serial == display.serial;
    };
    const auto modelMatches = [&saved](const DdcDisplay &display) {
        return !saved.model.isEmpty() && display.model.compare(saved.model, Qt::CaseInsensitive) == 0
            && (saved.mfg.isEmpty() || display.mfg.compare(saved.mfg, Qt::CaseInsensitive) == 0);
    };

    // 1. Same bus and the same monitor on it (bus numbers can be reused after re-plugging).
    if (saved.bus > 0) {
        for (int index = 0; index < detected.size(); ++index) {
            const auto &display = detected.at(index);
            if (display.bus != saved.bus) continue;
            if (saved.model.isEmpty() || (modelMatches(display) && serialMatches(display))) {
                return index;
            }
        }
    }

    // 2. The monitor moved to another bus: accept an unambiguous model match.
    if (!saved.model.isEmpty()) {
        int found = -1;
        int matches = 0;
        for (int index = 0; index < detected.size(); ++index) {
            const auto &display = detected.at(index);
            if (modelMatches(display) && serialMatches(display)) {
                found = index;
                ++matches;
            }
        }
        if (matches == 1) return found;
    }
    return -1;
}

QString sourceName(int code, bool isMsiE16Device) {
    switch (code) {
    case 0x0f: return QStringLiteral("DisplayPort");
    case 0x10:
        return isMsiE16Device ? QStringLiteral("USB‑C") : QStringLiteral("DisplayPort 2");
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

} // namespace diswitch
