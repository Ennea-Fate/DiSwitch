#pragma once

#include "logic.h"

#include <QString>

#include <optional>

namespace diswitch {

// ~/.config/diswitch/settings.json (or $XDG_CONFIG_HOME/diswitch/settings.json).
QString configFilePath();

QByteArray settingsToJson(const Settings &settings);
std::optional<Settings> settingsFromJson(const QByteArray &json);

std::optional<Settings> loadSettings();
bool writeSettings(const Settings &settings);

} // namespace diswitch
