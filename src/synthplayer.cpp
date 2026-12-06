#include "synthplayer.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

QStringList expandPrefixDirs(const QString &parentDir, const QString &nameFilter) {
    QDir dir(parentDir);
    if (!dir.exists())
        return {};
    const QStringList entries = dir.entryList({nameFilter}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    QStringList result;
    result.reserve(entries.size());
    for (const QString &entry : entries)
        result.append(dir.filePath(entry));
    return result;
}

bool isSoundFontFile(const QFileInfo &fi) {
    if (!fi.exists() || !fi.isFile())
        return false;
    const QString suffix = fi.suffix().toLower();
    return suffix == QLatin1String("sf2") || suffix == QLatin1String("sf3");
}

QString readConfigSoundFont(const QString &configPath) {
    const QString path = configPath.isEmpty()
        ? QDir::homePath() + QStringLiteral("/.config/omakord/config.json")
        : configPath;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return {};
    return doc.object().value(QStringLiteral("soundfont")).toString().trimmed();
}

QString findExecutableHelper(const QString &overridePath, const QString &defaultName) {
    if (!overridePath.isEmpty()) {
        if (overridePath.contains(QLatin1Char('/'))) {
            const QFileInfo fi(overridePath);
            return (fi.exists() && fi.isExecutable()) ? fi.absoluteFilePath() : QString();
        }
        return QStandardPaths::findExecutable(overridePath);
    }
    return QStandardPaths::findExecutable(defaultName);
}

QString playbackTempDir() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                        + QStringLiteral("/omakord-playback");
    QDir().mkpath(dir);
    return dir;
}

} // namespace

SynthPlayer::SynthPlayer(const QString &binaryPath,
                         const QString &soundFontOverride,
                         const QStringList &searchDirs,
                         const QString &configPath,
                         QObject *parent,
                         const QString &pwPlayOverride)
    : QObject(parent),
      m_binaryOverride(binaryPath),
      m_pwPlayOverride(pwPlayOverride),
      m_soundFontOverride(soundFontOverride),
      m_searchDirs(searchDirs),
      m_configPath(configPath) {
    m_playheadTimer.setInterval(20); // 50 fps smooth playhead tracking
    connect(&m_playheadTimer, &QTimer::timeout, this, [this] {
        if (!m_playing)
            return;
        double pos = m_startOffset + (m_clock.elapsed() / 1000.0);
        if (m_durationSeconds > 0.0 && pos > m_durationSeconds)
            pos = m_durationSeconds;
        m_playhead = pos;
        emit playheadChanged(m_playhead);
    });

    m_killTimer.setSingleShot(true);
    connect(&m_killTimer, &QTimer::timeout, this, [this] {
        if (m_process && m_process->state() != QProcess::NotRunning)
            m_process->kill();
    });

    refreshSoundFont();
}

SynthPlayer::~SynthPlayer() {
    m_playheadTimer.stop();
    m_killTimer.stop();
    stopPreview();
    if (m_process) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->terminate();
            if (!m_process->waitForFinished(500)) {
                m_process->kill();
                m_process->waitForFinished(500);
            }
        }
        delete m_process;
        m_process = nullptr;
    }
    cleanupTempFile();
}

QString SynthPlayer::findFluidSynthBinary(const QString &overridePath) {
    return findExecutableHelper(overridePath, QStringLiteral("fluidsynth"));
}

QString SynthPlayer::findPwPlayBinary(const QString &overridePath) {
    return findExecutableHelper(overridePath, QStringLiteral("pw-play"));
}

QString SynthPlayer::resolvedBinary() const {
    return findFluidSynthBinary(m_binaryOverride);
}

QString SynthPlayer::resolvedPwPlayBinary() const {
    return findPwPlayBinary(m_pwPlayOverride);
}

void SynthPlayer::setPwPlayBinary(const QString &overridePath) {
    if (overridePath == m_pwPlayOverride)
        return;
    m_pwPlayOverride = overridePath;
    emit soundFontChanged();
}

QString SynthPlayer::engineName() const {
    if (fluidSynthReady())
        return QStringLiteral("FluidSynth");
    if (builtInSynthReady())
        return QStringLiteral("Built-in Synth");
    return QStringLiteral("Unavailable");
}

QStringList SynthPlayer::defaultSoundFontDirs() {
    QStringList dirs;
    // 1. Standard Linux SoundFont locations.
    dirs << QStringLiteral("/usr/share/soundfonts")
         << QStringLiteral("/usr/share/sounds/sf2");

    // 2. MuseScore 4 bundled SoundFonts.
    const QString localShare = QDir::homePath() + QStringLiteral("/.local/share");
    dirs << expandPrefixDirs(localShare, QStringLiteral("MuseScore*"))
         << expandPrefixDirs(QStringLiteral("/usr/share"), QStringLiteral("mscore*"))
         << expandPrefixDirs(QStringLiteral("/usr/share"), QStringLiteral("musescore*"))
         << expandPrefixDirs(QStringLiteral("/opt"), QStringLiteral("musescore*"));
    return dirs;
}

QString SynthPlayer::findSoundFont(const QStringList &searchDirs) {
    for (const QString &entry : searchDirs) {
        if (entry.isEmpty())
            continue;
        const QFileInfo fi(entry);
        if (isSoundFontFile(fi))
            return fi.absoluteFilePath();
        if (!fi.exists() || !fi.isDir())
            continue;

        QStringList matches;
        QDirIterator it(fi.absoluteFilePath(),
                        {QStringLiteral("*.sf2"), QStringLiteral("*.SF2"),
                         QStringLiteral("*.sf3"), QStringLiteral("*.SF3")},
                        QDir::Files,
                        QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext())
            matches.append(it.next());
        if (!matches.isEmpty()) {
            std::sort(matches.begin(), matches.end());
            return matches.first();
        }
    }
    return {};
}

QString SynthPlayer::resolveSoundFont(const QString &overridePath,
                                      const QStringList &searchDirs,
                                      const QString &configPath) {
    if (!overridePath.isEmpty()) {
        const QFileInfo fi(overridePath);
        if (fi.exists() && fi.isFile())
            return fi.absoluteFilePath();
    }

    const QString envPath = qEnvironmentVariable("OMAKORD_SOUNDFONT").trimmed();
    if (!envPath.isEmpty()) {
        const QFileInfo fi(envPath);
        if (fi.exists() && fi.isFile())
            return fi.absoluteFilePath();
    }

    const QString cfgPath = readConfigSoundFont(configPath);
    if (!cfgPath.isEmpty()) {
        const QFileInfo fi(cfgPath);
        if (fi.exists() && fi.isFile())
            return fi.absoluteFilePath();
    }

    return findSoundFont(searchDirs.isEmpty() ? defaultSoundFontDirs() : searchDirs);
}

void SynthPlayer::refreshSoundFont() {
    const QString resolved = resolveSoundFont(m_soundFontOverride, m_searchDirs, m_configPath);
    if (resolved == m_soundFontPath)
        return;
    m_soundFontPath = resolved;
    emit soundFontChanged();
}

QString SynthPlayer::missingReason() const {
    if (ready())
        return {};
    return tr("No playback engine available. Install 'pipewire' (pw-play) or 'fluidsynth' with a SoundFont.");
}

QByteArray SynthPlayer::renderNotesToWav(const QVector<MidiNote> &notes,
                                         double startTimeSeconds,
                                         int sampleRate) {
    if (notes.isEmpty() || sampleRate <= 0)
        return {};

    const double startOffset = std::max(0.0, startTimeSeconds);
    constexpr double kAttackSec = 0.008;
    constexpr double kDecaySec = 0.18;
    constexpr double kSustainLevel = 0.55;
    constexpr double kReleaseSec = 0.14;

    double maxRelEnd = 0.0;
    QVector<MidiNote> activeNotes;
    activeNotes.reserve(notes.size());
    for (const MidiNote &n : notes) {
        if (n.end <= startOffset + 0.001)
            continue;
        MidiNote shifted = n;
        shifted.start = std::max(0.0, n.start - startOffset);
        shifted.end = std::max(shifted.start + 0.02, n.end - startOffset);
        if (shifted.end > maxRelEnd)
            maxRelEnd = shifted.end;
        activeNotes.append(shifted);
    }

    if (activeNotes.isEmpty() || maxRelEnd <= 0.0)
        return {};

    const double totalDuration = maxRelEnd + kReleaseSec + 0.02;
    const int totalFrames = std::max(1, static_cast<int>(std::ceil(totalDuration * sampleRate)));
    std::vector<double> mixL(static_cast<size_t>(totalFrames), 0.0);
    std::vector<double> mixR(static_cast<size_t>(totalFrames), 0.0);

    const double sr = static_cast<double>(sampleRate);

    for (const MidiNote &n : activeNotes) {
        const double freq = 440.0 * std::pow(2.0, (n.pitch - 69) / 12.0);
        const double noteDur = n.end - n.start;
        const int startFrame = std::clamp(static_cast<int>(std::floor(n.start * sr)), 0, totalFrames - 1);
        const int endFrame = std::clamp(static_cast<int>(std::ceil((n.end + kReleaseSec) * sr)),
                                        startFrame + 1, totalFrames);

        const double vel = std::clamp(static_cast<double>(n.velocity) / 127.0, 0.05, 1.0);
        const double gain = 0.28 * std::pow(vel, 1.15);

        // Gentle keyboard stereo spread: bass slightly left, treble slightly right.
        const double pan = std::clamp((n.pitch - 60) / 48.0, -0.35, 0.35);
        const double gainL = gain * std::sqrt(0.5 * (1.0 - pan));
        const double gainR = gain * std::sqrt(0.5 * (1.0 + pan));

        const double w1 = kTwoPi * freq;
        const double w2 = w1 * 2.0;
        const double w3 = w1 * 3.0;
        const double w4 = w1 * 4.0;
        const bool playH2 = (freq * 2.0) < (sr * 0.45);
        const bool playH3 = (freq * 3.0) < (sr * 0.45);
        const bool playH4 = (freq * 4.0) < (sr * 0.45);

        for (int f = startFrame; f < endFrame; ++f) {
            const double t = static_cast<double>(f - startFrame) / sr;
            double env = 0.0;
            if (t < noteDur) {
                if (t < kAttackSec) {
                    env = t / kAttackSec;
                } else {
                    const double dt = t - kAttackSec;
                    const double decayEnv = kSustainLevel + (1.0 - kSustainLevel) * std::exp(-dt / kDecaySec);
                    env = decayEnv * std::exp(-0.55 * dt);
                }
            } else {
                const double relT = t - noteDur;
                if (relT >= kReleaseSec)
                    continue;
                const double dtEnd = std::max(0.0, noteDur - kAttackSec);
                const double endLevel = (noteDur < kAttackSec)
                    ? (noteDur / kAttackSec)
                    : ((kSustainLevel + (1.0 - kSustainLevel) * std::exp(-dtEnd / kDecaySec)) * std::exp(-0.55 * dtEnd));
                const double relFrac = 1.0 - (relT / kReleaseSec);
                env = endLevel * relFrac * relFrac;
            }

            // Warm electric-piano additive timbre (fundamental + decaying 2nd/3rd/4th harmonics).
            double osc = std::sin(w1 * t);
            if (playH2)
                osc += 0.35 * std::exp(-2.2 * t) * std::sin(w2 * t);
            if (playH3)
                osc += 0.14 * std::exp(-4.5 * t) * std::sin(w3 * t);
            if (playH4)
                osc += 0.05 * std::exp(-7.5 * t) * std::sin(w4 * t);

            const double voice = osc * env;
            const size_t idx = static_cast<size_t>(f);
            mixL[idx] += voice * gainL;
            mixR[idx] += voice * gainR;
        }
    }

    constexpr quint16 kChannels = 2;
    constexpr quint16 kBitsPerSample = 16;
    const quint16 blockAlign = kChannels * (kBitsPerSample / 8);
    const quint32 byteRate = static_cast<quint32>(sampleRate) * blockAlign;
    const quint32 dataSize = static_cast<quint32>(totalFrames) * blockAlign;
    const quint32 riffSize = 36u + dataSize;

    QByteArray wav;
    wav.resize(static_cast<int>(44u + dataSize));
    char *p = wav.data();

    memcpy(p + 0, "RIFF", 4);
    qToLittleEndian<quint32>(riffSize, reinterpret_cast<uchar *>(p + 4));
    memcpy(p + 8, "WAVE", 4);
    memcpy(p + 12, "fmt ", 4);
    qToLittleEndian<quint32>(16u, reinterpret_cast<uchar *>(p + 16));
    qToLittleEndian<quint16>(1u, reinterpret_cast<uchar *>(p + 20));
    qToLittleEndian<quint16>(kChannels, reinterpret_cast<uchar *>(p + 22));
    qToLittleEndian<quint32>(static_cast<quint32>(sampleRate), reinterpret_cast<uchar *>(p + 24));
    qToLittleEndian<quint32>(byteRate, reinterpret_cast<uchar *>(p + 28));
    qToLittleEndian<quint16>(blockAlign, reinterpret_cast<uchar *>(p + 32));
    qToLittleEndian<quint16>(kBitsPerSample, reinterpret_cast<uchar *>(p + 34));
    memcpy(p + 36, "data", 4);
    qToLittleEndian<quint32>(dataSize, reinterpret_cast<uchar *>(p + 40));

    auto *outPtr = reinterpret_cast<uchar *>(p + 44);
    for (int f = 0; f < totalFrames; ++f) {
        const size_t idx = static_cast<size_t>(f);
        // Soft-clip limiter ensures chords never clip or distort.
        const double l = std::tanh(mixL[idx]);
        const double r = std::tanh(mixR[idx]);
        const qint16 sL = static_cast<qint16>(std::clamp(std::lround(l * 32767.0), -32768L, 32767L));
        const qint16 sR = static_cast<qint16>(std::clamp(std::lround(r * 32767.0), -32768L, 32767L));
        qToLittleEndian<qint16>(sL, outPtr + f * 4);
        qToLittleEndian<qint16>(sR, outPtr + f * 4 + 2);
    }

    return wav;
}

bool SynthPlayer::renderNotesToWavFile(const QVector<MidiNote> &notes,
                                       const QString &wavPath,
                                       double startTimeSeconds,
                                       int sampleRate,
                                       QString *errorOut) {
    const QByteArray wav = renderNotesToWav(notes, startTimeSeconds, sampleRate);
    if (wav.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("No playable notes after playhead position.");
        return false;
    }
    QSaveFile file(wavPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(wav) != wav.size() || !file.commit()) {
        file.cancelWriting();
        if (errorOut)
            *errorOut = QStringLiteral("Could not write synthesized WAV file: %1").arg(wavPath);
        return false;
    }
    return true;
}

bool SynthPlayer::playNotes(const QVector<MidiNote> &notes, double startTimeSeconds) {
    stop();
    stopPreview();

    if (notes.isEmpty()) {
        emit errorOccurred(tr("No notes to play."));
        return false;
    }

    refreshSoundFont();

    double maxEnd = 0.0;
    for (const MidiNote &n : notes) {
        if (n.end > maxEnd)
            maxEnd = n.end;
    }
    const double startOffset = (startTimeSeconds >= maxEnd - 0.01) ? 0.0 : std::max(0.0, startTimeSeconds);

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss-zzz"));
    const QString dir = playbackTempDir();

    // 1. Prefer FluidSynth when a real SoundFont + fluidsynth binary are available.
    if (fluidSynthReady()) {
        NoteModel sliced;
        QVector<MidiNote> shiftedNotes;
        shiftedNotes.reserve(notes.size());
        for (const MidiNote &n : notes) {
            if (n.end <= startOffset + 0.005)
                continue;
            MidiNote copy = n;
            copy.start = std::max(0.0, n.start - startOffset);
            copy.end = std::max(copy.start + 0.02, n.end - startOffset);
            shiftedNotes.append(copy);
        }
        if (shiftedNotes.isEmpty()) {
            emit errorOccurred(tr("No notes to play after playhead."));
            return false;
        }
        sliced.setNotes(shiftedNotes, /*pushUndo=*/false, /*markAsDirty=*/false);
        const QString tempMid = QDir(dir).filePath(QStringLiteral("omakord-%1.mid").arg(stamp));
        QString err;
        if (!sliced.saveMidiAtomic(tempMid, &err)) {
            emit errorOccurred(err);
            return false;
        }

        m_activeTempFile = tempMid;
        m_activeEngineLabel = QStringLiteral("FluidSynth");
        m_stopping = false;
        m_errorReported = false;
        m_startOffset = startOffset;
        m_durationSeconds = maxEnd;
        m_playhead = startOffset;

        m_process = new QProcess(this);
        connect(m_process, &QProcess::finished, this, &SynthPlayer::handleProcessFinished);
        connect(m_process, &QProcess::errorOccurred, this, &SynthPlayer::handleProcessError);

        const QStringList args = {
            QStringLiteral("-ni"),
            m_soundFontPath,
            tempMid,
        };

        m_playing = true;
        m_clock.start();
        m_playheadTimer.start();
        emit playheadChanged(m_playhead);
        emit playingChanged();

        m_process->start(resolvedBinary(), args);
        return true;
    }

    // 2. Seamless zero-dependency Built-in PipeWire Synth fallback via pw-play.
    const QString pwPlay = resolvedPwPlayBinary();
    if (pwPlay.isEmpty()) {
        emit errorOccurred(missingReason());
        return false;
    }

    const QString tempWav = QDir(dir).filePath(QStringLiteral("omakord-%1.wav").arg(stamp));
    QString err;
    if (!renderNotesToWavFile(notes, tempWav, startOffset, kSynthSampleRate, &err)) {
        emit errorOccurred(err);
        return false;
    }

    m_activeTempFile = tempWav;
    m_activeEngineLabel = QStringLiteral("Built-in Synth");
    m_stopping = false;
    m_errorReported = false;
    m_startOffset = startOffset;
    m_durationSeconds = maxEnd;
    m_playhead = startOffset;

    m_process = new QProcess(this);
    connect(m_process, &QProcess::finished, this, &SynthPlayer::handleProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &SynthPlayer::handleProcessError);

    m_playing = true;
    m_clock.start();
    m_playheadTimer.start();
    emit playheadChanged(m_playhead);
    emit playingChanged();

    m_process->start(pwPlay, {tempWav});
    return true;
}

bool SynthPlayer::playMidiFile(const QString &midiPath, double durationSeconds) {
    stop();
    stopPreview();

    if (!QFileInfo::exists(midiPath)) {
        emit errorOccurred(tr("MIDI file not found for playback: %1").arg(midiPath));
        return false;
    }

    refreshSoundFont();

    if (fluidSynthReady()) {
        m_activeTempFile.clear();
        m_activeEngineLabel = QStringLiteral("FluidSynth");
        m_stopping = false;
        m_errorReported = false;
        m_startOffset = 0.0;
        m_durationSeconds = durationSeconds;
        m_playhead = 0.0;

        m_process = new QProcess(this);
        connect(m_process, &QProcess::finished, this, &SynthPlayer::handleProcessFinished);
        connect(m_process, &QProcess::errorOccurred, this, &SynthPlayer::handleProcessError);

        const QStringList args = {
            QStringLiteral("-ni"),
            m_soundFontPath,
            midiPath,
        };

        m_playing = true;
        m_clock.start();
        m_playheadTimer.start();
        emit playheadChanged(0.0);
        emit playingChanged();

        m_process->start(resolvedBinary(), args);
        return true;
    }

    if (builtInSynthReady()) {
        NoteModel model;
        QString err;
        if (!model.loadMidiFile(midiPath, &err)) {
            emit errorOccurred(err);
            return false;
        }
        return playNotes(model.notes(), 0.0);
    }

    emit errorOccurred(missingReason());
    return false;
}

bool SynthPlayer::previewPitch(int pitch, int velocity) {
    if (m_playing)
        return false;
    const QString pwPlay = resolvedPwPlayBinary();
    if (pwPlay.isEmpty())
        return false;

    stopPreview();

    MidiNote note;
    note.pitch = qBound(0, pitch, 127);
    note.start = 0.0;
    note.end = 0.24;
    note.velocity = qBound(1, velocity, 127);
    note.channel = 0;

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss-zzz"));
    const QString tempWav = QDir(playbackTempDir()).filePath(QStringLiteral("preview-%1.wav").arg(stamp));
    if (!renderNotesToWavFile({note}, tempWav, 0.0, kSynthSampleRate))
        return false;

    m_previewTempFile = tempWav;
    m_previewProcess = new QProcess(this);
    connect(m_previewProcess, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        if (m_previewProcess) {
            m_previewProcess->deleteLater();
            m_previewProcess = nullptr;
        }
        if (!m_previewTempFile.isEmpty()) {
            QFile::remove(m_previewTempFile);
            m_previewTempFile.clear();
        }
    });
    m_previewProcess->start(pwPlay, {tempWav});
    return true;
}

void SynthPlayer::stopPreview() {
    if (m_previewProcess) {
        m_previewProcess->disconnect(this);
        if (m_previewProcess->state() != QProcess::NotRunning) {
            m_previewProcess->terminate();
            if (!m_previewProcess->waitForFinished(200)) {
                m_previewProcess->kill();
                m_previewProcess->waitForFinished(200);
            }
        }
        m_previewProcess->deleteLater();
        m_previewProcess = nullptr;
    }
    if (!m_previewTempFile.isEmpty()) {
        QFile::remove(m_previewTempFile);
        m_previewTempFile.clear();
    }
}

void SynthPlayer::cleanupTempFile() {
    if (!m_activeTempFile.isEmpty()) {
        QFile::remove(m_activeTempFile);
        m_activeTempFile.clear();
    }
}

void SynthPlayer::stop() {
    m_playheadTimer.stop();
    m_killTimer.stop();

    if (!m_process) {
        cleanupTempFile();
        if (m_playing) {
            m_playing = false;
            emit playingChanged();
        }
        return;
    }

    m_stopping = true;
    QProcess *proc = m_process;
    m_process = nullptr;
    proc->disconnect(this);

    if (proc->state() != QProcess::NotRunning) {
        proc->terminate();
        if (!proc->waitForFinished(400)) {
            proc->kill();
            proc->waitForFinished(400);
        }
    }
    proc->deleteLater();
    cleanupTempFile();

    if (m_playing) {
        m_playing = false;
        emit playingChanged();
    }
}

void SynthPlayer::handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_playheadTimer.stop();
    m_killTimer.stop();

    QString stderrText;
    if (m_process) {
        stderrText = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        m_process->deleteLater();
        m_process = nullptr;
    }
    cleanupTempFile();

    const bool wasPlaying = m_playing;
    m_playing = false;
    if (wasPlaying)
        emit playingChanged();

    if (m_stopping || m_errorReported)
        return;

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        const QString detail = stderrText.isEmpty()
            ? tr("%1 exited unexpectedly").arg(m_activeEngineLabel)
            : stderrText;
        emit errorOccurred(tr("Playback failed (exit %1): %2").arg(exitCode).arg(detail));
        return;
    }

    if (m_durationSeconds > 0.0) {
        m_playhead = m_durationSeconds;
        emit playheadChanged(m_playhead);
    }
    emit playbackFinished();
}

void SynthPlayer::handleProcessError(QProcess::ProcessError error) {
    if (m_stopping && error != QProcess::FailedToStart)
        return;

    if (error == QProcess::FailedToStart) {
        m_playheadTimer.stop();
        m_killTimer.stop();
        const QString errStr = m_process ? m_process->errorString() : tr("failed to start");
        if (m_process) {
            m_process->deleteLater();
            m_process = nullptr;
        }
        cleanupTempFile();
        m_errorReported = true;
        if (m_playing) {
            m_playing = false;
            emit playingChanged();
        }
        emit errorOccurred(tr("Failed to start %1: %2").arg(m_activeEngineLabel, errStr));
    }
}
