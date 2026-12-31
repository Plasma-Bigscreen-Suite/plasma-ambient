#include "viewmodel.h"

#include <QJsonArray>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

MediaItem item(const QString &key)
{
    MediaItem media;
    media.key = key;
    media.title = u"Lake Bled"_s;
    media.region = u"Slovenia"_s;
    media.attribution = u"Jane Doe, CC BY-SA 4.0"_s;
    return media;
}

} // namespace

class TestViewModel : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void clockAndDateText()
    {
        const QDateTime now(QDate(2026, 12, 5), QTime(7, 4, 30));
        const ClockText english = ambient::clockAndDateText(now, QLocale(QLocale::English));
        QCOMPARE(english.time, u"7:04 AM"_s.replace(u' ', english.time.at(4)));
        QCOMPARE(english.date, u"Saturday 5 December"_s);
        const ClockText german = ambient::clockAndDateText(now, QLocale(QLocale::German));
        QCOMPARE(german.time, u"07:04"_s);
        QCOMPARE(german.date, u"Samstag 5 Dezember"_s);
    }

    void songLine()
    {
        QCOMPARE(ambient::songLine(u"Song"_s, { u"A"_s, u"B"_s }), u"Song — A, B"_s);
        QCOMPARE(ambient::songLine(u"Song"_s, { }), u"Song"_s);
        QCOMPARE(ambient::songLine({ }, { u"A"_s }), u"A"_s);
        QCOMPARE(ambient::songLine({ }, { }), QString());
    }

    void progressFraction()
    {
        QCOMPARE(ambient::progressFraction(5, 0), 0.0);
        QCOMPARE(ambient::progressFraction(5, -1), 0.0);
        QCOMPARE(ambient::progressFraction(25, 100), 0.25);
        QCOMPARE(ambient::progressFraction(-5, 100), 0.0);
        QCOMPARE(ambient::progressFraction(500, 100), 1.0);
    }

    void stateJsonHasExactlyTheContractKeys()
    {
        StateInputs inputs;
        inputs.version = u"1.2.3"_s;
        inputs.ready = true;
        inputs.state = u"active"_s;
        inputs.capabilities = { u"start"_s, u"get_state"_s };
        inputs.collections = { { u"all"_s, u"All"_s, { }, { } } };
        inputs.immichConfigured = true;
        const QJsonObject state = stateJson(inputs);
        QStringList keys = state.keys();
        QStringList expected = { u"protocol"_s, u"component"_s, u"version"_s, u"ready"_s,
            u"state"_s, u"capabilities"_s, u"enabled"_s, u"source"_s, u"collection"_s,
            u"collections"_s, u"style"_s, u"interval"_s, u"show_clock"_s, u"show_date"_s,
            u"show_music"_s, u"idle_timeout"_s, u"immich"_s, u"current"_s,
            // Beyond the contract, which allows more keys.
            u"burn_in_protection"_s, u"clock_position"_s, u"text_color"_s, u"relocate_minutes"_s,
            u"min_resolution"_s, u"picture_shape"_s, u"pictures"_s,
            // Motion scenery: the setting and what can play.
            u"scenery"_s, u"footage"_s,
            // Taking the sound (contracts, section 5).
            u"features"_s, u"sound"_s };
        keys.sort();
        expected.sort();
        QCOMPARE(keys, expected);
        QStringList immichKeys = state.value(u"immich"_s).toObject().keys();
        immichKeys.sort();
        QCOMPARE(immichKeys,
            (QStringList { u"albums"_s, u"configured"_s, u"connected"_s, u"favorites"_s,
                u"people"_s, u"people_match"_s }));
        QCOMPARE(state.value(u"protocol"_s).toInt(), 1);
        QCOMPARE(state.value(u"component"_s).toString(), u"ambient"_s);
        QCOMPARE(state.value(u"version"_s).toString(), u"1.2.3"_s);
        QCOMPARE(state.value(u"ready"_s).toBool(), true);
        QCOMPARE(state.value(u"state"_s).toString(), u"active"_s);
        QCOMPARE(state.value(u"capabilities"_s).toArray().size(), 2);
        QCOMPARE(state.value(u"features"_s).toArray(), QJsonArray { u"sound_takeover"_s });
        QVERIFY(state.value(u"sound"_s).isNull());
        QCOMPARE(state.value(u"collections"_s).toArray().first().toObject(),
            (QJsonObject { { u"id"_s, u"all"_s }, { u"name"_s, u"All"_s } }));
        QCOMPARE(state.value(u"interval"_s).toInt(), Settings().interval());
        QCOMPARE(state.value(u"idle_timeout"_s).toInt(), Settings().idleTimeout());
        QCOMPARE(state.value(u"style"_s).toString(), u"kenburns"_s);
        QCOMPARE(state.value(u"burn_in_protection"_s).toString(), u"standard"_s);
        QCOMPARE(state.value(u"clock_position"_s).toString(), u"moving"_s);
        QCOMPARE(state.value(u"text_color"_s).toString(), u"shifting"_s);
        QCOMPARE(state.value(u"relocate_minutes"_s).toInt(), 5);
        QCOMPARE(state.value(u"min_resolution"_s).toString(), u"any"_s);
        QCOMPARE(state.value(u"picture_shape"_s).toString(), u"any"_s);
        QCOMPARE(state.value(u"pictures"_s).toObject(),
            (QJsonObject { { u"total"_s, 0 }, { u"eligible"_s, 0 }, { u"too_small"_s, 0 },
                { u"unknown_size"_s, 0 }, { u"not_panorama"_s, 0 }, { u"showing_all"_s, false } }));
        inputs.pictures = { 15, 2, 9, 1, true, 3 };
        inputs.sound = u"busy"_s;
        inputs.settings = configure(Settings(),
            { { u"min_resolution"_s, u"4k"_s }, { u"picture_shape"_s, u"panorama"_s } },
            { u"all"_s })
                              .settings;
        const QJsonObject counted = stateJson(inputs);
        QCOMPARE(counted.value(u"sound"_s).toString(), u"busy"_s);
        QCOMPARE(counted.value(u"min_resolution"_s).toString(), u"4k"_s);
        QCOMPARE(counted.value(u"picture_shape"_s).toString(), u"panorama"_s);
        QCOMPARE(counted.value(u"pictures"_s).toObject(),
            (QJsonObject { { u"total"_s, 15 }, { u"eligible"_s, 2 }, { u"too_small"_s, 9 },
                { u"unknown_size"_s, 1 }, { u"not_panorama"_s, 3 }, { u"showing_all"_s, true } }));
        QCOMPARE(state.value(u"immich"_s).toObject().value(u"configured"_s).toBool(), true);
        QCOMPARE(state.value(u"immich"_s).toObject().value(u"connected"_s).toBool(), false);
    }

    void footageReportsTheSceneryAndWhatCanPlay()
    {
        StateInputs inputs;
        QJsonObject state = stateJson(inputs);
        QCOMPARE(state.value(u"scenery"_s).toString(), u"photos"_s);
        QCOMPARE(state.value(u"footage"_s).toObject(),
            (QJsonObject { { u"available"_s, false }, { u"scene"_s, QJsonValue::Null },
                { u"offline"_s, QJsonArray() } }));
        inputs.settings
            = configure(Settings(), { { u"scenery"_s, u"motion"_s } }, { u"all"_s }).settings;
        inputs.footage = { true, u"rialto-beach-waves"_s, { u"fife-creek"_s } };
        state = stateJson(inputs);
        QCOMPARE(state.value(u"scenery"_s).toString(), u"motion"_s);
        QCOMPARE(state.value(u"footage"_s).toObject(),
            (QJsonObject { { u"available"_s, true }, { u"scene"_s, u"rialto-beach-waves"_s },
                { u"offline"_s, QJsonArray { u"fife-creek"_s } } }));
        // Footage on screen is a video with its title and credit.
        MediaItem clip;
        clip.key = u"scene-fife-creek"_s;
        clip.kind = u"video"_s;
        clip.title = u"Fife Creek"_s;
        clip.region = u"California"_s;
        clip.attribution = u"Missvain · CC BY 4.0 · Wikimedia Commons"_s;
        QCOMPARE(currentJson(clip, false).toObject(),
            (QJsonObject { { u"title"_s, u"Fife Creek"_s }, { u"region"_s, u"California"_s },
                { u"attribution"_s, u"Missvain · CC BY 4.0 · Wikimedia Commons"_s },
                { u"kind"_s, u"video"_s } }));
    }

    void immichDetailsHiddenUnlessExposed()
    {
        const QJsonObject hidden = currentJson(item(u"immich-abc"_s), false).toObject();
        QVERIFY(hidden.value(u"title"_s).isNull());
        QVERIFY(hidden.value(u"region"_s).isNull());
        QCOMPARE(hidden.value(u"attribution"_s).toString(), u"Jane Doe, CC BY-SA 4.0"_s);
        QCOMPARE(hidden.value(u"kind"_s).toString(), u"image"_s);

        const QJsonObject shown = currentJson(item(u"immich-abc"_s), true).toObject();
        QCOMPARE(shown.value(u"title"_s).toString(), u"Lake Bled"_s);
        QCOMPARE(shown.value(u"region"_s).toString(), u"Slovenia"_s);

        const QJsonObject scenic = currentJson(item(u"commons-1"_s), false).toObject();
        QCOMPARE(scenic.value(u"title"_s).toString(), u"Lake Bled"_s);
        QCOMPARE(scenic.keys().size(), 4);
    }

    void currentIsNullWithoutItem()
    {
        QVERIFY(currentJson(std::nullopt, true).isNull());
        QVERIFY(stateJson(StateInputs { }).value(u"current"_s).isNull());
    }
};

QTEST_GUILESS_MAIN(TestViewModel)
#include "test_viewmodel.moc"
