#ifndef OXYGEN_PREFERENCES_H
#define OXYGEN_PREFERENCES_H
#include <QObject>
#include <QTranslator>
#include <QVariantList>

#include <memory>

class Preferences : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString language READ language NOTIFY languageChanged)
    Q_PROPERTY(QString languageName READ languageName NOTIFY languageChanged)
    Q_PROPERTY(bool languageChosen READ languageChosen NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(bool skipFiller READ skipFiller NOTIFY skipFillerChanged)
    Q_PROPERTY(QString bundleUrl READ bundleUrl NOTIFY bundleUrlChanged)
  public:
    explicit Preferences(bool persistent, QObject *parent = nullptr);

    QString language() const { return QString::fromLatin1(m_language->code); }

    QString languageName() const { return QString::fromUtf8(m_language->name); }

    bool languageChosen() const { return m_languageChosen; }

    static QVariantList languages();
    Q_INVOKABLE bool setLanguage(const QString &code);
    Q_INVOKABLE void acceptLanguage();
    Q_INVOKABLE void showLanguageSelection();

    void setPersistent(bool persistent) { m_persistent = persistent; }

    bool skipFiller() const { return m_skipFiller; }

    void setSkipFiller(bool skip);

    QString bundleUrl() const { return m_bundleUrl; }

    Q_INVOKABLE QString bundleUrlError(const QString &address) const;
    bool setBundleUrl(const QString &address);
  signals:
    void changed();
    void languageChanged();
    void skipFillerChanged();
    void bundleUrlChanged();

  private:
    struct Language {
        const char *code;
        const char *name;
    };

    static constexpr Language supported[] = {
        {"en", "English"},  {"bg", "Български"},      {"cs", "Čeština"},    {"da", "Dansk"},
        {"de", "Deutsch"},  {"et", "Eesti"},          {"el", "Ελληνικά"},   {"es", "Español"},
        {"fr", "Français"}, {"ga", "Gaeilge"},        {"hr", "Hrvatski"},   {"it", "Italiano"},
        {"lv", "Latviešu"}, {"lb", "Lëtzebuergesch"}, {"lt", "Lietuvių"},   {"hu", "Magyar"},
        {"mt", "Malti"},    {"nl", "Nederlands"},     {"pl", "Polski"},     {"pt", "Português"},
        {"ro", "Română"},   {"ru", "Русский"},        {"sk", "Slovenčina"}, {"sl", "Slovenščina"},
        {"fi", "Suomi"},    {"sv", "Svenska"},        {"tr", "Türkçe"},     {"uk", "Українська"},
        {"ur", "اردو"},     {"ar", "العربية"},        {"hi", "हिन्दी"},      {"zh", "简体中文"},
        {"ja", "日本語"},
    };
    const Language *m_language = &supported[0];
    bool m_persistent = false, m_languageChosen = false;
    bool m_skipFiller = false;
    QString m_bundleUrl;
    std::unique_ptr<QTranslator> m_translator;
};

#endif
