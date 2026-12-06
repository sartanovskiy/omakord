#pragma once

#include "liveanalyzer.h"

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVector>

class AudioCapture : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(double elapsedSeconds READ elapsedSeconds NOTIFY elapsedSecondsChanged)
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    static constexpr int kSampleRate = 22050;
    static constexpr int kChannels = 1;
    static constexpr int kBitsPerSample = 16;

    explicit AudioCapture(const QString &binaryPath = {},
                          const QString &outputDir = {},
                          QObject *parent = nullptr);
    ~AudioCapture() override;

    bool recording() const { return m_recording; }
    double elapsedSeconds() const { return m_elapsedSeconds; }
    bool available() const { return !resolvedBinary().isEmpty(); }
    QString resolvedBinary() const;
    QString lastOutputPath() const { return m_outputPath; }
    LiveAnalyzer *analyzer() { return &m_analyzer; }
    const LiveAnalyzer *analyzer() const { return &m_analyzer; }

    Q_INVOKABLE bool start();
    Q_INVOKABLE void stop();

    static QString findRecorderBinary(const QString &overridePath = {});

signals:
    void recordingChanged();
    void elapsedSecondsChanged();
    void liveAnalysisUpdated(double level,
                             const QVariantList &waveform,
                             const QVariantList &chroma,
                             const QString &chord,
                             const QString &degree,
                             const QVector<int> &pitches);
    void captureFinished(const QString &wavPath);
    void errorOccurred(const QString &message);

private:
    void handleReadyRead();
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleProcessError(QProcess::ProcessError error);
    bool writePlaceholderWavHeader();
    bool finalizeWavFile();

    QString m_binaryOverride;
    QString m_outputDir;
    QString m_outputPath;
    QFile m_wavFile;
    quint64 m_pcmBytesWritten = 0;
    LiveAnalyzer m_analyzer;
    QProcess *m_process = nullptr;
    QTimer m_elapsedTimer;
    QTimer m_killTimer;
    QElapsedTimer m_clock;
    double m_elapsedSeconds = 0.0;
    bool m_recording = false;
    bool m_stopping = false;
    bool m_errorReported = false;
};
