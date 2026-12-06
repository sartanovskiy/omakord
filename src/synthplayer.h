#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

class SynthPlayer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(double playhead READ playhead NOTIFY playheadChanged)
    Q_PROPERTY(QString soundFontPath READ soundFontPath NOTIFY soundFontChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY soundFontChanged)

public:
    explicit SynthPlayer(const QString &binaryPath = {},
                         const QString &soundFontOverride = {},
                         const QStringList &searchDirs = {},
                         const QString &configPath = {},
                         QObject *parent = nullptr);
    ~SynthPlayer() override;

    bool playing() const { return m_playing; }
    double playhead() const { return m_playhead; }
    QString soundFontPath() const { return m_soundFontPath; }
    QString resolvedBinary() const;
    bool ready() const { return !resolvedBinary().isEmpty() && !m_soundFontPath.isEmpty(); }
    QString missingReason() const;

    Q_INVOKABLE bool playMidiFile(const QString &midiPath, double durationSeconds = 0.0);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void refreshSoundFont();

    static QStringList defaultSoundFontDirs();
    static QString findSoundFont(const QStringList &searchDirs);
    static QString resolveSoundFont(const QString &overridePath = {},
                                    const QStringList &searchDirs = {},
                                    const QString &configPath = {});
    static QString findFluidSynthBinary(const QString &overridePath = {});

signals:
    void playingChanged();
    void playheadChanged(double seconds);
    void soundFontChanged();
    void playbackFinished();
    void errorOccurred(const QString &message);

private:
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleProcessError(QProcess::ProcessError error);

    QString m_binaryOverride;
    QString m_soundFontOverride;
    QStringList m_searchDirs;
    QString m_configPath;
    QString m_soundFontPath;
    QProcess *m_process = nullptr;
    QTimer m_playheadTimer;
    QTimer m_killTimer;
    QElapsedTimer m_clock;
    double m_playhead = 0.0;
    double m_durationSeconds = 0.0;
    bool m_playing = false;
    bool m_stopping = false;
    bool m_errorReported = false;
};
