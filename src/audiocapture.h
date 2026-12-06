#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

class AudioCapture : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(double elapsedSeconds READ elapsedSeconds NOTIFY elapsedSecondsChanged)
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit AudioCapture(const QString &binaryPath = {},
                          const QString &outputDir = {},
                          QObject *parent = nullptr);
    ~AudioCapture() override;

    bool recording() const { return m_recording; }
    double elapsedSeconds() const { return m_elapsedSeconds; }
    bool available() const { return !resolvedBinary().isEmpty(); }
    QString resolvedBinary() const;
    QString lastOutputPath() const { return m_outputPath; }

    Q_INVOKABLE bool start();
    Q_INVOKABLE void stop();

    static QString findRecorderBinary(const QString &overridePath = {});

signals:
    void recordingChanged();
    void elapsedSecondsChanged();
    void captureFinished(const QString &wavPath);
    void errorOccurred(const QString &message);

private:
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleProcessError(QProcess::ProcessError error);

    QString m_binaryOverride;
    QString m_outputDir;
    QString m_outputPath;
    QProcess *m_process = nullptr;
    QTimer m_elapsedTimer;
    QTimer m_killTimer;
    QElapsedTimer m_clock;
    double m_elapsedSeconds = 0.0;
    bool m_recording = false;
    bool m_stopping = false;
    bool m_errorReported = false;
};
