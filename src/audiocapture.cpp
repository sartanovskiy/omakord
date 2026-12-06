#include "audiocapture.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtEndian>

#include <limits>

namespace {

QByteArray buildWavHeader(quint32 sampleRate, quint16 channels, quint16 bitsPerSample, quint32 dataSize) {
    QByteArray header;
    header.resize(44);
    char *p = header.data();
    const quint16 blockAlign = static_cast<quint16>(channels * (bitsPerSample / 8));
    const quint32 byteRate = sampleRate * blockAlign;
    const quint32 riffSize = 36u + dataSize;

    memcpy(p + 0, "RIFF", 4);
    qToLittleEndian<quint32>(riffSize, reinterpret_cast<uchar *>(p + 4));
    memcpy(p + 8, "WAVE", 4);
    memcpy(p + 12, "fmt ", 4);
    qToLittleEndian<quint32>(16u, reinterpret_cast<uchar *>(p + 16)); // PCM fmt chunk size
    qToLittleEndian<quint16>(1u, reinterpret_cast<uchar *>(p + 20));  // PCM format = 1
    qToLittleEndian<quint16>(channels, reinterpret_cast<uchar *>(p + 22));
    qToLittleEndian<quint32>(sampleRate, reinterpret_cast<uchar *>(p + 24));
    qToLittleEndian<quint32>(byteRate, reinterpret_cast<uchar *>(p + 28));
    qToLittleEndian<quint16>(blockAlign, reinterpret_cast<uchar *>(p + 32));
    qToLittleEndian<quint16>(bitsPerSample, reinterpret_cast<uchar *>(p + 34));
    memcpy(p + 36, "data", 4);
    qToLittleEndian<quint32>(dataSize, reinterpret_cast<uchar *>(p + 40));
    return header;
}

} // namespace

AudioCapture::AudioCapture(const QString &binaryPath,
                           const QString &outputDir,
                           QObject *parent)
    : QObject(parent),
      m_binaryOverride(binaryPath),
      m_outputDir(outputDir),
      m_analyzer(kSampleRate, this) {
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

    connect(&m_analyzer, &LiveAnalyzer::telemetryUpdated, this, [this] {
        if (!m_recording)
            return;
        emit liveAnalysisUpdated(m_analyzer.level(),
                                 m_analyzer.waveform(),
                                 m_analyzer.chroma(),
                                 m_analyzer.chord(),
                                 m_analyzer.degree(),
                                 m_analyzer.activePitches());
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
    if (m_wavFile.isOpen())
        m_wavFile.close();
}

QString AudioCapture::findRecorderBinary(const QString &overridePath) {
    if (!overridePath.isEmpty()) {
        if (overridePath.contains(QLatin1Char('/'))) {
            const QFileInfo fi(overridePath);
            return (fi.exists() && fi.isExecutable()) ? fi.absoluteFilePath() : QString();
        }
        return QStandardPaths::findExecutable(overridePath);
    }
    return QStandardPaths::findExecutable(QStringLiteral("pw-cat"));
}

QString AudioCapture::resolvedBinary() const {
    return findRecorderBinary(m_binaryOverride);
}

bool AudioCapture::writePlaceholderWavHeader() {
    m_wavFile.setFileName(m_outputPath);
    if (!m_wavFile.open(QIODevice::ReadWrite | QIODevice::Truncate))
        return false;
    const QByteArray header = buildWavHeader(kSampleRate, kChannels, kBitsPerSample, 0);
    if (m_wavFile.write(header) != header.size()) {
        m_wavFile.close();
        QFile::remove(m_outputPath);
        return false;
    }
    m_pcmBytesWritten = 0;
    return true;
}

bool AudioCapture::finalizeWavFile() {
    if (!m_wavFile.isOpen())
        return false;

    if ((m_pcmBytesWritten & 1u) != 0u) {
        const char pad = 0;
        m_wavFile.write(&pad, 1);
        ++m_pcmBytesWritten;
    }

    const quint64 maxData = static_cast<quint64>(std::numeric_limits<quint32>::max() - 36u);
    const quint32 dataSize = static_cast<quint32>(std::min(m_pcmBytesWritten, maxData));
    const quint32 riffSize = 36u + dataSize;

    uchar buf[4];
    if (m_wavFile.seek(4)) {
        qToLittleEndian<quint32>(riffSize, buf);
        m_wavFile.write(reinterpret_cast<const char *>(buf), 4);
    }
    if (m_wavFile.seek(40)) {
        qToLittleEndian<quint32>(dataSize, buf);
        m_wavFile.write(reinterpret_cast<const char *>(buf), 4);
    }
    m_wavFile.flush();
    m_wavFile.close();
    return dataSize > 0;
}

bool AudioCapture::start() {
    if (m_recording)
        return true;

    const QString binary = resolvedBinary();
    if (binary.isEmpty()) {
        emit errorOccurred(tr("pw-cat not found. Install 'pipewire' (pipewire-audio) to capture system audio."));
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

    if (!writePlaceholderWavHeader()) {
        emit errorOccurred(tr("Could not create capture WAV file: %1").arg(m_outputPath));
        return false;
    }

    m_analyzer.reset();
    m_stopping = false;
    m_errorReported = false;
    m_elapsedSeconds = 0.0;

    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &AudioCapture::handleReadyRead);
    connect(m_process, &QProcess::finished, this, &AudioCapture::handleProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &AudioCapture::handleProcessError);

    // PipeWire streams raw s16le mono 22050 Hz PCM from the default output sink monitor to stdout.
    const QStringList args = {
        QStringLiteral("--record"),
        QStringLiteral("--raw"),
        QStringLiteral("-P"), QStringLiteral("stream.capture.sink=true"),
        QStringLiteral("--rate"), QString::number(kSampleRate),
        QStringLiteral("--format"), QStringLiteral("s16"),
        QStringLiteral("--channels"), QString::number(kChannels),
        QStringLiteral("-"),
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
    m_process->terminate();
    m_killTimer.start(2000);
}

void AudioCapture::handleReadyRead() {
    if (!m_process)
        return;
    const QByteArray chunk = m_process->readAllStandardOutput();
    if (chunk.isEmpty())
        return;
    if (m_wavFile.isOpen()) {
        const qint64 written = m_wavFile.write(chunk);
        if (written > 0)
            m_pcmBytesWritten += static_cast<quint64>(written);
    }
    m_analyzer.processPcmBytes(chunk);
}

void AudioCapture::handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_elapsedTimer.stop();
    m_killTimer.stop();

    QString stderrText;
    if (m_process) {
        handleReadyRead();
        stderrText = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        m_process->deleteLater();
        m_process = nullptr;
    }

    const bool hasAudio = finalizeWavFile();

    m_elapsedSeconds = m_clock.elapsed() / 1000.0;
    emit elapsedSecondsChanged();

    const bool wasRecording = m_recording;
    m_recording = false;
    if (wasRecording)
        emit recordingChanged();

    if (m_errorReported)
        return;

    if (m_stopping) {
        // PipeWire's pw-cat exits with status 1 after SIGTERM/SIGINT.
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
        ? tr("pw-cat exited unexpectedly")
        : stderrText;
    emit errorOccurred(tr("PipeWire capture failed (exit %1): %2").arg(exitCode).arg(detail));
}

void AudioCapture::handleProcessError(QProcess::ProcessError error) {
    if (m_stopping && error != QProcess::FailedToStart)
        return;

    if (error == QProcess::FailedToStart) {
        m_elapsedTimer.stop();
        m_killTimer.stop();
        if (m_wavFile.isOpen())
            m_wavFile.close();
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
        emit errorOccurred(tr("Failed to start pw-cat: %1").arg(errStr));
    }
}
