// An Immich server on FakeHttp with a small asset table, evaluating both request shapes the way
// the real servers do (plan D3):
// - `Flat` answers version 3.1.0, knows only the flat fields (a list means ALL) and silently drops
//   a `filter`, so a filter sent to it returns everything that is not trashed or locked.
// - `Filter` answers 3.4.2 and also takes the structured filter: any/all lists, eq booleans,
//   type eq/in, takenAt; 400 for mixed shapes, unknown filter keys, empty lists and ids that are
//   not UUIDs (any version: which versions the server accepts was not verified). Like the real
//   builder it leaves trashed assets in unless trashedAt is asked.
// Every call but the version needs the right x-api-key (401); each endpoint needs its permission
// (403).
#pragma once

#include "fakehttp.h"

#include <QDate>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

namespace fake {

struct FakeAsset {
    QString id;
    QString type = QStringLiteral("IMAGE");
    QString visibility = QStringLiteral("timeline"); // timeline, archive, hidden, locked
    bool trashed = false;
    bool favorite = false;
    QStringList albums;
    QStringList people;
    QStringList tags;
    QDate taken { 2024, 6, 1 };
    QString city;
    QString description;
};

struct FakePerson {
    QString id;
    QString name;
    bool hidden = false;
};

class FakeImmich {
public:
    enum class Shape { Flat, Filter };

    explicit FakeImmich(Shape shape = Shape::Filter);

    QUrl base() const { return QUrl(server.origin()); }

    // A UUID made from a small number, so tests can name assets.
    static QString uuid(int n);

    FakeHttp server;
    Shape shape;
    QString key = QStringLiteral("secret-key-123");
    QSet<QString> permissions { QStringLiteral("asset.read"), QStringLiteral("asset.view"),
        QStringLiteral("album.read"), QStringLiteral("person.read"), QStringLiteral("face.read"),
        QStringLiteral("tag.read") };
    QList<FakeAsset> assets;
    QList<FakePerson> people;
    QList<QPair<QString, QString>> albums; // id, name
    QList<QPair<QString, QString>> tags; // id, full path
    int peoplePageSize = 2;
    // Per path ("/api/search/random"): answered after a delay, or dropped.
    QHash<QString, int> delays;
    QSet<QString> dropped;
    bool serverDown = false; // every request is dropped

    // The search bodies received, in order.
    QList<QJsonObject> searches() const;
    // The ids of assets the body matches, in table order (no size limit).
    QStringList evaluate(const QJsonObject &body, QString *badRequest) const;

private:
    std::optional<Response> answer(const SeenRequest &request) const;
    Response search(const QJsonObject &body) const;
};

} // namespace fake
