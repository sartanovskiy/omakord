#include "audiocapture.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

AudioCapture::AudioCapture(const QString &binaryPath,
                           const QString &outputDir,
                           QObject *parent)
    : QObject(parent),
      m_binaryOverride(binaryPath),
      m_outputDir(outputDir) {
    m_elapsedTimer.setInterval(100);
    connect(&m_elapsedTimer, &QTimer::timeout, this, [this] {
        if (!m_recording)
            return;
        m_elapsedSeconds = m_clock.elapsed() / 1000.0;
        emit elapsedSecondsChanged();
    });

    m_killTimer.setSingleShot(true);
    connect(&m_killTimer, &QTimer::timeout, this, [this] {
        if (m_process && m_process->state() != QProcess::NotRunning)
            m_process->kill();
    });
}

AudioCapture::~AudioCapture() {
    m_elapsedTimer.stop();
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

QString AudioCapture::findRecorderBinary(const QString &overridePath) {
    if (!overridePath.isEmpty()) {
        if (overridePath.contains(QLatin1Char('/'))) {
            const QFileInfo fi(overridePath);
            return (fi.exists() && fi.isExecutable()) ? fi.absoluteFilePath() : QString();
        }
        return QStandardPaths::findExecutable(overridePath);
    }
    return QStandardPaths::findExecutable(QStringLiteral("pw-record"));
}

QString AudioCapture::resolvedBinary() const {
    return findRecorderBinary(m_binaryOverride);
}

bool AudioCapture::start() {
    if (m_recording)
        return true;

    const QString binary = resolvedBinary();
    if (binary.isEmpty()) {
        emit errorOccurred(tr("pw-record not found. Install 'pipewire' (pipewire-audio) to capture system audio."));
        return false;
    }

    const QString targetDir = m_outputDir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/omakord-capture")
        : m_outputDir;
    if (!QDir().mkpath(targetDir)) {
        emit errorOccurred(tr("Could not create capture directory: %1").arg(targetDir));
        return false;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss-zzz"));
    m_outputPath = QDir(targetDir).filePath(QStringLiteral("capture-%1.wav").arg(stamp));

    m_stopping = false;
    m_errorReported = false;
    m_elapsedSeconds = 0.0;

    m_process = new QProcess(this);
    connect(m_process, &QProcess::finished, this, &AudioCapture::handleProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &AudioCapture::handleProcessError);

    // PipeWire captures the default output sink monitor when stream.capture.sink=true.
    const QStringList args = {
        QStringLiteral("-P"), QStringLiteral("stream.capture.sink=true"),
        QStringLiteral("--rate"), QStringLiteral("44100"),
        QStringLiteral("--format"), QStringLiteral("s16"),
        QStringLiteral("--channels"), QStringLiteral("2"),
        m_outputPath,
    };

    m_recording = true;
    m_clock.start();
    m_elapsedTimer.start();
    emit elapsedSecondsChanged();
    emit recordingChanged();

    m_process->start(binary, args);
    return true;
}

void AudioCapture::stop() {
    if (!m_recording || !m_process)
        return;

    m_stopping = true;
    // SIGTERM lets pw-record flush the RIFF/WAV header cleanly before exiting.
    m_process->terminate();
    m_killTimer.start(2000);
}

void AudioCapture::handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_elapsedTimer.stop();
    m_killTimer.stop();

    QString stderrText;
    if (m_process) {
        stderrText = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        m_process->deleteLater();
        m_process = nullptr;
    }

    m_elapsedSeconds = m_clock.elapsed() / 1000.0;
    emit elapsedSecondsChanged();

    const bool wasRecording = m_recording;
    m_recording = false;
    if (wasRecording)
        emit recordingChanged();

    if (m_errorReported)
        return;

    const QFileInfo fi(m_outputPath);
    const bool hasAudio = fi.exists() && fi.size() > 0;

    if (m_stopping) {
        // PipeWire's pw-record exits with status 1 after flushing WAV on SIGTERM/SIGINT.
        if (hasAudio) {
            emit captureFinished(m_outputPath);
        } else {
            QFile::remove(m_outputPath);
            const QString detail = stderrText.isEmpty() ? QString() : QStringLiteral(": ") + stderrText;
            emit errorOccurred(tr("PipeWire capture produced no audio data%1").arg(detail));
        }
        return;
    }

    if (exitStatus == QProcess::NormalExit && exitCode == 0 && hasAudio) {
        emit captureFinished(m_outputPath);
        return;
    }

    QFile::remove(m_outputPath);
    const QString detail = stderrText.isEmpty()
        ? tr("pw-record exited unexpectedly")
        : stderrText;
    emit errorOccurred(tr("PipeWire capture failed (exit %1): %2").arg(exitCode).arg(detail));
}

void AudioCapture::handleProcessError(QProcess::ProcessError error) {
    if (m_stopping && error != QProcess::FailedToStart)
        return;

    if (error == QProcess::FailedToStart) {
        m_elapsedTimer.stop();
        m_killTimer.stop();
        QFile::remove(m_outputPath);
        const QString errStr = m_process ? m_process->errorString() : tr("failed to start");
        if (m_process) {
            m_process->deleteLater();
            m_process = nullptr;
        }
        m_errorReported = true;
        if (m_recording) {
            m_recording = false;
            emit recordingChanged();
        }
        emit errorOccurred(tr("Failed to start pw-record: %1").arg(errStr));
    }
}
