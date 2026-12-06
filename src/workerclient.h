#pragma once

#include "notemodel.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVector>

struct WorkerStatusResult {
    bool ok = false;
    bool ready = false;
    QString dataDir;
    QJsonArray engines;
    QStringList missing;
    QString error;
    QString errorCode;
};

struct WorkerTranscribeResult {
    bool ok = false;
    QString engine;
    double durationSec = 0.0;
    double bpm = 120.0;
    QString midiPath;
    QVector<MidiNote> notes;
    QString error;
    QString errorCode;
};

struct WorkerGenericResult {
    bool ok = false;
    QJsonObject payload;
    QString error;
    QString errorCode;
};

class WorkerClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit WorkerClient(const QString &workerProgram = {},
                          const QStringList &workerPrefixArgs = {},
                          const QString &workingDirectory = {},
                          QObject *parent = nullptr);
    ~WorkerClient() override;

    bool busy() const { return m_busy; }

    WorkerStatusResult checkStatusSync(int timeoutMs = 15000) const;
    WorkerGenericResult runSetupSync(const QString &engine = QStringLiteral("basic-pitch"),
                                     int timeoutMs = 300000) const;
    WorkerTranscribeResult transcribeSync(const QString &audioPath,
                                          const QString &outputMidPath,
                                          const QString &engine = QStringLiteral("basic-pitch"),
                                          int timeoutMs = 300000) const;
    WorkerGenericResult ingestUrlSync(const QString &url,
                                      const QString &outputWavPath,
                                      int timeoutMs = 180000) const;

    void checkStatusAsync();
    void runSetupAsync(const QString &engine = QStringLiteral("basic-pitch"));
    void transcribeAsync(const QString &audioPath,
                         const QString &outputMidPath,
                         const QString &engine = QStringLiteral("basic-pitch"));
    void ingestUrlAsync(const QString &url, const QString &outputWavPath);

    static WorkerStatusResult parseStatusOutput(const QByteArray &stdoutData,
                                                const QByteArray &stderrData,
                                                int exitCode);
    static WorkerTranscribeResult parseTranscribeOutput(const QByteArray &stdoutData,
                                                        const QByteArray &stderrData,
                                                        int exitCode);
    static WorkerGenericResult parseGenericOutput(const QByteArray &stdoutData,
                                                  const QByteArray &stderrData,
                                                  int exitCode);

signals:
    void busyChanged();
    void statusFinished(const WorkerStatusResult &result);
    void setupFinished(const WorkerGenericResult &result);
    void transcribeFinished(const WorkerTranscribeResult &result);
    void ingestFinished(const WorkerGenericResult &result);

private:
    struct CommandSpec {
        bool found = false;
        QString program;
        QStringList prefixArgs;
        QString workingDir;
        QString error;
    };

    CommandSpec resolveCommand(bool allowUvBootstrap = false) const;
    bool runSyncProcess(const QStringList &subArgs, int timeoutMs,
                        QByteArray &stdoutOut, QByteArray &stderrOut,
                        int &exitCodeOut, QString &startErrorOut,
                        bool allowUvBootstrap = false) const;
    void startAsync(const QStringList &subArgs,
                    std::function<void(const QByteArray &, const QByteArray &, int, const QString &)> onDone,
                    bool allowUvBootstrap = false);
    void setBusy(bool busy);

    QString m_injectedProgram;
    QStringList m_injectedPrefixArgs;
    QString m_injectedWorkDir;
    bool m_busy = false;
    QProcess *m_activeProcess = nullptr;
};
