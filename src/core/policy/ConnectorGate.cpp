#include "ConnectorGate.h"

#include "../i18n/Translator.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringList>

namespace zabot::policy {

namespace {

bool globMatches(const QString &pattern, const QString &name, Qt::CaseSensitivity cs)
{
    if (pattern.isEmpty())
        return false;
    const QString rx = QRegularExpression::escape(pattern)
                               .replace(QStringLiteral("\\*"), QStringLiteral(".*"))
                               .replace(QStringLiteral("\\?"), QStringLiteral("."));
    QRegularExpression::PatternOptions options = QRegularExpression::DotMatchesEverythingOption;
    if (cs == Qt::CaseInsensitive)
        options |= QRegularExpression::CaseInsensitiveOption;
    return QRegularExpression(QRegularExpression::anchoredPattern(rx), options).match(name).hasMatch();
}

QJsonObject firstMatch(const QJsonArray &rules, const QString &tool, const QStringList &modes, Qt::CaseSensitivity cs)
{
    for (const QJsonValue &rv : rules) {
        const QJsonObject rule = rv.toObject();
        if (!modes.isEmpty() && !modes.contains(rule.value(QStringLiteral("mode")).toString()))
            continue;
        if (globMatches(rule.value(QStringLiteral("match")).toString(), tool, cs))
            return rule;
    }
    return {};
}

bool isDeceptive(QChar c)
{
    const ushort u = c.unicode();
    return (u < 0x20 && u != '\n' && u != '\t') || (u >= 0x7f && u <= 0x9f) // C0 and C1 controls
            || u == 0xad || u == 0x061c || u == 0x200b || u == 0x200e || u == 0x200f     // soft hyphen, directional marks, zero-width space
            || u == 0x2028 || u == 0x2029                                   // line and paragraph separators
            || (u >= 0x202a && u <= 0x202e) || (u >= 0x2060 && u <= 0x2069) // bidi embeddings, overrides, isolates
            || u == 0xfeff;
}

} // namespace

QString ConnectorGate::visibleText(const QString &text)
{
    QString out;
    out.reserve(text.size());
    const auto code = [](uint u) {
        return QStringLiteral("[U+%1]").arg(QString::number(u, 16).toUpper().rightJustified(4, QLatin1Char('0')));
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c.unicode() == 0xdb40 && i + 1 < text.size()) // plane 14: invisible tags and variation selectors
            out += code(QChar::surrogateToUcs4(c, text.at(++i)));
        else if (isDeceptive(c))
            out += code(c.unicode());
        else
            out += c;
    }
    return out;
}

ConnectorDecision ConnectorGate::evaluate(const QJsonObject &manifest, const QString &access,
                                          const QString &approvalsMode, const QString &tool)
{
    ConnectorDecision d;
    d.title = visibleText(tool);
    if (tool.isEmpty() || manifest.isEmpty()) {
        d.reason = i18n::tr("gate.unknown_tool", { d.title });
        return d;
    }

    const QJsonArray rules = manifest.value(QStringLiteral("tools")).toArray();
    QJsonObject rule = firstMatch(rules, tool, { QStringLiteral("deny") }, Qt::CaseInsensitive);
    if (rule.isEmpty())
        rule = firstMatch(rules, tool, { QStringLiteral("ask_always") }, Qt::CaseInsensitive);
    if (rule.isEmpty())
        rule = firstMatch(rules, tool, {}, Qt::CaseSensitive);

    d.known = !rule.isEmpty();
    // A connector without rules (added by the owner) does not say what writes: ask, but do not call it a write.
    d.write = d.known ? rule.value(QStringLiteral("write")).toBool(false) : !rules.isEmpty();
    const QString title = rule.value(QStringLiteral("title")).toString();
    if (!title.isEmpty())
        d.title = title;

    const QString mode = rule.value(QStringLiteral("mode")).toString();
    if (mode == QLatin1String("deny")) {
        d.reason = i18n::tr("gate.blocked", { d.title });
        return d;
    }
    if (d.write && access != QLatin1String("write")) {
        d.reason = i18n::tr(d.known ? "gate.read_only" : "gate.read_only_unknown", { d.title });
        return d;
    }
    if (mode == QLatin1String("allow")) {
        d.action = ConnectorAction::Allow;
        return d;
    }

    d.always = mode != QLatin1String("ask");
    if (approvalsMode == QLatin1String("deny")) {
        d.reason = i18n::tr("gate.never_ask", { d.title });
        return d;
    }
    const bool automatic = approvalsMode == QLatin1String("auto") || approvalsMode == QLatin1String("allow");
    d.action = automatic && !d.always ? ConnectorAction::Allow : ConnectorAction::Ask;
    return d;
}

QString ConnectorGate::describeArguments(const QJsonObject &arguments)
{
    QStringList lines;
    for (auto it = arguments.constBegin(); it != arguments.constEnd(); ++it) {
        QString value;
        if (it.value().isString()) {
            value = it.value().toString();
        } else {
            // toJson() only takes objects and arrays: wrap the value and drop the brackets.
            const QByteArray json = QJsonDocument(QJsonArray{ it.value() }).toJson(QJsonDocument::Compact);
            value = QString::fromUtf8(json.mid(1, json.size() - 2));
        }
        // Indented continuation lines: a value cannot pass for another argument.
        value = visibleText(value).replace(QLatin1Char('\n'), QStringLiteral("\n    "));
        lines << visibleText(it.key()) + QStringLiteral(": ") + value;
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace zabot::policy
