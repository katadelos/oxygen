#include "preferences.h"

#include "gold/bundledownload.h"

#include <QGuiApplication>
#include <QLocale>
#include <QSettings>

#include <algorithm>

namespace
{
QString defaultBundleUrl()
{
    const QString configured =
        qEnvironmentVariable("OXYGEN_BUNDLE_URL", OXYGEN_DEFAULT_BUNDLE_URL).trimmed();
    return configured.isEmpty() ? QStringLiteral("https://katadelos.gitlab.io/oxygen-bundles/")
                                : configured;
}
} // namespace

Preferences::Preferences(bool persistent, QObject *parent)
    : QObject(parent), m_persistent(persistent), m_bundleUrl(defaultBundleUrl())
{
    if (persistent) {
        const QSettings settings;
        m_skipFiller = settings.value("skipFiller", false).toBool();
        m_bundleUrl = settings.value("bundleUrl", m_bundleUrl).toString().trimmed();
        m_languageChosen = settings.contains("language");
        setLanguage(settings.value("language", "en").toString());
    }
}

QVariantList Preferences::languages()
{
    QVariantList choices;
    for (const auto &entry : supported) {
        choices.append(QVariantMap{{"code", entry.code}, {"name", entry.name}});
    }
    return choices;
}

bool Preferences::setLanguage(const QString &code)
{
    const auto language = std::find_if(std::begin(supported),
                                       std::end(supported),
                                       [&](const Language &entry) { return code == entry.code; });
    if (language == std::end(supported)) {
        return false;
    }
    if (language == m_language) {
        return true;
    }
    std::unique_ptr<QTranslator> next;
    if (code != "en") {
        next = std::make_unique<QTranslator>();
        if (!next->load(QStringLiteral(":/i18n/oxygen_%1.qm").arg(code))) {
            return false;
        }
    }
    if (m_translator) {
        QCoreApplication::removeTranslator(m_translator.get());
    }
    m_translator = std::move(next);
    if (m_translator) {
        QCoreApplication::installTranslator(m_translator.get());
    }
    m_language = language;
    const QLocale locale(code);
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());
    emit languageChanged();
    emit changed();
    return true;
}

void Preferences::acceptLanguage()
{
    m_languageChosen = true;
    if (m_persistent) {
        QSettings().setValue("language", language());
    }
    emit changed();
}

void Preferences::showLanguageSelection()
{
    m_languageChosen = false;
    emit changed();
}

void Preferences::setSkipFiller(bool skip)
{
    if (m_persistent) {
        QSettings().setValue("skipFiller", skip);
    }
    if (m_skipFiller != skip) {
        m_skipFiller = skip;
        emit skipFillerChanged();
    }
}

// QML invokes this through the Preferences object for draft field values.
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
QString Preferences::bundleUrlError(const QString &address) const
{
    return BundleDownload::urlError(address.trimmed());
}

bool Preferences::setBundleUrl(const QString &address)
{
    const auto selected = address.trimmed();
    if (!selected.isEmpty() && !bundleUrlError(selected).isEmpty()) {
        return false;
    }
    if (m_persistent) {
        QSettings settings;
        if (selected.isEmpty()) {
            settings.remove("bundleUrl");
        } else {
            settings.setValue("bundleUrl", selected);
        }
    }
    const auto effective = selected.isEmpty() ? defaultBundleUrl() : selected;
    if (m_bundleUrl != effective) {
        m_bundleUrl = effective;
        emit bundleUrlChanged();
        emit changed();
    }
    return true;
}
