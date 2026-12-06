#include "synthplayer.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <algorithm>

namespace {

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

} // namespace

SynthPlayer::SynthPlayer(const QString &binaryPath,
                         const QString &soundFontOverride,
                         const QStringList &searchDirs,
                         const QString &configPath,
                         QObject *parent)
    : QObject(parent),
      m_binaryOverride(binaryPath),
      m_soundFontOverride(soundFontOverride),
      m_searchDirs(searchDirs),
      m_configPath(configPath) {
    m_playheadTimer.setInterval(33);
    connect(&m_playheadTimer, &QTimer::timeout, this, [this] {
        if (!m_playing)
            return;
        double pos = m_clock.elapsed() / 1000.0;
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
}

QString SynthPlayer::findFluidSynthBinary(const QString &overridePath) {
    if (!overridePath.isEmpty()) {
        if (overridePath.contains(QLatin1Char('/'))) {
            const QFileInfo fi(overridePath);
            return (fi.exists() && fi.isExecutable()) ? fi.absoluteFilePath() : QString();
        }
        return QStandardPaths::findExecutable(overridePath);
    }
    return QStandardPaths::findExecutable(QStringLiteral("fluidsynth"));
}

QString SynthPlayer::resolvedBinary() const {
    return findFluidSynthBinary(m_binaryOverride);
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
    // Priority 1: explicit override, OMAKORD_SOUNDFONT env var, or config.json override.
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

    // Priority 2 & 3: standard system soundfont directories and MuseScore bundled soundfonts.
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
    if (resolvedBinary().isEmpty())
        return tr("FluidSynth not found. Install 'fluidsynth' for MIDI playback.");
    if (m_soundFontPath.isEmpty())
        return tr("No SoundFont found. Install 'soundfont-fluid' or set OMAKORD_SOUNDFONT.");
    return {};
}

bool SynthPlayer::playMidiFile(const QString &midiPath, double durationSeconds) {
    stop();

    if (!QFileInfo::exists(midiPath)) {
        emit errorOccurred(tr("MIDI file not found for playback: %1").arg(midiPath));
        return false;
    }

    const QString binary = resolvedBinary();
    if (binary.isEmpty()) {
        emit errorOccurred(tr("FluidSynth not found. Install 'fluidsynth' for MIDI playback."));
        return false;
    }

    refreshSoundFont();
    if (m_soundFontPath.isEmpty()) {
        emit errorOccurred(tr("No SoundFont found. Install 'soundfont-fluid' or set OMAKORD_SOUNDFONT."));
        return false;
    }

    m_stopping = false;
    m_errorReported = false;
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

    m_process->start(binary, args);
    return true;
}

void SynthPlayer::stop() {
    m_playheadTimer.stop();
    m_killTimer.stop();

    if (!m_process) {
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

    const bool wasPlaying = m_playing;
    m_playing = false;
    if (wasPlaying)
        emit playingChanged();

    if (m_stopping || m_errorReported)
        return;

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        const QString detail = stderrText.isEmpty()
            ? tr("fluidsynth exited unexpectedly")
            : stderrText;
        emit errorOccurred(tr("MIDI playback failed (exit %1): %2").arg(exitCode).arg(detail));
        return;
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
        m_errorReported = true;
        if (m_playing) {
            m_playing = false;
            emit playingChanged();
        }
        emit errorOccurred(tr("Failed to start FluidSynth: %1").arg(errStr));
    }
}
