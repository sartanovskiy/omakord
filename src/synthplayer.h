#pragma once

#include "notemodel.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

class SynthPlayer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(double playhead READ playhead NOTIFY playheadChanged)
    Q_PROPERTY(QString soundFontPath READ soundFontPath NOTIFY soundFontChanged)
    Q_PROPERTY(QString engineName READ engineName NOTIFY soundFontChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY soundFontChanged)

public:
    static constexpr int kSynthSampleRate = 44100;

    explicit SynthPlayer(const QString &binaryPath = {},
                         const QString &soundFontOverride = {},
                         const QStringList &searchDirs = {},
                         const QString &configPath = {},
                         QObject *parent = nullptr,
                         const QString &pwPlayOverride = {});
    ~SynthPlayer() override;

    bool playing() const { return m_playing; }
    double playhead() const { return m_playhead; }
    QString soundFontPath() const { return m_soundFontPath; }
    QString resolvedBinary() const;
    QString resolvedPwPlayBinary() const;
    bool fluidSynthReady() const { return !resolvedBinary().isEmpty() && !m_soundFontPath.isEmpty(); }
    bool builtInSynthReady() const { return !resolvedPwPlayBinary().isEmpty(); }
    bool ready() const { return fluidSynthReady() || builtInSynthReady(); }
    QString engineName() const;
    QString missingReason() const;

    void setPwPlayBinary(const QString &overridePath);

    Q_INVOKABLE bool playMidiFile(const QString &midiPath, double durationSeconds = 0.0);
    bool playNotes(const QVector<MidiNote> &notes, double startTimeSeconds = 0.0);
    Q_INVOKABLE bool previewPitch(int pitch, int velocity = 100);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void refreshSoundFont();

    static QStringList defaultSoundFontDirs();
    static QString findSoundFont(const QStringList &searchDirs);
    static QString resolveSoundFont(const QString &overridePath = {},
                                    const QStringList &searchDirs = {},
                                    const QString &configPath = {});
    static QString findFluidSynthBinary(const QString &overridePath = {});
    static QString findPwPlayBinary(const QString &overridePath = {});

    static QByteArray renderNotesToWav(const QVector<MidiNote> &notes,
                                       double startTimeSeconds = 0.0,
                                       int sampleRate = kSynthSampleRate);
    static bool renderNotesToWavFile(const QVector<MidiNote> &notes,
                                     const QString &wavPath,
                                     double startTimeSeconds = 0.0,
                                     int sampleRate = kSynthSampleRate,
                                     QString *errorOut = nullptr);

signals:
    void playingChanged();
    void playheadChanged(double seconds);
    void soundFontChanged();
    void playbackFinished();
    void errorOccurred(const QString &message);

private:
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleProcessError(QProcess::ProcessError error);
    void cleanupTempFile();
    void stopPreview();

    QString m_binaryOverride;
    QString m_pwPlayOverride;
    QString m_soundFontOverride;
    QStringList m_searchDirs;
    QString m_configPath;
    QString m_soundFontPath;
    QString m_activeTempFile;
    QString m_activeEngineLabel;
    QProcess *m_process = nullptr;
    QProcess *m_previewProcess = nullptr;
    QString m_previewTempFile;
    QTimer m_playheadTimer;
    QTimer m_killTimer;
    QElapsedTimer m_clock;
    double m_startOffset = 0.0;
    double m_playhead = 0.0;
    double m_durationSeconds = 0.0;
    bool m_playing = false;
    bool m_stopping = false;
    bool m_errorReported = false;
};
