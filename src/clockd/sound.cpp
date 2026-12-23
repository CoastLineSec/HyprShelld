#include "sound.h"
#include "state_file.h"

#include <QAudioDevice>
#include <QAudioSink>
#include <QBuffer>
#include <QJsonArray>
#include <QMediaDevices>
#include <QtEndian>

#include <cmath>
#include <fcntl.h>
#include <numbers>
#include <utility>

namespace HyprShelld::Clock {
namespace {

constexpr auto fileName = "sound.json";
constexpr auto ringFile = "ringing.json";
constexpr int maxWave = 2 * 1024 * 1024;
constexpr int maxSettings = 3 * 1024 * 1024;
constexpr int ringLimit = 60000;
constexpr int previewLimit = 5000;

class Speaker final : public Sound::Output {
public:
    bool start(QByteArray samples, int rate, int channels, qreal gain) override
    {
        const auto device = QMediaDevices::defaultAudioOutput();
        QAudioFormat format;
        format.setSampleRate(rate);
        format.setChannelCount(channels);
        format.setSampleFormat(QAudioFormat::Int16);
        if (device.isNull() || !device.isFormatSupported(format))
            return false;
        buffer_.setData(samples);
        if (!buffer_.open(QIODevice::ReadOnly))
            return false;
        sink_ = std::make_unique<QAudioSink>(device, format);
        sink_->setVolume(gain);
        sink_->start(&buffer_);
        return sink_->error() == QAudio::NoError;
    }

    bool setGain(qreal gain) override
    {
        sink_->setVolume(gain);
        return sink_->error() == QAudio::NoError;
    }

    void stop() override
    {
        if (sink_)
            sink_->reset();
        sink_.reset();
        buffer_.close();
        buffer_.setData({});
    }

private:
    QBuffer buffer_;
    std::unique_ptr<QAudioSink> sink_;
};

struct Clip {
    int rate = 0;
    int channels = 0;
    QByteArray samples;
};

// Decode bounded integer PCM directly. No media URLs, codecs, or metadata go to the audio backend.
Clip decode(const QByteArray &wave)
{
    if (wave.size() < 44 || wave.size() > maxWave || !wave.startsWith("RIFF") ||
        wave.sliced(8, 4) != "WAVE" || qFromLittleEndian<quint32>(wave.data() + 4) != wave.size() - 8)
        return {};
    Clip clip;
    qsizetype pos = 12;
    while (pos + 8 <= wave.size()) {
        const auto type = wave.sliced(pos, 4);
        const auto size = qFromLittleEndian<quint32>(wave.data() + pos + 4);
        pos += 8;
        if (size > wave.size() - pos)
            return {};
        if (type == "fmt ") {
            if (clip.rate || size < 16)
                return {};
            const auto *fmt = wave.data() + pos;
            const auto rate = qFromLittleEndian<quint32>(fmt + 4);
            clip.channels = qFromLittleEndian<quint16>(fmt + 2);
            if (qFromLittleEndian<quint16>(fmt) != 1 || rate < 8000 || rate > 48000 ||
                (clip.channels != 1 && clip.channels != 2) ||
                qFromLittleEndian<quint32>(fmt + 8) != rate * clip.channels * 2 ||
                qFromLittleEndian<quint16>(fmt + 12) != clip.channels * 2 ||
                qFromLittleEndian<quint16>(fmt + 14) != 16)
                return {};
            clip.rate = int(rate);
        } else if (type == "data") {
            if (!clip.samples.isEmpty() || !clip.rate || !size || size % (clip.channels * 2))
                return {};
            const auto frames = size / (2 * clip.channels);
            if (frames * 10 < quint32(clip.rate) || frames > 15u * clip.rate)
                return {};
            clip.samples = wave.sliced(pos, size);
        }
        pos += size + (size & 1u);
    }
    return pos == wave.size() ? clip : Clip{};
}

QByteArray importWave(const QString &path)
{
    if (!QDir::isAbsolutePath(path) || path.contains(QChar::Null))
        return {};
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return {};
    QFile file;
    if (!file.open(fd, QFile::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    struct stat status{};
    if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_size > maxWave)
        return {};
    return file.read(maxWave + 1);
}

Clip melody(bool chime)
{
    constexpr int rate = 48000;
    QByteArray samples(rate * 2 * 3, '\0');
    auto note = [&](double start, double frequency, double duration) {
        for (int i = 0; i < int(rate * duration); ++i) {
            const double t = double(i) / rate;
            const double envelope = std::min({1., t / .016, (duration - t) / .04}) *
                                    std::exp(-(chime ? 3.4 : 1.8) * t);
            const double angle = 2 * std::numbers::pi * frequency * t;
            const double wave = std::sin(angle) + .16 * std::sin(2 * angle);
            auto *dest = samples.data() + 2 * (int(start * rate) + i);
            const auto mixed = qFromLittleEndian<qint16>(dest) + int(15000 * wave * envelope);
            qToLittleEndian<qint16>(qint16(std::clamp(mixed, -32768, 32767)), dest);
        }
    };
    if (chime) {
        note(0, 523.25, 1.1);
        note(.27, 659.25, 1.1);
        note(.55, 783.99, 1.5);
    } else {
        for (double offset : {0., .3, 1.5, 1.8})
            note(offset, 698.46, .22);
    }
    return {rate, 1, samples};
}

} // namespace

Sound::Sound(const QString &directory, std::unique_ptr<Output> output, Store::Now now)
    : directory_(QDir::cleanPath(directory)), output_(output ? std::move(output) : std::make_unique<Speaker>()),
      now_(std::move(now)), loaded_(load())
{
    if (!loaded_)
        error_ = QStringLiteral("Cannot read Clock sound settings. Check the data and permissions.");
    timer_.setInterval(100);
    connect(&timer_, &QTimer::timeout, this, &Sound::updatePlayback);
}

bool Sound::Settings::configure(const QVariantMap &data)
{
    tone = data.value("tone").toString();
    volume = QJsonValue::fromVariant(data.value("volume")).toInt(-1);
    ramp = data.value("ramp").toBool();
    return (tone == "chime" || tone == "pulse" || tone == "custom" || tone == "silent") &&
           volume >= 0 && volume <= 100 && data.value("ramp").typeId() == QMetaType::Bool;
}

bool Sound::Settings::valid() const
{
    if (wav.isEmpty())
        return filename.isEmpty() && tone != "custom";
    return !filename.isEmpty() && filename == QFileInfo(filename).fileName() &&
           StateFile::validLabel(filename) && !decode(wav).samples.isEmpty();
}

bool Sound::load()
{
    QJsonObject data;
    if (!StateFile::read(directory_, fileName, data, maxSettings))
        return false;
    if (data.isEmpty())
        return true;
    Settings saved;
    if (data.size() != 6 || data.value("version").toInt() != 1 || !data.value("wav").isString() ||
        !data.value("filename").isString() || !saved.configure(data.toVariantMap()))
        return false;
    const auto decoded = QByteArray::fromBase64Encoding(data.value("wav").toString().toLatin1(),
                                                        QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded)
        return false;
    saved.filename = data.value("filename").toString();
    saved.wav = decoded.decoded;
    if (!saved.valid())
        return false;
    settings_ = std::move(saved);
    return true;
}

QString Sound::save(const QVariantMap &action)
{
    auto next = settings_;
    if (!next.configure(action) || action.value("path", QString()).typeId() != QMetaType::QString)
        return QStringLiteral("Choose a sound, a volume from 0 to 100 and a fade setting.");
    const auto path = action.value("path").toString();
    if (!path.isEmpty()) {
        next.filename = QFileInfo(path).fileName();
        next.wav = importWave(path);
        if (next.wav.isEmpty() || next.filename.isEmpty())
            return QStringLiteral("Choose a readable, local WAV file up to 2 MiB.");
    }
    if (!next.valid())
        return QStringLiteral("Choose a local 16-bit PCM WAV file, mono or stereo, 8–48 kHz, 0.1–15 seconds, up to 2 MiB.");
    const QJsonObject data{{"version", 1}, {"tone", next.tone}, {"volume", next.volume}, {"ramp", next.ramp},
                           {"filename", next.filename}, {"wav", QString::fromLatin1(next.wav.toBase64())}};
    if (!StateFile::write(directory_, fileName, data, maxSettings))
        return QStringLiteral("Could not save Clock sound settings. Check available space and permissions.");
    settings_ = std::move(next);
    error_.clear();
    if (previewing_)
        stop();
    return {};
}

qint64 Sound::elapsed() const
{
    const auto now = now_();
    const auto delta = !now.bootId.isEmpty() && now.bootId == started_.bootId
                           ? now.bootMs - started_.bootMs
                           : now.utcMs - started_.utcMs;
    return std::max<qint64>(0, delta);
}

qreal Sound::gain(qint64 elapsed) const
{
    if (!playbackRamp_)
        return playbackLevel_;
    const double progress = std::min(1., elapsed / (previewing_ ? 3000. : 30000.));
    return playbackLevel_ * (.15 + .85 * progress);
}

void Sound::play(bool preview)
{
    if (!loaded_ || !settings_.volume || settings_.tone == "silent")
        return;
    if (preview)
        started_ = now_();
    const auto passed = elapsed();
    const auto left = (preview ? previewLimit : ringLimit) - passed;
    if (left <= 0)
        return;
    previewing_ = preview;
    // A settings dialog can still be saving when an alarm takes over its preview.
    playbackLevel_ = settings_.volume / 100.;
    playbackRamp_ = settings_.ramp;
    const auto clip = settings_.tone == "custom" ? decode(settings_.wav) : melody(settings_.tone == "chime");
    if (clip.samples.isEmpty()) {
        fail();
        return;
    }
    // A finite buffer limits playback even if the event loop stalls while the sound is playing.
    const auto length = (clip.rate * left / 1000) * clip.channels * 2;
    auto samples = clip.samples.repeated((length + clip.samples.size() - 1) / clip.samples.size());
    samples.truncate(length);
    if (!output_->start(std::move(samples), clip.rate, clip.channels, gain(passed))) {
        fail();
        return;
    }
    const bool recovered = !error_.isEmpty();
    error_.clear();
    timer_.start();
    if (recovered || preview)
        emit changed();
}

void Sound::fail()
{
    error_ = QStringLiteral("Clock cannot play a sound on the current audio output.");
    const bool preview = previewing_;
    stop();
    if (!preview)
        emit changed();
}

void Sound::stop()
{
    timer_.stop();
    output_->stop();
    if (std::exchange(previewing_, false))
        emit changed();
}

void Sound::updatePlayback()
{
    if (!timer_.isActive())
        return;
    const auto passed = elapsed();
    if (passed >= (previewing_ ? previewLimit : ringLimit))
        stop();
    else if (!output_->setGain(gain(passed)))
        fail();
}

void Sound::setRinging(const QStringList &occurrences)
{
    auto active = occurrences;
    active.removeDuplicates();
    active.sort();
    if (active == active_)
        return;
    const bool fresh = std::any_of(active.cbegin(), active.cend(), [&](const QString &id) {
        return !active_.contains(id);
    });
    active_ = active;
    if (active.isEmpty()) {
        if (!previewing_)
            stop();
        return;
    }
    if (!fresh || !loaded_)
        return;
    stop();
    started_ = now_();
    // Recover the existing cutoff instead of starting another full minute after a service restart.
    QJsonObject prior;
    if (StateFile::read(directory_, ringFile, prior)) {
        const auto ids = prior.value("ids").toArray().toVariantList();
        const auto utc = prior.value("utcMs").toInteger(-1);
        const auto boot = prior.value("bootMs").toInteger(-1);
        const auto bootId = prior.value("bootId").toString();
        const bool sameBoot = !bootId.isEmpty() && bootId == started_.bootId;
        if (utc >= 0 && boot >= 0 && (sameBoot ? boot <= started_.bootMs : utc <= started_.utcMs) &&
            std::all_of(active.cbegin(), active.cend(), [&](const auto &id) { return ids.contains(id); }))
            started_ = {utc, boot, bootId};
    }
    const QJsonObject mark{{"ids", QJsonArray::fromStringList(active)}, {"utcMs", started_.utcMs},
                           {"bootMs", started_.bootMs}, {"bootId", started_.bootId}};
    StateFile::write(directory_, ringFile, mark);
    play(false);
}

QVariantMap Sound::snapshot(const QString &error) const
{
    const QVariantMap sound{{"tone", settings_.tone}, {"volume", settings_.volume}, {"ramp", settings_.ramp},
                            {"filename", settings_.filename}, {"previewing", previewing_}};
    QVariantMap result{{"sound", sound}};
    if (!error.isEmpty() || !error_.isEmpty())
        result["error"] = error.isEmpty() ? error_ : error;
    return result;
}

QVariantMap Sound::request(const QVariantMap &action)
{
    const auto name = action.value("action").toString();
    if (!loaded_ || name == "read")
        return snapshot();
    if (name == "soundSave")
        return snapshot(save(action));
    if (name == "soundPreview") {
        if (!active_.isEmpty())
            return snapshot("Dismiss the ringing alarm before previewing sounds.");
        stop();
        play(true);
    } else if (name == "soundStop") {
        if (previewing_)
            stop();
    } else {
        return snapshot("That sound action is unavailable.");
    }
    return snapshot();
}

} // namespace HyprShelld::Clock
