#include "licence.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringList>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

Licence fromCode(const QString &code)
{
    // Commons' machine-readable codes: "pd", "cc0", "cc-zero", "cc-by-4.0", "cc-by-sa-3.0-de" ...
    static const QRegularExpression cc(u"^cc-(by|by-sa)-(\\d\\.\\d)(-[a-z]{2,3})?$"_s);
    const QString lower = code.trimmed().toLower();
    if (lower == "pd"_L1 || lower.startsWith("pd-"_L1) || lower == "public domain"_L1)
        return { true, u"Public domain"_s };
    if (lower == "cc0"_L1 || lower == "cc-zero"_L1 || lower == "cc0-1.0"_L1)
        return { true, u"CC0"_s };
    const QRegularExpressionMatch match = cc.match(lower);
    if (match.hasMatch())
        return { true, u"CC "_s + match.captured(1).toUpper() + u' ' + match.captured(2) };
    return { };
}

Licence fromShortName(const QString &shortName)
{
    static const QRegularExpression cc(u"^cc[ -](by|by-sa)[ -](\\d\\.\\d)( [a-z]{2,3})?$"_s,
        QRegularExpression::CaseInsensitiveOption);
    const QString name = shortName.simplified();
    const QString lower = name.toLower();
    if (lower == "public domain"_L1 || lower == "pd"_L1 || lower.startsWith("pd-"_L1))
        return { true, u"Public domain"_s };
    if (lower == "cc0"_L1 || lower == "cc0 1.0"_L1 || lower == "cc-zero"_L1)
        return { true, u"CC0"_s };
    const QRegularExpressionMatch match = cc.match(name);
    if (match.hasMatch())
        return { true, u"CC "_s + match.captured(1).toUpper() + u' ' + match.captured(2) };
    return { };
}

QString decodeEntity(const QString &entity)
{
    static const QHash<QString, QString> named = {
        { u"amp"_s, u"&"_s },
        { u"lt"_s, u"<"_s },
        { u"gt"_s, u">"_s },
        { u"quot"_s, u"\""_s },
        { u"apos"_s, u"'"_s },
        { u"nbsp"_s, u" "_s },
        { u"ndash"_s, u"–"_s },
        { u"mdash"_s, u"—"_s },
        { u"copy"_s, u"©"_s },
    };
    if (entity.startsWith(u'#')) {
        bool ok = false;
        const uint code = entity.startsWith("#x"_L1) || entity.startsWith("#X"_L1)
            ? entity.mid(2).toUInt(&ok, 16)
            : entity.mid(1).toUInt(&ok, 10);
        if (!ok || code == 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
            return { };
        const char32_t character = code;
        return QString::fromUcs4(&character, 1);
    }
    return named.value(entity);
}

} // namespace

Licence checkLicence(const QString &shortName, const QString &code)
{
    const Licence byName = fromShortName(shortName);
    if (byName.allowed || !shortName.trimmed().isEmpty())
        return byName;
    return fromCode(code);
}

QString htmlToText(const QString &html, int maxLength)
{
    QString text;
    text.reserve(html.size());
    for (qsizetype i = 0; i < html.size(); ++i) {
        const QChar c = html.at(i);
        if (c == u'<') {
            const qsizetype end = html.indexOf(u'>', i);
            if (end < 0)
                break; // an unterminated tag: drop the rest
            text.append(u' ');
            i = end;
        } else if (c == u'&') {
            const qsizetype end = html.indexOf(u';', i);
            if (end > i + 1 && end - i <= 10) {
                text.append(decodeEntity(html.mid(i + 1, end - i - 1)));
                i = end;
            } else {
                text.append(c);
            }
        } else {
            text.append(c.isPrint() ? c : QChar(u' '));
        }
    }
    text = text.simplified();
    if (maxLength > 0 && text.size() > maxLength)
        text = text.left(maxLength - 1).trimmed() + u'…';
    return text;
}

QString attributionText(const QString &artist, const QString &licence, const QString &source)
{
    QStringList parts;
    for (const QString &part : { artist, licence, source }) {
        if (!part.trimmed().isEmpty())
            parts.append(part.trimmed());
    }
    return parts.join(u" · "_s);
}

QString captionFromFileTitle(const QString &title)
{
    static const QRegularExpression prefix(u"^File:"_s);
    static const QRegularExpression extension(u"\\.[A-Za-z0-9]{2,5}$"_s);
    static const QRegularExpression leadingNumber(u"^\\d{1,3}\\s+"_s);
    QString caption = title;
    caption.remove(prefix).remove(extension).replace(u'_', u' ');
    caption.remove(leadingNumber);
    return caption.simplified();
}

} // namespace ambient
