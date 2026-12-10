#include "settings.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {
const QStringList collections = { u"all"_s, u"mountains"_s };
const QString uuid1 = u"6f1c2a3b-1d2e-4f50-8a9b-0c1d2e3f4a5b"_s;
const QString uuid2 = u"7a1c2a3b-1d2e-4f50-8a9b-0c1d2e3f4a5b"_s;
} // namespace

class TestSettings : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void everyKeyHasADefault()
    {
        const Settings settings;
        QVERIFY(settings.enabled());
        QCOMPARE(settings.source(), u"scenic"_s);
        QCOMPARE(settings.collection(), u"all"_s);
        QCOMPARE(settings.style(), u"kenburns"_s);
        QCOMPARE(settings.minResolution(), u"any"_s);
        QCOMPARE(settings.pictureShape(), u"any"_s);
        QCOMPARE(settings.interval(), 45);
        QVERIFY(settings.showClock());
        QVERIFY(settings.showDate());
        QVERIFY(settings.showMusic());
        QCOMPARE(settings.idleTimeout(), 300);
        QVERIFY(settings.albums().isEmpty());
        QVERIFY(settings.people().isEmpty());
        QCOMPARE(settings.peopleMatch(), u"any"_s);
        QVERIFY(!settings.favorites());
        QVERIFY(settings.tags().isEmpty());
        QVERIFY(settings.takenAfter().isEmpty());
        QVERIFY(settings.takenBefore().isEmpty());
        QCOMPARE(settings.media(), u"photos"_s);
        QCOMPARE(settings.motion(), u"full"_s);
        QCOMPARE(settings.cacheLimitMb(), 1024);
        QCOMPARE(settings.pausedVideoTimeout(), 300);
        QVERIFY(!settings.exposePhotoDetails());
        QCOMPARE(settings.overscan(), 5);
        QCOMPARE(settings.burnInProtection(), u"standard"_s);
        QCOMPARE(settings.clockPosition(), u"moving"_s);
        QCOMPARE(settings.textColor(), u"shifting"_s);
        QCOMPARE(settings.relocateMinutes(), 5);
        QCOMPARE(settings.scenery(), u"photos"_s);
        QVERIFY(settings.scene().isEmpty());
        QVERIFY(settings.musicPlayers().contains(u"sendspin"_s));
        QCOMPARE(settings.ignoredInhibitors(), QStringList { u"org.kde.plasmashell"_s });
        QCOMPARE(settings.idleSource(), u"honour_inhibitors"_s);
        for (const KeySpec &spec : settingKeys())
            QVERIFY2(settings.toJson().contains(QLatin1StringView(spec.name)), spec.name);
    }

    void sceneryIsSetRemotelyAndTheSceneOnlyLocally()
    {
        ConfigureResult result
            = configure(Settings(), { { u"scenery"_s, u"motion"_s } }, collections);
        QVERIFY(result.ok);
        QCOMPARE(result.settings.scenery(), u"motion"_s);
        QVERIFY(!configure(Settings(), { { u"scenery"_s, u"video"_s } }, collections).ok);
        // The scene is chosen in the settings window, where it can be previewed first.
        result = configure(Settings(), { { u"scene"_s, u"fife-creek"_s } }, collections);
        QVERIFY(!result.ok);
        QCOMPARE(result.message, u"unknown argument: scene"_s);
        result = configure(
            Settings(), { { u"scene"_s, u"fife-creek"_s } }, collections, Origin::Local);
        QVERIFY(result.ok);
        QCOMPARE(result.settings.scene(), u"fife-creek"_s);
        result = configure(
            result.settings, { { u"scene"_s, QJsonValue() } }, collections, Origin::Local);
        QVERIFY(result.ok);
        QVERIFY(result.settings.scene().isEmpty());
        for (const QJsonValue &bad : { QJsonValue(3), QJsonValue(u"no spaces"_s) }) {
            result = configure(Settings(), { { u"scene"_s, bad } }, collections, Origin::Local);
            QVERIFY(!result.ok);
            QCOMPARE(result.message, u"scene must be an id, or null"_s);
        }
        // A settings file of an earlier release has neither: photos, as before.
        const Settings old = settingsFromJson({ { u"style"_s, u"pan"_s } }, collections);
        QCOMPARE(old.scenery(), u"photos"_s);
        QVERIFY(old.scene().isEmpty());
        const Settings stored = settingsFromJson(
            { { u"scenery"_s, u"motion"_s }, { u"scene"_s, u"delaneys-falls"_s } }, collections);
        QCOMPARE(stored.scenery(), u"motion"_s);
        QCOMPARE(stored.scene(), u"delaneys-falls"_s);
    }

    void configurableLeavesOutFileOnlyKeys()
    {
        const QJsonObject configurable = Settings().configurable();
        QVERIFY(configurable.contains("interval"_L1));
        QVERIFY(!configurable.contains("music_players"_L1));
        QVERIFY(!configurable.contains("ignored_inhibitors"_L1));
        QVERIFY(!configurable.contains("idle_source"_L1));
    }

    void configurableIsTheContractListWithItsAdditions()
    {
        // contracts.md section 3: the table's keys plus motion, cache_limit_mb,
        // paused_video_timeout, expose_photo_details and overscan; the burn-in protection; and the
        // picture quality and shape.
        QStringList expected = { u"enabled"_s, u"source"_s, u"collection"_s, u"style"_s,
            u"interval"_s, u"show_clock"_s, u"show_date"_s, u"show_music"_s, u"idle_timeout"_s,
            u"albums"_s, u"people"_s, u"people_match"_s, u"favorites"_s, u"tags"_s,
            u"taken_after"_s, u"taken_before"_s, u"media"_s, u"motion"_s, u"cache_limit_mb"_s,
            u"paused_video_timeout"_s, u"expose_photo_details"_s, u"overscan"_s,
            u"burn_in_protection"_s, u"clock_position"_s, u"text_color"_s, u"relocate_minutes"_s,
            u"min_resolution"_s, u"picture_shape"_s, u"scenery"_s };
        expected.sort();
        QStringList keys = Settings().configurable().keys();
        keys.sort();
        QCOMPARE(keys, expected);
        const ConfigureResult result = configure(Settings(),
            { { u"motion"_s, u"none"_s }, { u"cache_limit_mb"_s, 64 },
                { u"paused_video_timeout"_s, 0 }, { u"expose_photo_details"_s, true },
                { u"overscan"_s, 10 } },
            collections);
        QVERIFY2(result.ok, qPrintable(result.message));
        QCOMPARE(result.settings.motion(), u"none"_s);
        QVERIFY(!configure(Settings(), { { u"overscan"_s, 11 } }, collections).ok);
        QVERIFY(!configure(Settings(), { { u"cache_limit_mb"_s, 63 } }, collections).ok);
    }

    void protectionLevelSetsItsKeys_data()
    {
        QTest::addColumn<QString>("level");
        QTest::addColumn<QString>("position");
        QTest::addColumn<QString>("color");
        QTest::addColumn<int>("minutes");
        QTest::newRow("off") << u"off"_s << u"bottom_right"_s << u"white"_s << 5;
        QTest::newRow("standard") << u"standard"_s << u"moving"_s << u"shifting"_s << 5;
        QTest::newRow("strong") << u"strong"_s << u"moving"_s << u"dim"_s << 2;
    }

    void protectionLevelSetsItsKeys()
    {
        QFETCH(QString, level);
        QFETCH(QString, position);
        QFETCH(QString, color);
        QFETCH(int, minutes);
        // Start from values no level gives, so every key visibly changes.
        const Settings start = configure(Settings(),
            { { u"clock_position"_s, u"top"_s }, { u"text_color"_s, u"white"_s },
                { u"relocate_minutes"_s, 60 } },
            collections)
                                   .settings;
        const ConfigureResult result
            = configure(start, { { u"burn_in_protection"_s, level } }, collections);
        QVERIFY2(result.ok, qPrintable(result.message));
        QCOMPARE(result.settings.burnInProtection(), level);
        QCOMPARE(result.settings.clockPosition(), position);
        QCOMPARE(result.settings.textColor(), color);
        QCOMPARE(result.settings.relocateMinutes(), minutes);
        // A key given with the level wins over the level's value.
        const ConfigureResult tuned = configure(start,
            { { u"burn_in_protection"_s, level }, { u"text_color"_s, u"dim"_s },
                { u"relocate_minutes"_s, 7 } },
            collections);
        QCOMPARE(tuned.settings.textColor(), u"dim"_s);
        QCOMPARE(tuned.settings.relocateMinutes(), 7);
        QCOMPARE(tuned.settings.clockPosition(), position);
        // The individual keys alone leave the level as it is.
        const ConfigureResult alone
            = configure(result.settings, { { u"clock_position"_s, u"left"_s } }, collections);
        QCOMPARE(alone.settings.burnInProtection(), level);
        QCOMPARE(alone.settings.clockPosition(), u"left"_s);
    }

    void burnInKeysAreValidated_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("message");
        QTest::newRow("quality") << u"min_resolution"_s << QJsonValue(u"8k"_s)
                                 << u"min_resolution must be one of: any, hd, 4k, screen"_s;
        QTest::newRow("quality as a number")
            << u"min_resolution"_s << QJsonValue(4)
            << u"min_resolution must be one of: any, hd, 4k, screen"_s;
        QTest::newRow("shape") << u"picture_shape"_s << QJsonValue(u"wide"_s)
                               << u"picture_shape must be one of: any, panorama"_s;
        QTest::newRow("style")
            << u"style"_s << QJsonValue(u"panoramas"_s)
            << u"style must be one of: kenburns, pan, crossfade, still, panorama"_s;
        QTest::newRow("level") << u"burn_in_protection"_s << QJsonValue(u"max"_s)
                               << u"burn_in_protection must be one of: off, standard, strong"_s;
        QTest::newRow("level type")
            << u"burn_in_protection"_s << QJsonValue(true)
            << u"burn_in_protection must be one of: off, standard, strong"_s;
        QTest::newRow("position") << u"clock_position"_s << QJsonValue(u"centre"_s)
                                  << u"clock_position must be one of: moving, top_left, top, "
                                     "top_right, right, bottom_right, bottom, bottom_left, left"_s;
        QTest::newRow("colour") << u"text_color"_s << QJsonValue(u"red"_s)
                                << u"text_color must be one of: white, shifting, dim"_s;
        QTest::newRow("too often") << u"relocate_minutes"_s << QJsonValue(0)
                                   << u"relocate_minutes must be between 1 and 60"_s;
        QTest::newRow("too rare") << u"relocate_minutes"_s << QJsonValue(61)
                                  << u"relocate_minutes must be between 1 and 60"_s;
        QTest::newRow("fraction") << u"relocate_minutes"_s << QJsonValue(2.5)
                                  << u"relocate_minutes must be a whole number"_s;
    }

    void burnInKeysAreValidated()
    {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(QString, message);
        const ConfigureResult result = configure(Settings(), { { key, value } }, collections);
        QVERIFY(!result.ok);
        QCOMPARE(result.message, message);
        // Next to a valid level, nothing is applied either.
        QJsonObject both { { u"burn_in_protection"_s, u"strong"_s } };
        both.insert(key, value);
        QVERIFY(!configure(Settings(), both, collections).ok);
        // The ends of the range are allowed.
        QCOMPARE(configure(Settings(), { { u"relocate_minutes"_s, 60 } }, collections)
                     .settings.relocateMinutes(),
            60);
        QVERIFY(configure(Settings(), { { u"relocate_minutes"_s, 1 } }, collections).ok);
    }

    void findSettingKeyKnowsEveryKey()
    {
        QVERIFY(findSettingKey(u"interval"_s));
        QCOMPARE(findSettingKey(u"interval"_s)->maximum, 3600);
        QVERIFY(!findSettingKey(u"nope"_s));
    }

    void configureAppliesValidValues()
    {
        const QJsonObject arguments {
            { u"enabled"_s, false },
            { u"source"_s, u"immich"_s },
            { u"collection"_s, u"mountains"_s },
            { u"style"_s, u"pan"_s },
            { u"interval"_s, 5 },
            { u"idle_timeout"_s, 86400 },
            { u"albums"_s, QJsonArray { uuid1, uuid2 } },
            { u"people"_s, QJsonArray { uuid1 } },
            { u"people_match"_s, u"all"_s },
            { u"tags"_s, QJsonArray { } },
            { u"taken_after"_s, u"2020-01-01"_s },
            { u"taken_before"_s, u"2020-01-01"_s },
            { u"media"_s, u"both"_s },
        };
        const ConfigureResult result = configure(Settings(), arguments, collections);
        QVERIFY2(result.ok, qPrintable(result.message));
        QVERIFY(!result.settings.enabled());
        QCOMPARE(result.settings.source(), u"immich"_s);
        QCOMPARE(result.settings.albums(), (QStringList { uuid1, uuid2 }));
        QCOMPARE(result.settings.peopleMatch(), u"all"_s);
        QCOMPARE(result.settings.takenAfter(), u"2020-01-01"_s);
        QCOMPARE(result.settings.interval(), 5);
        QVERIFY(!(result.settings == Settings()));
        const ConfigureResult cleared
            = configure(result.settings, { { u"taken_after"_s, QJsonValue::Null } }, collections);
        QVERIFY(cleared.ok);
        QVERIFY(cleared.settings.takenAfter().isEmpty());
    }

    void idsTakeTheSuiteShapeNotOnlyUuids()
    {
        const QStringList ids = { u"bob"_s, u"a:b.c-d_1"_s, QString(128, u'z') };
        const ConfigureResult result = configure(
            Settings(), { { u"tags"_s, QJsonArray::fromStringList(ids) } }, collections);
        QVERIFY(result.ok);
        QCOMPARE(result.settings.tags(), ids);
    }

    void configureRefusesWithoutApplyingAnything_data()
    {
        QTest::addColumn<QJsonObject>("arguments");
        QTest::addColumn<int>("error");
        QTest::addColumn<QString>("message");
        const int invalid = static_cast<int>(Error::InvalidRequest);
        QTest::newRow("unknown") << QJsonObject { { u"colour"_s, 1 } } << invalid
                                 << u"unknown argument"_s;
        QTest::newRow("file only") << QJsonObject { { u"music_players"_s, QJsonArray { } } }
                                   << invalid << u"unknown argument"_s;
        QTest::newRow("bool as string")
            << QJsonObject { { u"enabled"_s, u"true"_s } } << invalid << u"true or false"_s;
        QTest::newRow("fraction") << QJsonObject { { u"interval"_s, 5.5 } } << invalid
                                  << u"whole number"_s;
        QTest::newRow("int as string")
            << QJsonObject { { u"interval"_s, u"60"_s } } << invalid << u"whole number"_s;
        QTest::newRow("too small")
            << QJsonObject { { u"interval"_s, 4 } } << invalid << u"between 5 and 3600"_s;
        QTest::newRow("too large")
            << QJsonObject { { u"idle_timeout"_s, 1e12 } } << invalid << u"between 30 and 86400"_s;
        QTest::newRow("bad choice")
            << QJsonObject { { u"style"_s, u"zoom"_s } } << invalid << u"must be one of"_s;
        QTest::newRow("choice not string")
            << QJsonObject { { u"media"_s, 1 } } << invalid << u"must be one of"_s;
        QTest::newRow("collection type")
            << QJsonObject { { u"collection"_s, 3 } } << invalid << u"collection id"_s;
        QTest::newRow("collection shape") << QJsonObject { { u"collection"_s, u"my mountains"_s } }
                                          << invalid << u"collection id"_s;
        QTest::newRow("no collection") << QJsonObject { { u"collection"_s, u"deserts"_s } }
                                       << static_cast<int>(Error::NotFound) << u"no such"_s;
        QTest::newRow("ids not list")
            << QJsonObject { { u"albums"_s, uuid1 } } << invalid << u"must be a list"_s;
        QTest::newRow("bad id") << QJsonObject { { u"people"_s, QJsonArray { u"bo b"_s } } }
                                << invalid << u"not valid"_s;
        QTest::newRow("long id") << QJsonObject { { u"tags"_s, QJsonArray { QString(129, u'a') } } }
                                 << invalid << u"not valid"_s;
        QTest::newRow("id not string")
            << QJsonObject { { u"people"_s, QJsonArray { 1 } } } << invalid << u"not valid"_s;
        QTest::newRow("twice") << QJsonObject { { u"people"_s, QJsonArray { uuid1, uuid1 } } }
                               << invalid << u"twice"_s;
        QJsonArray many;
        for (int i = 0; i < 21; ++i)
            many.append(QStringLiteral("6f1c2a3b-1d2e-4f50-8a9b-0c1d2e3f4a%1")
                    .arg(i, 2, 10, QLatin1Char('0')));
        QTest::newRow("too many") << QJsonObject { { u"people"_s, many } } << invalid
                                  << u"at most 20"_s;
        QTest::newRow("bad date") << QJsonObject { { u"taken_after"_s, u"2020-02-30"_s } }
                                  << invalid << u"must be a date"_s;
        QTest::newRow("date shape") << QJsonObject { { u"taken_after"_s, u"2020-2-3"_s } }
                                    << invalid << u"must be a date"_s;
        QTest::newRow("date type")
            << QJsonObject { { u"taken_before"_s, 2020 } } << invalid << u"must be a date"_s;
        QTest::newRow("dates reversed") << QJsonObject { { u"taken_after"_s, u"2021-01-01"_s },
            { u"taken_before"_s, u"2020-01-01"_s } }
                                        << invalid << u"later than"_s;
    }

    void configureRefusesWithoutApplyingAnything()
    {
        QFETCH(QJsonObject, arguments);
        QFETCH(int, error);
        QFETCH(QString, message);
        const ConfigureResult result = configure(Settings(), arguments, collections);
        QVERIFY(!result.ok);
        QCOMPARE(static_cast<int>(result.error), error);
        QVERIFY2(result.message.contains(message), qPrintable(result.message));
    }

    void theSettingsWindowAlsoSetsFileOnlyKeys()
    {
        const QJsonObject local { { u"music_players"_s, QJsonArray { u"mpd"_s } },
            { u"idle_source"_s, u"input_only"_s } };
        const ConfigureResult result = configure(Settings(), local, { u"all"_s }, Origin::Local);
        QVERIFY(result.ok);
        QCOMPARE(result.settings.musicPlayers(), QStringList { u"mpd"_s });
        QCOMPARE(result.settings.idleSource(), u"input_only"_s);
        // With the same validation.
        const ConfigureResult bad = configure(
            Settings(), { { u"idle_source"_s, u"never"_s } }, { u"all"_s }, Origin::Local);
        QVERIFY(!bad.ok);
        QVERIFY(bad.message.contains(u"must be one of"_s));
        // A command still cannot.
        QVERIFY(!configure(Settings(), local, { u"all"_s }).ok);
    }

    void storedFileKeepsDefaultsForBadValues()
    {
        const QJsonObject stored {
            { u"interval"_s, 90 },
            { u"style"_s, u"sideways"_s },
            { u"music_players"_s, QJsonArray { u"mpd"_s } },
            { u"ignored_inhibitors"_s, QJsonArray { u"bad/name"_s } },
            { u"collection"_s, u"gone"_s },
            { u"unknown"_s, true },
            { u"clock_position"_s, u"middle"_s },
            { u"relocate_minutes"_s, 0 },
            { u"text_color"_s, u"dim"_s },
        };
        const Settings settings = settingsFromJson(stored, collections);
        QCOMPARE(settings.clockPosition(), u"moving"_s);
        QCOMPARE(settings.relocateMinutes(), 5);
        QCOMPARE(settings.textColor(), u"dim"_s);
        QCOMPARE(settings.interval(), 90);
        QCOMPARE(settings.style(), u"kenburns"_s);
        QCOMPARE(settings.musicPlayers(), QStringList { u"mpd"_s });
        QCOMPARE(settings.ignoredInhibitors(), QStringList { u"org.kde.plasmashell"_s });
        QCOMPARE(settings.collection(), u"all"_s);
        QVERIFY(!settings.toJson().contains("unknown"_L1));
    }

    void storedFileWithReversedDatesDropsBoth()
    {
        const Settings settings = settingsFromJson(
            { { u"taken_after"_s, u"2022-01-01"_s }, { u"taken_before"_s, u"2021-01-01"_s } },
            collections);
        QVERIFY(settings.takenAfter().isEmpty());
        QVERIFY(settings.takenBefore().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "test_settings.moc"
