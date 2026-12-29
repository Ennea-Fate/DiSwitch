#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace diswitch {

QString configFilePath() {
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return QDir(base).filePath(QStringLiteral("diswitch/settings.json"));
}

QByteArray settingsToJson(const Settings &settings) {
    const QJsonObject display{
        {QStringLiteral("bus"), settings.display.bus},
        {QStringLiteral("connector"), settings.display.connector},
        {QStringLiteral("mfg"), settings.display.mfg},
        {QStringLiteral("model"), settings.display.model},
        {QStringLiteral("productCode"), settings.display.productCode},
        {QStringLiteral("serial"), settings.display.serial},
    };
    const QJsonObject root{
        {QStringLiteral("display"), display},
        {QStringLiteral("sources"), QJsonArray{settings.first, settings.second}},
        {QStringLiteral("hotkey"), settings.hotkey},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

std::optional<Settings> settingsFromJson(const QByteArray &json) {
    QJsonParseError error{};
    const auto document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return std::nullopt;
    const auto root = document.object();

    Settings result;
    const auto displayValue = root.value(QStringLiteral("display"));
    if (displayValue.isObject()) {
        const auto display = displayValue.toObject();
        result.display.bus = display.value(QStringLiteral("bus")).toInt();
        result.display.connector = display.value(QStringLiteral("connector")).toString();
        result.display.mfg = display.value(QStringLiteral("mfg")).toString();
        result.display.model = display.value(QStringLiteral("model")).toString();
        result.display.productCode = display.value(QStringLiteral("productCode")).toInt();
        result.display.serial = display.value(QStringLiteral("serial")).toString();
    }

    const auto sources = root.value(QStringLiteral("sources")).toArray();
    if (sources.size() >= 2) {
        result.first = sources.at(0).toInt();
        result.second = sources.at(1).toInt();
    } else if (sources.size() == 1) {
        result.first = sources.at(0).toInt();
    } else if (root.value(QStringLiteral("source")).isDouble()) {
        // Older single-target layout: keep it as "Вход 1" for the settings dialog.
        result.first = root.value(QStringLiteral("source")).toInt();
    }

    result.hotkey = root.value(QStringLiteral("hotkey")).toString();
    if (!result.usable()) return std::nullopt;
    return result;
}

std::optional<Settings> loadSettings() {
    QFile file(configFilePath());
    if (!file.exists()) {
        const auto base = QFileInfo(file).dir().absolutePath() + QStringLiteral("/..");
        file.setFileName(QDir::cleanPath(base + QStringLiteral("/portkey/settings.json")));
    }
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    return settingsFromJson(file.readAll());
}

bool writeSettings(const Settings &settings) {
    const auto path = configFilePath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const auto bytes = settingsToJson(settings);
    return file.write(bytes) == bytes.size() && file.commit();
}

} // namespace diswitch
