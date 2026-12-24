#include "traceview/languagemanager.h"

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>

namespace traceview {

namespace {
constexpr const char* kSettingsKey = "appearance/language";
constexpr const char* kDefaultLanguageId = "en";
}  // namespace

LanguageManager& LanguageManager::instance() {
    static LanguageManager manager;
    return manager;
}

LanguageManager::LanguageManager() {
    // English is the source text; its catalog holds only the plural forms.
    registerLanguage({"en", "English", ":/translations/traceview_en.qm"});
    registerLanguage({"pt_BR", "Português (Brasil)", ":/translations/traceview_pt_BR.qm"});
    registerLanguage({"es", "Español", ":/translations/traceview_es.qm"});
    registerLanguage({"fr", "Français", ":/translations/traceview_fr.qm"});
    registerLanguage({"de", "Deutsch", ":/translations/traceview_de.qm"});
    registerLanguage({"it", "Italiano", ":/translations/traceview_it.qm"});
    registerLanguage({"ru", "Русский", ":/translations/traceview_ru.qm"});
    registerLanguage({"zh_CN", "中文(简体)", ":/translations/traceview_zh_CN.qm"});
    registerLanguage({"ja", "日本語", ":/translations/traceview_ja.qm"});

    const QSettings settings;
    int idx = indexOf(settings.value(kSettingsKey).toString());
    if (idx < 0) {
        // No saved preference yet -- try the system locale, first by full
        // name (e.g. "pt_BR") then by language only (e.g. "pt"), before
        // falling back to the default.
        const QString systemName = QLocale::system().name();
        idx = indexOf(systemName);
        if (idx < 0) {
            idx = indexOf(systemName.section('_', 0, 0));
        }
    }
    m_currentIndex = idx >= 0 ? idx : indexOf(kDefaultLanguageId);
    if (m_currentIndex < 0) {
        m_currentIndex = 0;
    }
}

const LanguageInfo& LanguageManager::currentLanguage() const {
    return m_languages[m_currentIndex];
}

QVector<LanguageInfo> LanguageManager::availableLanguages() const {
    return m_languages;
}

void LanguageManager::registerLanguage(const LanguageInfo& language) {
    if (indexOf(language.id) >= 0) {
        return;
    }
    m_languages.append(language);
}

void LanguageManager::setLanguage(const QString& id) {
    const int idx = indexOf(id);
    if (idx < 0) {
        return;
    }
    m_currentIndex = idx;

    QSettings settings;
    settings.setValue(kSettingsKey, id);

    applyCurrentLanguage();
}

void LanguageManager::applyCurrentLanguage() {
    if (auto* app = qApp) {
        app->removeTranslator(&m_appTranslator);
        app->removeTranslator(&m_qtTranslator);

        const LanguageInfo& language = currentLanguage();
        if (!language.qmResourcePath.isEmpty() && m_appTranslator.load(language.qmResourcePath)) {
            app->installTranslator(&m_appTranslator);
        }

        // Qt's own "qt_<locale>.qm", so native dialog buttons follow the
        // language too. Missing on some installs; load() then just fails.
        const QString qtTranslationsPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
        if (m_qtTranslator.load(QString("qt_%1").arg(language.id), qtTranslationsPath)) {
            app->installTranslator(&m_qtTranslator);
        }
    }
    emit languageChanged(currentLanguage());
}

int LanguageManager::indexOf(const QString& id) const {
    for (int i = 0; i < m_languages.size(); ++i) {
        if (m_languages[i].id == id) {
            return i;
        }
    }
    return -1;
}

}  // namespace traceview
