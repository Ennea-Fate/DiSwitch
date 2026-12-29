#pragma once

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

// Use the same embedded catalogs on both platforms. English is the source language.
inline void installLanguage(QCoreApplication &app) {
    const auto overrideName = qEnvironmentVariable("DISWITCH_LANG");
    const auto locale = overrideName.isEmpty() ? QLocale::system() : QLocale(overrideName);
    auto *translator = new QTranslator(&app);
    if (translator->load(locale, QStringLiteral("diswitch"), QStringLiteral("_"),
                         QStringLiteral(":/i18n"))) {
        app.installTranslator(translator);
    }
}
