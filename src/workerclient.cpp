#include "workerclient.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>

namespace {

bool parseJsonPayload(const QByteArray &stdoutData, QJsonObject &objOut) {
    const QByteArray trimmed = stdoutData.trimmed();
    if (trimmed.isEmpty())
        return false;
    // Allow trailing or leading log lines by falling back to the last JSON line.
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        objOut = doc.object();
        return true;
    }
    const QList<QByteArray> lines = trimmed.split('\n');
    for (int i = lines.size() - 1; i >= 0; --i) {
        doc = QJsonDocument::fromJson(lines.at(i).trimmed(), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            objOut = doc.object();
            return true;
        }
    }
    return false;
}

QString extractFallbackError(const QByteArray &stderrData, int exitCode) {
    const QString errText = QString::fromUtf8(stderrData).trimmed();
    if (!errText.isEmpty())
        return errText;
    return QObject::tr("Worker exited with code %1 without JSON output.").arg(exitCode);
}

QString findWorkerProjectDir() {
    QStringList candidates{
        QDir::currentPath() + QStringLiteral("/worker"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../worker"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/worker"),
        QStringLiteral("/usr/share/omakord/worker"),
    };
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(dir + QStringLiteral("/pyproject.toml")))
            return QFileInfo(dir).canonicalFilePath();
    }
    return {};
}

} // namespace

WorkerClient::WorkerClient(const QString &workerProgram,
                           const QStringList &workerPrefixArgs,
                           const QString &workingDirectory,
                           QObject *parent)
    : QObject(parent),
      m_injectedProgram(workerProgram),
      m_injectedPrefixArgs(workerPrefixArgs),
      m_injectedWorkDir(workingDirectory) {}

WorkerClient::~WorkerClient() {
    if (m_activeProcess && m_activeProcess->state() != QProcess::NotRunning) {
        m_activeProcess->kill();
        m_activeProcess->waitForFinished(1000);
    }
}

void WorkerClient::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

WorkerClient::CommandSpec WorkerClient::resolveCommand(bool allowUvBootstrap) const {
    if (!m_injectedProgram.isEmpty()) {
        const QFileInfo info(m_injectedProgram);
        const QString resolved = info.isAbsolute()
            ? (info.exists() && info.isExecutable() ? m_injectedProgram : QString())
            : QStandardPaths::findExecutable(m_injectedProgram);
        if (resolved.isEmpty()) {
            return {false, {}, {}, {},
                    tr("Configured worker executable not found: %1").arg(m_injectedProgram)};
        }
        return {true, resolved, m_injectedPrefixArgs, m_injectedWorkDir, {}};
    }

    const QString envBin = qEnvironmentVariable("OMAKORD_WORKER_BIN");
    if (!envBin.isEmpty() && QFileInfo(envBin).isExecutable()) {
        return {true, envBin, {}, {}, {}};
    }

    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("omakord-worker"));
    if (!onPath.isEmpty()) {
        return {true, onPath, {}, {}, {}};
    }

    const QString homeVenv = QDir::homePath() + QStringLiteral("/.local/share/omakord/venv/bin/omakord-worker");
    if (QFileInfo(homeVenv).isExecutable()) {
        return {true, homeVenv, {}, {}, {}};
    }

    const QString workerDir = findWorkerProjectDir();
    if (!workerDir.isEmpty()) {
        const QString localVenv = workerDir + QStringLiteral("/.venv/bin/omakord-worker");
        if (QFileInfo(localVenv).isExecutable()) {
            return {true, localVenv, {}, workerDir, {}};
        }
        const QString uvBin = QStandardPaths::findExecutable(QStringLiteral("uv"));
        if (!uvBin.isEmpty() && allowUvBootstrap) {
            return {true, uvBin,
                    {QStringLiteral("run"), QStringLiteral("--project"), workerDir, QStringLiteral("omakord-worker")},
                    workerDir, {}};
        }
    }

    return {false, {}, {}, {},
            tr("AI worker 'omakord-worker' is not installed yet. Run 'cd worker && uv sync' and 'omakord setup'.")};
}

bool WorkerClient::runSyncProcess(const QStringList &subArgs, int timeoutMs,
                                  QByteArray &stdoutOut, QByteArray &stderrOut,
                                  int &exitCodeOut, QString &startErrorOut,
                                  bool allowUvBootstrap) const {
    const CommandSpec spec = resolveCommand(allowUvBootstrap);
    if (!spec.found) {
        startErrorOut = spec.error;
        exitCodeOut = 127;
        return false;
    }

    QProcess proc;
    if (!spec.workingDir.isEmpty())
        proc.setWorkingDirectory(spec.workingDir);
    proc.start(spec.program, spec.prefixArgs + subArgs);
    if (!proc.waitForStarted(5000)) {
        startErrorOut = tr("Failed to start worker '%1': %2").arg(spec.program, proc.errorString());
        exitCodeOut = 127;
        return false;
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(1000);
        startErrorOut = tr("Worker timed out after %1 ms.").arg(timeoutMs);
        exitCodeOut = 124;
        return false;
    }

    stdoutOut = proc.readAllStandardOutput();
    stderrOut = proc.readAllStandardError();
    exitCodeOut = proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : 1;
    return true;
}

WorkerStatusResult WorkerClient::parseStatusOutput(const QByteArray &stdoutData,
                                                   const QByteArray &stderrData,
                                                   int exitCode) {
    WorkerStatusResult res;
    QJsonObject obj;
    if (!parseJsonPayload(stdoutData, obj)) {
        res.ok = false;
        res.errorCode = QStringLiteral("INVALID_WORKER_OUTPUT");
        res.error = extractFallbackError(stderrData, exitCode);
        return res;
    }

    res.ok = obj.value(QStringLiteral("ok")).toBool(false) && exitCode == 0;
    if (!res.ok) {
        res.error = obj.value(QStringLiteral("error")).toString(extractFallbackError(stderrData, exitCode));
        res.errorCode = obj.value(QStringLiteral("code")).toString(QStringLiteral("WORKER_ERROR"));
        return res;
    }

    res.ready = obj.value(QStringLiteral("ready")).toBool(false);
    res.dataDir = obj.value(QStringLiteral("data_dir")).toString();
    res.engines = obj.value(QStringLiteral("engines")).toArray();
    for (const auto &item : obj.value(QStringLiteral("missing")).toArray())
        res.missing.append(item.toString());
    return res;
}

WorkerTranscribeResult WorkerClient::parseTranscribeOutput(const QByteArray &stdoutData,
                                                           const QByteArray &stderrData,
                                                           int exitCode) {
    WorkerTranscribeResult res;
    QJsonObject obj;
    if (!parseJsonPayload(stdoutData, obj)) {
        res.ok = false;
        res.errorCode = QStringLiteral("INVALID_WORKER_OUTPUT");
        res.error = extractFallbackError(stderrData, exitCode);
        return res;
    }

    res.ok = obj.value(QStringLiteral("ok")).toBool(false) && exitCode == 0;
    if (!res.ok) {
        res.error = obj.value(QStringLiteral("error")).toString(extractFallbackError(stderrData, exitCode));
        res.errorCode = obj.value(QStringLiteral("code")).toString(QStringLiteral("WORKER_ERROR"));
        return res;
    }

    res.engine = obj.value(QStringLiteral("engine")).toString();
    res.durationSec = obj.value(QStringLiteral("duration_sec")).toDouble(0.0);
    res.bpm = obj.value(QStringLiteral("bpm")).toDouble(120.0);
    res.midiPath = obj.value(QStringLiteral("midi_path")).toString();
    const QJsonArray notesArr = obj.value(QStringLiteral("notes")).toArray();
    res.notes.reserve(notesArr.size());
    for (const auto &v : notesArr) {
        const QJsonObject nObj = v.toObject();
        MidiNote n;
        n.pitch = nObj.value(QStringLiteral("pitch")).toInt(60);
        n.start = nObj.value(QStringLiteral("start")).toDouble(0.0);
        n.end = nObj.value(QStringLiteral("end")).toDouble(n.start + 0.1);
        n.velocity = nObj.value(QStringLiteral("velocity")).toInt(100);
        n.channel = nObj.value(QStringLiteral("channel")).toInt(0);
        res.notes.append(n);
    }
    return res;
}

WorkerGenericResult WorkerClient::parseGenericOutput(const QByteArray &stdoutData,
                                                     const QByteArray &stderrData,
                                                     int exitCode) {
    WorkerGenericResult res;
    QJsonObject obj;
    if (!parseJsonPayload(stdoutData, obj)) {
        res.ok = false;
        res.errorCode = QStringLiteral("INVALID_WORKER_OUTPUT");
        res.error = extractFallbackError(stderrData, exitCode);
        return res;
    }

    res.payload = obj;
    res.ok = obj.value(QStringLiteral("ok")).toBool(false) && exitCode == 0;
    if (!res.ok) {
        res.error = obj.value(QStringLiteral("error")).toString(extractFallbackError(stderrData, exitCode));
        res.errorCode = obj.value(QStringLiteral("code")).toString(QStringLiteral("WORKER_ERROR"));
    }
    return res;
}

WorkerStatusResult WorkerClient::checkStatusSync(int timeoutMs) const {
    QByteArray out, err;
    int code = 0;
    QString startErr;
    if (!runSyncProcess({QStringLiteral("status"), QStringLiteral("--json")},
                        timeoutMs, out, err, code, startErr)) {
        WorkerStatusResult res;
        res.ok = false;
        res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
        res.error = startErr;
        return res;
    }
    return parseStatusOutput(out, err, code);
}

WorkerGenericResult WorkerClient::runSetupSync(const QString &engine, int timeoutMs) const {
    QByteArray out, err;
    int code = 0;
    QString startErr;
    if (!runSyncProcess({QStringLiteral("setup"), QStringLiteral("--engine"), engine, QStringLiteral("--json")},
                        timeoutMs, out, err, code, startErr, /*allowUvBootstrap=*/true)) {
        WorkerGenericResult res;
        res.ok = false;
        res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
        res.error = startErr;
        return res;
    }
    return parseGenericOutput(out, err, code);
}

WorkerTranscribeResult WorkerClient::transcribeSync(const QString &audioPath,
                                                    const QString &outputMidPath,
                                                    const QString &engine,
                                                    int timeoutMs) const {
    QByteArray out, err;
    int code = 0;
    QString startErr;
    if (!runSyncProcess({QStringLiteral("transcribe"),
                         QStringLiteral("--input"), audioPath,
                         QStringLiteral("--engine"), engine,
                         QStringLiteral("--output-mid"), outputMidPath,
                         QStringLiteral("--json")},
                        timeoutMs, out, err, code, startErr)) {
        WorkerTranscribeResult res;
        res.ok = false;
        res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
        res.error = startErr;
        return res;
    }
    return parseTranscribeOutput(out, err, code);
}

WorkerGenericResult WorkerClient::ingestUrlSync(const QString &url,
                                                const QString &outputWavPath,
                                                int timeoutMs) const {
    QByteArray out, err;
    int code = 0;
    QString startErr;
    if (!runSyncProcess({QStringLiteral("ingest-url"),
                         QStringLiteral("--url"), url,
                         QStringLiteral("--output-wav"), outputWavPath,
                         QStringLiteral("--json")},
                        timeoutMs, out, err, code, startErr)) {
        WorkerGenericResult res;
        res.ok = false;
        res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
        res.error = startErr;
        return res;
    }
    return parseGenericOutput(out, err, code);
}

void WorkerClient::startAsync(
    const QStringList &subArgs,
    std::function<void(const QByteArray &, const QByteArray &, int, const QString &)> onDone,
    bool allowUvBootstrap) {
    if (m_activeProcess) {
        onDone({}, {}, 1, tr("Another worker task is already running."));
        return;
    }
    const CommandSpec spec = resolveCommand(allowUvBootstrap);
    if (!spec.found) {
        onDone({}, {}, 127, spec.error);
        return;
    }

    auto *proc = new QProcess(this);
    m_activeProcess = proc;
    setBusy(true);
    if (!spec.workingDir.isEmpty())
        proc->setWorkingDirectory(spec.workingDir);

    auto finish = [this, proc, onDone](const QByteArray &out, const QByteArray &err, int code, const QString &startErr) {
        if (m_activeProcess == proc)
            m_activeProcess = nullptr;
        setBusy(false);
        proc->deleteLater();
        onDone(out, err, code, startErr);
    };

    connect(proc, &QProcess::errorOccurred, this, [this, proc, spec, finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish({}, {}, 127, tr("Failed to start worker '%1': %2").arg(spec.program, proc->errorString()));
        }
    });
    connect(proc, &QProcess::finished, this, [proc, finish](int code, QProcess::ExitStatus status) {
        finish(proc->readAllStandardOutput(),
               proc->readAllStandardError(),
               status == QProcess::NormalExit ? code : 1,
               {});
    });

    proc->start(spec.program, spec.prefixArgs + subArgs);
}

void WorkerClient::checkStatusAsync() {
    startAsync({QStringLiteral("status"), QStringLiteral("--json")},
               [this](const QByteArray &out, const QByteArray &err, int code, const QString &startErr) {
                   if (!startErr.isEmpty()) {
                       WorkerStatusResult res;
                       res.ok = false;
                       res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
                       res.error = startErr;
                       emit statusFinished(res);
                       return;
                   }
                   emit statusFinished(parseStatusOutput(out, err, code));
               });
}

void WorkerClient::runSetupAsync(const QString &engine) {
    startAsync({QStringLiteral("setup"), QStringLiteral("--engine"), engine, QStringLiteral("--json")},
               [this](const QByteArray &out, const QByteArray &err, int code, const QString &startErr) {
                   if (!startErr.isEmpty()) {
                       WorkerGenericResult res;
                       res.ok = false;
                       res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
                       res.error = startErr;
                       emit setupFinished(res);
                       return;
                   }
                   emit setupFinished(parseGenericOutput(out, err, code));
               },
               /*allowUvBootstrap=*/true);
}

void WorkerClient::transcribeAsync(const QString &audioPath, const QString &outputMidPath, const QString &engine) {
    startAsync({QStringLiteral("transcribe"),
                QStringLiteral("--input"), audioPath,
                QStringLiteral("--engine"), engine,
                QStringLiteral("--output-mid"), outputMidPath,
                QStringLiteral("--json")},
               [this](const QByteArray &out, const QByteArray &err, int code, const QString &startErr) {
                   if (!startErr.isEmpty()) {
                       WorkerTranscribeResult res;
                       res.ok = false;
                       res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
                       res.error = startErr;
                       emit transcribeFinished(res);
                       return;
                   }
                   emit transcribeFinished(parseTranscribeOutput(out, err, code));
               });
}

void WorkerClient::ingestUrlAsync(const QString &url, const QString &outputWavPath) {
    startAsync({QStringLiteral("ingest-url"),
                QStringLiteral("--url"), url,
                QStringLiteral("--output-wav"), outputWavPath,
                QStringLiteral("--json")},
               [this](const QByteArray &out, const QByteArray &err, int code, const QString &startErr) {
                   if (!startErr.isEmpty()) {
                       WorkerGenericResult res;
                       res.ok = false;
                       res.errorCode = QStringLiteral("WORKER_NOT_FOUND");
                       res.error = startErr;
                       emit ingestFinished(res);
                       return;
                   }
                   emit ingestFinished(parseGenericOutput(out, err, code));
               });
}
