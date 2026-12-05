// Which licences scenic pictures may have, and the credit line shown with each one.
#pragma once

#include <QString>

namespace ambient {

struct Licence {
    bool allowed = false;
    QString name; // the display name, such as "CC BY-SA 4.0" or "Public domain"
};

// Only public domain, CC0, CC BY and CC BY-SA allow caching and showing the picture here. Anything
// else, unknown included, is refused. shortName is Commons' LicenseShortName, code its License.
Licence checkLicence(const QString &shortName, const QString &code);

// Plain text from a fragment of HTML: tags dropped, entities decoded, white space collapsed, cut
// to maxLength characters (with an ellipsis).
QString htmlToText(const QString &html, int maxLength = 160);

// "Artist · Licence · Source", leaving out empty parts.
QString attributionText(const QString &artist, const QString &licence, const QString &source);

// A file title such as "File:01 Gorges du Tarn.jpg" as a caption: "Gorges du Tarn".
QString captionFromFileTitle(const QString &title);

} // namespace ambient
