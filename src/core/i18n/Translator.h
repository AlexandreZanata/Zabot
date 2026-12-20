#pragma once

#include <QString>
#include <QStringList>

namespace zabot::i18n {

enum class Lang { Pt, En };

// Thread-safe runtime i18n catalog for user-facing PT-BR and EN messages (ADR-0016).
class Translator
{
public:
    static Lang current();
    static QString currentCode();          // "pt" or "en"
    static void setLanguage(Lang lang);
    static bool setLanguageCode(const QString &code);
    static Lang detectFromEnvironment();   // ZABOT_LANG, then LC_ALL / LANG (defaults to Pt)

    // Translates a stable message key and substitutes %1, %2, ... placeholders in order.
    static QString tr(const char *key, const QStringList &args = {});
    static QString trFor(Lang lang, const char *key, const QStringList &args = {});

    // Exposed for parity tests verifying every key has both PT-BR and EN entries.
    static QStringList allKeys();
};

inline QString tr(const char *key, const QStringList &args = {})
{
    return Translator::tr(key, args);
}

} // namespace zabot::i18n
