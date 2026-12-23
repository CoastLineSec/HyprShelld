#include "clockd/sound.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <sys/stat.h>

namespace {

using HyprShelld::Clock::Sound;
using HyprShelld::Clock::Store;

// No test opens an audio device.
struct Capture final : Sound::Output {
    bool start(QByteArray data, int sampleRate, int channelCount, qreal gain) override
    {
        ++starts;
        pcm = std::move(data);
        rate = sampleRate;
        channels = channelCount;
        playing = !failed;
        volume = gain;
        return playing;
    }
    bool setGain(qreal gain) override
    {
        volume = gain;
        return !failed;
    }
    void stop() override { playing = false; }

    QByteArray pcm;
    qreal volume = -1;
    int starts = 0;
    int rate = 0;
    int channels = 0;
    bool failed = false;
    bool playing = false;
};

QVariantMap save(Sound &sound, const QString &tone, const QString &path = {}, int volume = 60, bool ramp = true)
{
    return sound.request({{"action", "soundSave"}, {"tone", tone}, {"path", path}, {"volume", volume}, {"ramp", ramp}});
}

QVariantMap read(Sound &sound, const QString &action = "read")
{
    return sound.request({{"action", action}}).value("sound").toMap();
}

QByteArray wav(int rate = 8000, int channels = 1, int seconds = 1)
{
    const int size = rate * channels * seconds * 2;
    QByteArray data(44 + size, char(42));
    data.replace(0, 4, "RIFF");
    qToLittleEndian<quint32>(size + 36, data.data() + 4);
    data.replace(8, 8, "WAVEfmt ");
    qToLittleEndian<quint32>(16, data.data() + 16);
    qToLittleEndian<quint16>(1, data.data() + 20);
    qToLittleEndian<quint16>(channels, data.data() + 22);
    qToLittleEndian<quint32>(rate, data.data() + 24);
    qToLittleEndian<quint32>(rate * 2 * channels, data.data() + 28);
    qToLittleEndian<quint16>(channels * 2, data.data() + 32);
    qToLittleEndian<quint16>(16, data.data() + 34);
    data.replace(36, 4, "data");
    qToLittleEndian<quint32>(size, data.data() + 40);
    return data;
}

class ClockSoundTest final : public QObject {
    Q_OBJECT

    Store::Time time_;
    Store::Now now_ = [this] { return time_; };

    void elapse(Sound &sound, qint64 ms)
    {
        time_.utcMs += ms;
        time_.bootMs += ms;
        QVERIFY(QMetaObject::invokeMethod(&sound, "updatePlayback", Qt::DirectConnection));
    }

private slots:
    void init()
    {
        time_ = {1800000000000, 1000000, "boot-1"};
    }

    void generatedTonesAndBoundedPreview()
    {
        QTemporaryDir directory;
        auto *capture = new Capture;
        Sound sound(directory.path(), std::unique_ptr<Capture>(capture), now_);
        QVERIFY(!save(sound, "chime").contains("error"));
        QVERIFY(read(sound, "soundPreview").value("previewing").toBool());
        QCOMPARE(capture->pcm.size(), 48000 * 2 * 5);
        QVERIFY(capture->pcm != QByteArray(capture->pcm.size(), '\0'));
        const auto first = capture->pcm;
        QCOMPARE(capture->volume, .09);
        elapse(sound, 3000);
        QCOMPARE(capture->volume, .6);
        elapse(sound, 2000);
        QVERIFY(!capture->playing);
        QVERIFY(!read(sound).value("previewing").toBool());
        QVERIFY(!save(sound, "pulse", {}, 25, false).contains("error"));
        read(sound, "soundPreview");
        QVERIFY(first != capture->pcm);
        QCOMPARE(capture->volume, .25);
        read(sound, "soundStop");
        QVERIFY(!capture->playing);
    }

    void noRepeatedRingingOrStaleRestart()
    {
        QTemporaryDir directory;
        {
            auto *capture = new Capture;
            Sound sound(directory.path(), std::unique_ptr<Capture>(capture), now_);
            QVERIFY(!save(sound, "chime").contains("error"));
            sound.setRinging({"a", "b"});
            QCOMPARE(capture->starts, 1);
            QCOMPARE(capture->volume, .09);
            QCOMPARE(capture->pcm.size(), 48000 * 2 * 60);
            sound.setRinging({"b", "a", "b"});
            sound.setRinging({"a"});
            QCOMPARE(capture->starts, 1);
            elapse(sound, 15000);
            QCOMPARE(capture->volume, .345);
            time_.utcMs -= 3600000;
            elapse(sound, 15000);
            QCOMPARE(capture->volume, .6);
        }
        {
            auto *capture = new Capture;
            Sound sound(directory.path(), std::unique_ptr<Capture>(capture), now_);
            sound.setRinging({"a"});
            QCOMPARE(capture->starts, 1);
            QCOMPARE(capture->pcm.size(), 48000 * 2 * 30);
            elapse(sound, 30000);
            QVERIFY(!capture->playing);
            sound.setRinging({"a"});
            QCOMPARE(capture->starts, 1);
        }
        auto *capture = new Capture;
        Sound recovered(directory.path(), std::unique_ptr<Capture>(capture), now_);
        recovered.setRinging({"a"});
        QCOMPARE(capture->starts, 0);
        recovered.setRinging({"a", "c"});
        QCOMPARE(capture->starts, 1);
        QVERIFY(recovered.request({{"action", "soundPreview"}}).contains("error"));
        recovered.setRinging({});
        QVERIFY(!capture->playing);
    }

    void latePreviewCommandsCannotSilenceAnAlarm()
    {
        QTemporaryDir directory;
        auto *capture = new Capture;
        Sound sound(directory.path(), std::unique_ptr<Capture>(capture), now_);
        QVERIFY(!save(sound, "chime").contains("error"));
        QVERIFY(read(sound, "soundPreview").value("previewing").toBool());
        sound.setRinging({"wake"});
        QVERIFY(!read(sound).value("previewing").toBool());
        QCOMPARE(capture->starts, 2);

        // A close request may still be in flight when an actual alarm takes over.
        read(sound, "soundStop");
        QVERIFY(capture->playing);
        QVERIFY(!save(sound, "silent", {}, 0, false).contains("error"));
        QCOMPARE(read(sound).value("tone").toString(), "silent");
        elapse(sound, 15000);
        QVERIFY(capture->playing);
        QCOMPARE(capture->volume, .345);
        QCOMPARE(capture->starts, 2);
        sound.setRinging({});
        QVERIFY(!capture->playing);
        sound.setRinging({"next"});
        QVERIFY(!capture->playing);
        QCOMPARE(capture->starts, 2);
    }

    void newOccurrenceGetsItsOwnFullMinute()
    {
        QTemporaryDir directory;
        auto *capture = new Capture;
        Sound sound(directory.path(), std::unique_ptr<Capture>(capture), now_);
        sound.setRinging({"first"});
        elapse(sound, 59900);
        sound.setRinging({"first", "second"});
        QCOMPARE(capture->starts, 2);
        QCOMPARE(capture->pcm.size(), 48000 * 2 * 60);
        elapse(sound, 100);
        sound.setRinging({"second"});
        QVERIFY(capture->playing);
        elapse(sound, 59899);
        QVERIFY(capture->playing);
        QCOMPARE(capture->starts, 2);
        elapse(sound, 1);
        QVERIFY(!capture->playing);
    }

    void privateImportAndRestore()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("custom.wav");
        const auto bytes = wav(44100, 2, 4);
        QFile original(path);
        QVERIFY(original.open(QFile::WriteOnly));
        QCOMPARE(original.write(bytes), bytes.size());
        original.close();
        {
            Sound sound(directory.path(), std::make_unique<Capture>(), now_);
            const auto response = save(sound, "custom", path);
            QVERIFY(!response.contains("error"));
            QCOMPARE(read(sound).value("filename").toString(), "custom.wav");
            QVERIFY(!save(sound, "silent").contains("error"));
        }
        QVERIFY(original.remove());
        QFile settings(directory.filePath("sound.json"));
        QVERIFY(settings.open(QFile::ReadOnly));
        QVERIFY(!settings.readAll().contains(directory.path().toUtf8()));
        struct stat st{};
        QCOMPARE(::fstat(settings.handle(), &st), 0);
        QCOMPARE(st.st_mode & 0777, 0600u);
        auto *capture = new Capture;
        Sound restored(directory.path(), std::unique_ptr<Capture>(capture), now_);
        QCOMPARE(read(restored).value("tone").toString(), "silent");
        QVERIFY(!save(restored, "custom").contains("error"));
        QVERIFY(read(restored, "soundPreview").value("previewing").toBool());
        QCOMPARE(capture->rate, 44100);
        QCOMPARE(capture->channels, 2);
        QCOMPARE(capture->pcm.first(bytes.size() - 44), bytes.sliced(44));
    }

    void rejectsUnsupportedFilesAndSettings()
    {
        QTemporaryDir directory;
        Sound sound(directory.path(), std::make_unique<Capture>(), now_);
        QVERIFY(save(sound, "custom").contains("error"));
        QVERIFY(save(sound, "other").contains("error"));
        QVERIFY(save(sound, "pulse", {}, 101).contains("error"));
        QVERIFY(save(sound, "custom", "https://example.invalid/tone.wav").contains("error"));
        QFile file(directory.filePath("bad.wav"));
        const auto badChunk = wav().replace(40, 4, QByteArray(4, char(255)));
        const QList<QByteArray> invalid{"bogus", wav().chopped(1), wav(96000), wav(8000, 3), wav(8000, 1, 16),
                                       wav(48000, 2, 12), badChunk, wav().replace(20, 2, "XX")};
        for (const auto &bytes : invalid) {
            QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
            QCOMPARE(file.write(bytes), bytes.size());
            file.close();
            QVERIFY(save(sound, "custom", file.fileName()).contains("error"));
            QCOMPARE(read(sound).value("tone").toString(), "chime");
        }
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        QVERIFY(file.write(wav()) > 0);
        file.close();
        const auto link = directory.filePath("link.wav");
        QVERIFY(file.link(link));
        QVERIFY(save(sound, "custom", link).contains("error"));
    }

    void muteAndPlaybackFailure()
    {
        QTemporaryDir directory;
        auto *capture = new Capture;
        Sound sound(directory.path(), std::unique_ptr<Capture>(capture), now_);
        QVERIFY(!save(sound, "silent").contains("error"));
        sound.setRinging({"x"});
        QVERIFY(!save(sound, "pulse", {}, 0).contains("error"));
        sound.setRinging({"y"});
        QCOMPARE(capture->starts, 0);
        sound.setRinging({});
        QVERIFY(!save(sound, "pulse").contains("error"));
        capture->failed = true;
        QVERIFY(sound.request({{"action", "soundPreview"}}).contains("error"));
        QVERIFY(!capture->playing);
        capture->failed = false;
        QVERIFY(!sound.request({{"action", "soundPreview"}}).contains("error"));
        capture->failed = true;
        elapse(sound, 50);
        QVERIFY(!capture->playing);
        QVERIFY(sound.request({{"action", "read"}}).contains("error"));
    }
};

} // namespace

QTEST_GUILESS_MAIN(ClockSoundTest)
#include "clock_sound_test.moc"
