#include "MarkdownSupport.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QUrl>

namespace zabot {

MarkdownSupport::MarkdownSupport(QObject *parent) : QObject(parent) {}

static QString inlineHtml(const QString &raw)
{
    QString t = raw.toHtmlEscaped();
    // Code spans first so their content is not formatted further.
    QStringList codes;
    QRegularExpression codeRe(QStringLiteral("`([^`]+)`"));
    {
        QString out;
        int last = 0;
        auto it = codeRe.globalMatch(t);
        while (it.hasNext()) {
            const auto m = it.next();
            codes << m.captured(1);
            out += t.mid(last, m.capturedStart() - last);
            out += QStringLiteral("\x01%1\x02").arg(codes.size() - 1);
            last = m.capturedEnd();
        }
        out += t.mid(last);
        t = out;
    }
    // Images and links.
    t.replace(QRegularExpression(QStringLiteral("!\\[([^\\]]*)\\]\\(([^)\\s]+)(?:\\s+\"([^\"]*)\")?\\)")),
              QStringLiteral("<img src=\"\\2\" alt=\"\\1\"/>"));
    t.replace(QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)\\)")),
              QStringLiteral("<a href=\"\\2\">\\1</a>"));
    t.replace(QRegularExpression(QStringLiteral("\\*\\*([^*]+)\\*\\*")), QStringLiteral("<b>\\1</b>"));
    t.replace(QRegularExpression(QStringLiteral("__([^_]+)__")), QStringLiteral("<b>\\1</b>"));
    t.replace(QRegularExpression(QStringLiteral("~~([^~]+)~~")), QStringLiteral("<s>\\1</s>"));
    t.replace(QRegularExpression(QStringLiteral("(?<!\\*)\\*([^*\\n]+)\\*(?!\\*)")), QStringLiteral("<i>\\1</i>"));
    t.replace(QRegularExpression(QStringLiteral("(?<![_\\w])_([^_\\n]+)_(?![_\\w])")), QStringLiteral("<i>\\1</i>"));
    // Autolinks.
    t.replace(QRegularExpression(QStringLiteral("(^|[\\s(])(https?://[^\\s<)]+)")),
              QStringLiteral("\\1<a href=\"\\2\">\\2</a>"));
    t.replace(QStringLiteral("\n"), QStringLiteral("<br/>"));
    for (int i = 0; i < codes.size(); ++i)
        t.replace(QStringLiteral("\x01%1\x02").arg(i), QStringLiteral("<code>%1</code>").arg(codes.value(i)));
    return t;
}

static QString stripInline(const QString &raw)
{
    QString t = raw;
    t.remove(QRegularExpression(QStringLiteral("!\\[([^\\]]*)\\]\\([^)]*\\)")));
    t.replace(QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]\\([^)]*\\)")), QStringLiteral("\\1"));
    t.remove(QRegularExpression(QStringLiteral("[`*~_]")));
    return t;
}

QVariantList MarkdownSupport::parseBlocks(const QString &text)
{
    QVariantList out;
    const QString normalized = QString(text).replace("\r\n", "\n").replace('\r', '\n');
    const QStringList lines = normalized.split('\n');

    QStringList para;
    auto flushPara = [&]() {
        while (!para.isEmpty() && para.last().trimmed().isEmpty())
            para.removeLast();
        if (para.isEmpty())
            return;
        const QString joined = para.join('\n');
        para.clear();
        // Heading inside paragraph start?
        static const QRegularExpression headingRe(QStringLiteral("^(#{1,6})\\s+(.*)$"));
        const auto hm = headingRe.match(joined);
        QVariantMap b;
        if (hm.hasMatch()) {
            b.insert("type", "text");
            b.insert("level", hm.captured(1).size());
            b.insert("html", QStringLiteral("<h%1>%2</h%1>").arg(hm.captured(1).size()).arg(inlineHtml(hm.captured(2))));
        } else {
            b.insert("type", "text");
            b.insert("level", 0);
            b.insert("html", QStringLiteral("<p>%1</p>").arg(inlineHtml(joined)));
        }
        out.append(b);
    };

    static const QRegularExpression headingRe(QStringLiteral("^(#{1,6})\\s+(.*)$"));
    static const QRegularExpression hrRe(QStringLiteral("^\\s{0,3}((\\*\\s*){3,}|(-\\s*){3,}|(_\\s*){3,})$"));
    static const QRegularExpression fenceRe(QStringLiteral("^\\s*```\\s*([A-Za-z0-9_+#.-]*)\\s*$"));
    static const QRegularExpression mathFenceRe(QStringLiteral("^\\s*\\$\\$\\s*$"));
    static const QRegularExpression imgRe(QStringLiteral("^\\s*!\\[([^\\]]*)\\]\\(([^)\\s]+)(?:\\s+\"([^\"]*)\")?\\)\\s*$"));
    static const QRegularExpression detailsOpenRe(QStringLiteral("^\\s*<details(?:\\s+open)?>\\s*(?:<summary>(.*?)</summary>)?\\s*(.*)$"),
                                                  QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tableSepRe(QStringLiteral("^\\s*\\|?\\s*:?-{2,}:?\\s*(\\|\\s*:?-{2,}:?\\s*)*\\|?\\s*$"));

    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i);
        const QString trimmed = line.trimmed();

        const auto fm = fenceRe.match(line);
        if (fm.hasMatch()) {
            flushPara();
            const QString lang = fm.captured(1).toLower();
            QStringList body;
            ++i;
            while (i < lines.size() && !lines.at(i).trimmed().startsWith(QLatin1String("```"))) {
                body << lines.at(i);
                ++i;
            }
            QVariantMap b;
            const QString code = body.join('\n');
            if (lang == QLatin1String("mermaid")) {
                b.insert("type", "mermaid");
                b.insert("text", code);
                b.insert("open", false);
            } else if (lang == QLatin1String("math")) {
                b.insert("type", "math");
                b.insert("tex", code);
                b.insert("html", QStringLiteral("<span class=\"math\">%1</span>").arg(code.toHtmlEscaped()));
            } else {
                b.insert("type", "code");
                b.insert("language", lang);
                b.insert("text", code);
            }
            out.append(b);
            continue;
        }

        if (mathFenceRe.match(line).hasMatch()) {
            flushPara();
            QStringList body;
            ++i;
            while (i < lines.size() && !mathFenceRe.match(lines.at(i)).hasMatch()) {
                body << lines.at(i);
                ++i;
            }
            QVariantMap b;
            b.insert("type", "math");
            b.insert("tex", body.join('\n'));
            b.insert("html", QStringLiteral("<span class=\"math\">%1</span>").arg(body.join('\n').toHtmlEscaped()));
            out.append(b);
            continue;
        }

        if (trimmed.isEmpty()) {
            flushPara();
            continue;
        }

        if (hrRe.match(line).hasMatch()) {
            flushPara();
            QVariantMap b;
            b.insert("type", "rule");
            out.append(b);
            continue;
        }

        // Table: header row + separator row.
        if (line.contains('|') && i + 1 < lines.size() && tableSepRe.match(lines.at(i + 1)).hasMatch()) {
            flushPara();
            auto splitRow = [](const QString &rowLine) {
                QString s = rowLine.trimmed();
                if (s.startsWith('|')) s.remove(0, 1);
                if (s.endsWith('|')) s.chop(1);
                QStringList cells;
                for (const QString &c : s.split('|'))
                    cells << inlineHtml(c.trimmed());
                return cells;
            };
            const QStringList header = splitRow(line);
            QStringList sep = lines.at(i + 1).split('|');
            QVariantList aligns;
            for (const QString &s : sep) {
                const QString t = s.trimmed();
                if (t.startsWith(':') && t.endsWith(':')) aligns << "center";
                else if (t.endsWith(':')) aligns << "right";
                else aligns << "left";
            }
            QVariantList rows;
            i += 2;
            while (i < lines.size() && lines.at(i).contains('|') && !lines.at(i).trimmed().isEmpty()) {
                rows << QVariant(splitRow(lines.at(i)));
                ++i;
            }
            --i;
            QVariantMap b;
            b.insert("type", "table");
            b.insert("columns", header.size());
            b.insert("header", header);
            b.insert("aligns", aligns);
            b.insert("rows", rows);
            out.append(b);
            continue;
        }

        // Blockquote / callout.
        if (trimmed.startsWith('>')) {
            flushPara();
            QStringList qlines;
            while (i < lines.size() && lines.at(i).trimmed().startsWith('>')) {
                QString q = lines.at(i).trimmed();
                q = q.mid(1);
                if (q.startsWith(' ')) q.remove(0, 1);
                qlines << q;
                ++i;
            }
            --i;
            QString callout;
            static const QRegularExpression calloutRe(QStringLiteral("^\\[!(NOTE|TIP|IMPORTANT|WARNING|CAUTION)\\]\\s*(.*)$"),
                                                      QRegularExpression::CaseInsensitiveOption);
            if (!qlines.isEmpty()) {
                const auto cm = calloutRe.match(qlines.first());
                if (cm.hasMatch()) {
                    callout = cm.captured(1).toUpper();
                    qlines[0] = cm.captured(2);
                }
            }
            QVariantMap b;
            b.insert("type", "quote");
            b.insert("callout", callout);
            b.insert("html", inlineHtml(qlines.join('\n')));
            out.append(b);
            continue;
        }

        // Standalone image.
        const auto im = imgRe.match(line);
        if (im.hasMatch()) {
            flushPara();
            QVariantMap b;
            b.insert("type", "image");
            b.insert("alt", im.captured(1));
            b.insert("source", im.captured(2));
            b.insert("title", im.captured(3));
            b.insert("html", QStringLiteral("<img src=\"%1\" alt=\"%2\"/>").arg(im.captured(2), im.captured(1)));
            out.append(b);
            continue;
        }

        // <details> blocks (inline or multi-line).
        const auto dm = detailsOpenRe.match(line);
        if (dm.hasMatch()) {
            flushPara();
            QString summary = dm.captured(1);
            const bool open = line.contains(QRegularExpression(QStringLiteral("<details\\s+open"), QRegularExpression::CaseInsensitiveOption));
            QString inner = dm.captured(2);
            if (!inner.contains(QLatin1String("</details>"), Qt::CaseInsensitive)) {
                ++i;
                while (i < lines.size() && !lines.at(i).contains(QLatin1String("</details>"), Qt::CaseInsensitive)) {
                    inner += "\n" + lines.at(i);
                    ++i;
                }
                if (i < lines.size()) {
                    inner += "\n" + lines.at(i).section(QStringLiteral("</details>"), 0, 0);
                }
            } else {
                inner = inner.section(QStringLiteral("</details>"), 0, 0);
            }
            QVariantMap b;
            b.insert("type", "details");
            b.insert("open", open);
            b.insert("summary", summary.trimmed());
            b.insert("blocks", parseBlocks(inner.trimmed()));
            out.append(b);
            continue;
        }

        // Footnote definitions.
        if (trimmed.startsWith("[^") && trimmed.contains("]:")) {
            flushPara();
            QStringList foot;
            while (i < lines.size() && lines.at(i).trimmed().startsWith("[^") && lines.at(i).contains("]:")) {
                const QString l = lines.at(i).trimmed();
                foot << l.mid(l.indexOf("]:") + 2).trimmed();
                ++i;
            }
            --i;
            QVariantMap b;
            b.insert("type", "footnotes");
            b.insert("html", QStringLiteral("<p>%1</p>").arg(inlineHtml(foot.join('\n'))));
            out.append(b);
            continue;
        }

        // Math block $$...$$ on one line.
        if (trimmed.startsWith("$$") && trimmed.endsWith("$$") && trimmed.size() > 4) {
            flushPara();
            const QString tex = trimmed.mid(2, trimmed.size() - 4).trimmed();
            QVariantMap b;
            b.insert("type", "math");
            b.insert("tex", tex);
            b.insert("html", QStringLiteral("<span class=\"math\">%1</span>").arg(tex.toHtmlEscaped()));
            out.append(b);
            continue;
        }

        // Single-line heading.
        const auto hm = headingRe.match(trimmed);
        if (hm.hasMatch()) {
            flushPara();
            QVariantMap b;
            const int lvl = hm.captured(1).size();
            b.insert("type", "text");
            b.insert("level", lvl);
            b.insert("html", QStringLiteral("<h%1>%2</h%1>").arg(lvl).arg(inlineHtml(hm.captured(2))));
            out.append(b);
            continue;
        }

        para << line;
    }
    flushPara();
    return out;
}

QVariantList MarkdownSupport::blocks(const QString &text) const
{
    return parseBlocks(text);
}

QString MarkdownSupport::plainText(const QString &text) const
{
    const QVariantList bs = parseBlocks(text);
    QStringList parts;
    for (const QVariant &v : bs) {
        const QVariantMap b = v.toMap();
        const QString type = b.value("type").toString();
        if (type == "code" || type == "mermaid")
            parts << b.value("text").toString();
        else if (type == "math")
            parts << b.value("tex").toString();
        else if (type == "table") {
            QStringList rows;
            rows << b.value("header").toStringList().join("\t");
            for (const QVariant &r : b.value("rows").toList())
                rows << r.toStringList().join("\t");
            parts << rows.join('\n');
        } else if (type == "details") {
            QStringList inner;
            for (const QVariant &iv : b.value("blocks").toList()) {
                QString h = iv.toMap().value("html").toString();
                h.remove(QRegularExpression(QStringLiteral("<[^>]+>")));
                if (!h.isEmpty()) inner << h;
            }
            parts << inner.join("\n");
        } else {
            QString html = b.value("html").toString();
            html.remove(QRegularExpression(QStringLiteral("<[^>]+>")));
            parts << html;
        }
    }
    return parts.join("\n\n").trimmed();
}

bool MarkdownSupport::isWebLink(const QString &source) const
{
    const QString s = source.trimmed().toLower();
    return s.startsWith("http://") || s.startsWith("https://");
}

QString MarkdownSupport::imageUrl(const QString &source, const QString &baseDir) const
{
    const QString s = source.trimmed();
    if (s.startsWith("data:image/"))
        return s;
    if (isWebLink(s))
        return s;
    if (baseDir.isEmpty())
        return QString();
    QString path = s;
    if (path.startsWith("file://"))
        path = QUrl(path).toLocalFile();
    const QFileInfo base(baseDir);
    const QString abs = QDir(base.absoluteFilePath()).absoluteFilePath(path);
    const QString canonicalBase = base.canonicalFilePath();
    const QString canonicalAbs = QFileInfo(abs).canonicalFilePath();
    if (!canonicalBase.isEmpty() && !canonicalAbs.isEmpty()
        && (canonicalAbs == canonicalBase || canonicalAbs.startsWith(canonicalBase + '/'))) {
        return QUrl::fromLocalFile(canonicalAbs).toString();
    }
    return QString();
}

QVariantMap MarkdownSupport::diagram(const QString &source, int) const
{
    // The recovered canvas accepts {ok:false} and falls back to the source code view.
    QVariantMap out;
    out.insert("ok", false);
    out.insert("source", source);
    return out;
}

void MarkdownSupport::highlight(QObject *textDocument, const QString &language, const QVariantMap &colors) const
{
    auto *quickDoc = qobject_cast<QQuickTextDocument *>(textDocument);
    if (!quickDoc)
        return;
    QTextDocument *doc = quickDoc->textDocument();
    if (!doc)
        return;

    // Clear previous foreground colors.
    {
        QTextCursor c(doc);
        c.select(QTextCursor::Document);
        QTextCharFormat clear;
        clear.clearForeground();
        c.mergeCharFormat(clear);
    }

    const QString text = doc->toPlainText();
    const QString lang = language.toLower();

    auto apply = [doc](int start, int len, const QColor &color) {
        if (len <= 0 || !color.isValid())
            return;
        QTextCursor c(doc);
        c.setPosition(start);
        c.setPosition(start + len, QTextCursor::KeepAnchor);
        QTextCharFormat f;
        f.setForeground(color);
        c.mergeCharFormat(f);
    };

    const QColor cComment(colors.value("comment").toString());
    const QColor cString(colors.value("string").toString());
    const QColor cNumber(colors.value("number").toString());
    const QColor cKeyword(colors.value("keyword").toString());
    const QColor cInserted(colors.value("inserted").toString());
    const QColor cDeleted(colors.value("deleted").toString());
    const QColor cMeta(colors.value("meta").toString());

    if (lang == QLatin1String("diff")) {
        int pos = 0;
        for (const QString &line : text.split('\n')) {
            if (line.startsWith('+') && !line.startsWith("+++"))
                apply(pos, line.size(), cInserted);
            else if (line.startsWith('-') && !line.startsWith("---"))
                apply(pos, line.size(), cDeleted);
            else if (line.startsWith("@@"))
                apply(pos, line.size(), cMeta);
            else if (line.startsWith("diff ") || line.startsWith("index "))
                apply(pos, line.size(), cComment);
            pos += line.size() + 1;
        }
        return;
    }

    static const QStringList keywords = {
        "auto","break","case","catch","class","const","continue","default","do","else","enum","extern",
        "for","if","import","from","return","static","struct","switch","template","this","throw","try",
        "typedef","typename","using","virtual","while","namespace","public","private","protected","new",
        "delete","operator","friend","inline","constexpr","nullptr","true","false","def","elif","lambda",
        "pass","raise","with","as","yield","async","await","None","True","False","function","var","let",
        "export","interface","type","extends","implements","package","func","go","defer","chan","select",
        "fn","pub","impl","trait","match","use","mod","mut","let","null","undefined","void","bool","int",
        "float","double","char","string","function","end","then","elseif","local","require"
    };

    const bool hashComment = lang == "py" || lang == "python" || lang == "sh" || lang == "bash"
            || lang == "yaml" || lang == "yml" || lang == "toml" || lang == "rb" || lang == "ruby"
            || lang == "r" || lang == "perl";
    QString pattern = QStringLiteral("(\"(?:[^\"\\\\]|\\\\.)*\"|'(?:[^'\\\\]|\\\\.)*'|`(?:[^`\\\\]|\\\\.)*`)");
    pattern += QStringLiteral("|(\\b\\d+(?:\\.\\d+)?\\b)");
    pattern += QStringLiteral("|(\\b(?:%1)\\b)").arg(keywords.join('|'));
    pattern += hashComment ? QStringLiteral("|(#[^\\n]*)") : QStringLiteral("|(//[^\\n]*|/\\*[\\s\\S]*?\\*/)");
    const QRegularExpression re(pattern);
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        if (m.capturedStart(1) >= 0) apply(m.capturedStart(1), m.capturedLength(1), cString);
        else if (m.capturedStart(2) >= 0) apply(m.capturedStart(2), m.capturedLength(2), cNumber);
        else if (m.capturedStart(3) >= 0) apply(m.capturedStart(3), m.capturedLength(3), cKeyword);
        else if (m.capturedStart(4) >= 0) apply(m.capturedStart(4), m.capturedLength(4), cComment);
    }
}

} // namespace zabot
