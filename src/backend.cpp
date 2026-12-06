#include "backend.h"

#include "liveanalyzer.h"
#include "portalfilepicker.h"
#include "theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace {

QString computeDegree(const QString &chordLabel, const QString &keySignature = QStringLiteral("C maj")) {
    return LiveAnalyzer::computeDegree(chordLabel, keySignature);
}

QVariantList zeroVariantList(int count) {
    QVariantList list;
    list.reserve(count);
    for (int i = 0; i < count; ++i)
        list.append(0.0);
    return list;
}

QString pitchesToNames(const QVector<int> &pitches) {
    if (pitches.isEmpty())
        return {};
    QStringList names;
    names.reserve(pitches.size());
    for (int p : pitches)
        names.append(NoteModel::pitchToName(p));
    return names.join(QLatin1Char(' '));
}

QString jsonString(const QJsonObject &obj) {
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)) + QLatin1Char('\n');
}

CliResult cliError(const QString &code, const QString &message, bool asJson, int exitCode = 1) {
    CliResult res;
    res.exitCode = exitCode;
    res.stderrText = QStringLiteral("Error [%1]: %2\n").arg(code, message);
    if (asJson) {
        QJsonObject obj;
        obj.insert(QStringLiteral("ok"), false);
        obj.insert(QStringLiteral("code"), code);
        obj.insert(QStringLiteral("error"), message);
        res.stdoutText = jsonString(obj);
    }
    return res;
}

QString helpText() {
    return QStringLiteral(
        "Omakord 0.1.0 — Open-source Linux/Omarchy desktop music workbench\n\n"
        "Usage:\n"
        "  omakord [open <file>]                       Launch GUI (optionally opening MIDI/audio)\n"
        "  omakord status [--json]                     Show worker, model, and DAW target readiness\n"
        "  omakord setup [--engine <id>] [--json]      Install/verify AI worker model weights\n"
        "  omakord transcribe <audio> [--output <mid>] [--engine <id>] [--json]\n"
        "                                              Transcribe audio file to MIDI\n"
        "  omakord chords <input.mid> [--at <sec>] [--json]\n"
        "                                              Analyze chord at timestamp in a MIDI file\n"
        "  omakord export <input.mid> [--output <path>] [--target <id>] [--open] [--json]\n"
        "                                              Normalize/export MIDI and optionally open in DAW\n"
        "  omakord --help | --version\n");
}

} // namespace

CliResult runCli(const QStringList &args, WorkerClient *injectedWorker, ExportManager *injectedExporter) {
    const bool asJson = args.contains(QStringLiteral("--json"));
    if (args.isEmpty() || args.first() == QLatin1String("--help")
        || args.first() == QLatin1String("-h") || args.first() == QLatin1String("help")) {
        return {0, helpText(), {}};
    }
    if (args.first() == QLatin1String("--version") || args.first() == QLatin1String("-v")) {
        if (asJson) {
            QJsonObject obj;
            obj.insert(QStringLiteral("ok"), true);
            obj.insert(QStringLiteral("app"), QStringLiteral("omakord"));
            obj.insert(QStringLiteral("version"), QStringLiteral("0.1.0"));
            return {0, jsonString(obj), {}};
        }
        return {0, QStringLiteral("omakord 0.1.0\n"), {}};
    }

    WorkerClient defaultWorker;
    ExportManager defaultExporter;
    WorkerClient *worker = injectedWorker ? injectedWorker : &defaultWorker;
    ExportManager *exporter = injectedExporter ? injectedExporter : &defaultExporter;

    const QString cmd = args.first();

    if (cmd == QLatin1String("status")) {
        const WorkerStatusResult ws = worker->checkStatusSync();
        QStringList missing = ws.missing;
        if (!ws.ok && !ws.errorCode.isEmpty())
            missing.prepend(QStringLiteral("omakord-worker"));

        QJsonArray targetsArr;
        for (const auto &t : exporter->detectedTargets()) {
            QJsonObject tObj;
            tObj.insert(QStringLiteral("id"), t.id);
            tObj.insert(QStringLiteral("name"), t.name);
            tObj.insert(QStringLiteral("command"), t.command);
            targetsArr.append(tObj);
        }

        const QString themePath = QDir::homePath() + QStringLiteral("/.local/state/omarchy/current/theme/colors.toml");
        QJsonObject workerObj;
        workerObj.insert(QStringLiteral("ok"), ws.ok);
        workerObj.insert(QStringLiteral("ready"), ws.ready);
        workerObj.insert(QStringLiteral("data_dir"), ws.dataDir);
        workerObj.insert(QStringLiteral("engines"), ws.engines);
        if (!ws.ok) {
            workerObj.insert(QStringLiteral("error"), ws.error);
            workerObj.insert(QStringLiteral("code"), ws.errorCode);
        }

        const QString pwBinary = AudioCapture::findRecorderBinary();
        const bool captureReady = !pwBinary.isEmpty();
        QJsonObject captureObj;
        captureObj.insert(QStringLiteral("ready"), captureReady);
        captureObj.insert(QStringLiteral("binary"), pwBinary);
        if (!captureReady) {
            captureObj.insert(QStringLiteral("error"),
                              QStringLiteral("pw-cat not found. Install 'pipewire' (pipewire-audio) to capture system audio."));
        }

        MidiEngine midiProbe(true);
        QJsonObject midiObj;
        midiObj.insert(QStringLiteral("ready"), midiProbe.available());
        midiObj.insert(QStringLiteral("client"), midiProbe.clientName());
        midiObj.insert(QStringLiteral("client_id"), midiProbe.clientId());
        midiObj.insert(QStringLiteral("in_port"), midiProbe.inPortId());
        midiObj.insert(QStringLiteral("out_port"), midiProbe.outPortId());
        midiObj.insert(QStringLiteral("status"), midiProbe.statusMessage());

        const QString fluidBinary = SynthPlayer::findFluidSynthBinary();
        const QString sfPath = SynthPlayer::resolveSoundFont();
        const bool sfReady = !fluidBinary.isEmpty() && !sfPath.isEmpty();
        const QString pwPlayBinary = SynthPlayer::findPwPlayBinary();
        const bool pwPlayReady = !pwPlayBinary.isEmpty();
        const bool playbackReady = sfReady || pwPlayReady;
        const QString synthEngineName = sfReady
            ? QStringLiteral("FluidSynth")
            : (pwPlayReady ? QStringLiteral("Built-in Synth") : QStringLiteral("Unavailable"));

        QJsonObject sfObj;
        sfObj.insert(QStringLiteral("ready"), sfReady);
        sfObj.insert(QStringLiteral("playback_ready"), playbackReady);
        sfObj.insert(QStringLiteral("engine"), synthEngineName);
        sfObj.insert(QStringLiteral("pw_play_ready"), pwPlayReady);
        sfObj.insert(QStringLiteral("pw_play_binary"), pwPlayBinary);
        sfObj.insert(QStringLiteral("fluidsynth_ready"), !fluidBinary.isEmpty());
        sfObj.insert(QStringLiteral("fluidsynth_binary"), fluidBinary);
        sfObj.insert(QStringLiteral("path"), sfPath);
        if (!playbackReady) {
            sfObj.insert(QStringLiteral("error"),
                         QStringLiteral("No playback engine found. Install 'pipewire' (pw-play) or 'fluidsynth' with a SoundFont."));
        }

        QJsonObject obj;
        obj.insert(QStringLiteral("ok"), true);
        obj.insert(QStringLiteral("app"), QStringLiteral("omakord"));
        obj.insert(QStringLiteral("version"), QStringLiteral("0.1.0"));
        obj.insert(QStringLiteral("ready"), ws.ok && ws.ready);
        obj.insert(QStringLiteral("playback_ready"), playbackReady);
        obj.insert(QStringLiteral("synth_engine"), synthEngineName);
        obj.insert(QStringLiteral("worker"), workerObj);
        obj.insert(QStringLiteral("audio_capture"), captureObj);
        obj.insert(QStringLiteral("midi_engine"), midiObj);
        obj.insert(QStringLiteral("soundfont"), sfObj);
        obj.insert(QStringLiteral("missing"), QJsonArray::fromStringList(missing));
        obj.insert(QStringLiteral("targets"), targetsArr);
        obj.insert(QStringLiteral("default_target"), exporter->defaultTargetId());
        obj.insert(QStringLiteral("theme_accent"), Theme::readAccent(themePath));
        obj.insert(QStringLiteral("theme_background"), Theme::readBackground(themePath));

        if (asJson)
            return {0, jsonString(obj), {}};

        QString text = QStringLiteral("Omakord 0.1.0\nReady: %1\nDefault target: %2\n")
                           .arg((ws.ok && ws.ready) ? QStringLiteral("yes") : QStringLiteral("no"),
                                exporter->defaultTargetId().isEmpty() ? QStringLiteral("none") : exporter->defaultTargetId());
        text += QStringLiteral("Audio capture: %1\n").arg(captureReady ? pwBinary : QStringLiteral("missing (pw-cat)"));
        text += QStringLiteral("MIDI engine: %1\n").arg(midiProbe.statusMessage());
        text += QStringLiteral("Playback: %1 (%2)\n").arg(synthEngineName, playbackReady ? QStringLiteral("ready") : QStringLiteral("unavailable"));
        if (!sfPath.isEmpty())
            text += QStringLiteral("SoundFont: %1\n").arg(sfPath);
        if (!missing.isEmpty())
            text += QStringLiteral("Missing: %1\n").arg(missing.join(QStringLiteral(", ")));
        if (!ws.ok && !ws.error.isEmpty())
            text += QStringLiteral("Worker: %1\n").arg(ws.error);
        return {0, text, {}};
    }

    if (cmd == QLatin1String("setup")) {
        QString engine = QStringLiteral("basic-pitch");
        for (int i = 1; i < args.size(); ++i) {
            if (args[i] == QLatin1String("--engine") && i + 1 < args.size())
                engine = args[++i];
        }
        const WorkerGenericResult res = worker->runSetupSync(engine);
        if (!res.ok)
            return cliError(res.errorCode, res.error, asJson, 1);
        if (asJson)
            return {0, jsonString(res.payload), {}};
        return {0, QStringLiteral("Engine '%1' setup complete.\n").arg(engine), {}};
    }

    if (cmd == QLatin1String("transcribe")) {
        QString inputPath;
        QString outputMid;
        QString engine = QStringLiteral("basic-pitch");
        for (int i = 1; i < args.size(); ++i) {
            if ((args[i] == QLatin1String("--input") || args[i] == QLatin1String("-i")) && i + 1 < args.size()) {
                inputPath = args[++i];
            } else if ((args[i] == QLatin1String("--output") || args[i] == QLatin1String("--output-mid")
                        || args[i] == QLatin1String("-o")) && i + 1 < args.size()) {
                outputMid = args[++i];
            } else if (args[i] == QLatin1String("--engine") && i + 1 < args.size()) {
                engine = args[++i];
            } else if (!args[i].startsWith('-') && inputPath.isEmpty()) {
                inputPath = args[i];
            }
        }
        if (inputPath.isEmpty())
            return cliError(QStringLiteral("INVALID_ARGUMENTS"),
                            QStringLiteral("Missing input audio path for 'transcribe'."), asJson, 2);
        if (outputMid.isEmpty()) {
            const QFileInfo fi(inputPath);
            outputMid = QDir(fi.absolutePath()).filePath(fi.completeBaseName() + QStringLiteral(".mid"));
        }

        const WorkerTranscribeResult res = worker->transcribeSync(inputPath, outputMid, engine);
        if (!res.ok)
            return cliError(res.errorCode, res.error, asJson, 1);

        QJsonArray notesArr;
        for (const auto &n : res.notes) {
            QJsonObject nObj;
            nObj.insert(QStringLiteral("pitch"), n.pitch);
            nObj.insert(QStringLiteral("start"), n.start);
            nObj.insert(QStringLiteral("end"), n.end);
            nObj.insert(QStringLiteral("velocity"), n.velocity);
            nObj.insert(QStringLiteral("channel"), n.channel);
            notesArr.append(nObj);
        }
        QJsonObject obj;
        obj.insert(QStringLiteral("ok"), true);
        obj.insert(QStringLiteral("engine"), res.engine);
        obj.insert(QStringLiteral("duration_sec"), res.durationSec);
        obj.insert(QStringLiteral("bpm"), res.bpm);
        obj.insert(QStringLiteral("midi_path"), res.midiPath);
        obj.insert(QStringLiteral("notes"), notesArr);

        if (asJson)
            return {0, jsonString(obj), {}};
        return {0, QStringLiteral("Transcribed %1 notes to %2\n").arg(res.notes.size()).arg(res.midiPath), {}};
    }

    if (cmd == QLatin1String("export")) {
        QString inputMid;
        QString outputPath;
        QString targetId;
        bool openAfter = false;
        for (int i = 1; i < args.size(); ++i) {
            if ((args[i] == QLatin1String("--input") || args[i] == QLatin1String("-i")) && i + 1 < args.size()) {
                inputMid = args[++i];
            } else if ((args[i] == QLatin1String("--output") || args[i] == QLatin1String("-o")) && i + 1 < args.size()) {
                outputPath = args[++i];
            } else if (args[i] == QLatin1String("--target") && i + 1 < args.size()) {
                targetId = args[++i];
            } else if (args[i] == QLatin1String("--open")) {
                openAfter = true;
            } else if (!args[i].startsWith('-') && inputMid.isEmpty()) {
                inputMid = args[i];
            }
        }
        if (inputMid.isEmpty())
            return cliError(QStringLiteral("INVALID_ARGUMENTS"),
                            QStringLiteral("Missing input MIDI path for 'export'."), asJson, 2);

        NoteModel model;
        QString err;
        if (!model.loadMidiFile(inputMid, &err))
            return cliError(QStringLiteral("MIDI_READ_ERROR"), err, asJson, 1);

        const QString finalOut = outputPath.isEmpty() ? inputMid : outputPath;
        if (!outputPath.isEmpty() && !model.saveMidiAtomic(finalOut, &err))
            return cliError(QStringLiteral("MIDI_WRITE_ERROR"), err, asJson, 1);

        if (openAfter && !exporter->launchInTarget(finalOut, targetId, &err))
            return cliError(QStringLiteral("LAUNCH_ERROR"), err, asJson, 1);

        QJsonObject obj;
        obj.insert(QStringLiteral("ok"), true);
        obj.insert(QStringLiteral("output"), finalOut);
        obj.insert(QStringLiteral("notes_count"), model.count());
        obj.insert(QStringLiteral("bpm"), model.bpm());
        obj.insert(QStringLiteral("opened"), openAfter);
        if (asJson)
            return {0, jsonString(obj), {}};
        return {0, QStringLiteral("Exported %1 notes to %2\n").arg(model.count()).arg(finalOut), {}};
    }

    if (cmd == QLatin1String("chords")) {
        QString inputMid;
        double atSec = -1.0;
        for (int i = 1; i < args.size(); ++i) {
            if (args[i] == QLatin1String("--at") && i + 1 < args.size()) {
                bool ok = false;
                atSec = args[++i].toDouble(&ok);
                if (!ok || atSec < 0.0)
                    return cliError(QStringLiteral("INVALID_ARGUMENTS"),
                                    QStringLiteral("Invalid --at timestamp."), asJson, 2);
            } else if (!args[i].startsWith(QLatin1String("--")) && inputMid.isEmpty()) {
                inputMid = args[i];
            }
        }
        if (inputMid.isEmpty())
            return cliError(QStringLiteral("INVALID_ARGUMENTS"),
                            QStringLiteral("Missing MIDI file path."), asJson, 2);

        NoteModel model;
        QString err;
        if (!model.loadMidiFile(inputMid, &err))
            return cliError(QStringLiteral("MIDI_READ_ERROR"), err, asJson, 1);

        if (atSec < 0.0) {
            const auto &notes = model.notes();
            atSec = notes.isEmpty() ? 0.0 : notes.first().start;
        }
        QVector<int> activePitches;
        for (const auto &n : model.notes()) {
            if (n.start <= atSec && n.end >= atSec)
                activePitches.append(n.pitch);
        }
        const QString chord = NoteModel::detectChordFromPitches(activePitches);
        const QString degree = computeDegree(chord);

        QJsonObject obj;
        obj.insert(QStringLiteral("ok"), true);
        obj.insert(QStringLiteral("input"), inputMid);
        obj.insert(QStringLiteral("at_sec"), atSec);
        obj.insert(QStringLiteral("chord"), chord);
        obj.insert(QStringLiteral("degree"), degree);
        obj.insert(QStringLiteral("notes_count"), model.count());
        obj.insert(QStringLiteral("bpm"), model.bpm());
        if (asJson)
            return {0, jsonString(obj), {}};
        return {0, QStringLiteral("%1 (%2) @ %3s\n").arg(chord, degree).arg(atSec, 0, 'f', 2), {}};
    }

    return cliError(QStringLiteral("INVALID_ARGUMENTS"),
                    QStringLiteral("Unknown command '%1'. Run 'omakord --help'.").arg(cmd),
                    asJson, 2);
}

Backend::Backend(WorkerClient *worker,
                 ExportManager *exporter,
                 FilePicker *filePicker,
                 AudioCapture *audioCapture,
                 MidiEngine *midiEngine,
                 SynthPlayer *synthPlayer,
                 QObject *parent)
    : QObject(parent),
      m_worker(worker ? worker : new WorkerClient({}, {}, {}, this)),
      m_exporter(exporter ? exporter : new ExportManager({}, {}, this)),
      m_filePicker(filePicker ? filePicker : new PortalFilePicker(this)),
      m_audioCapture(audioCapture ? audioCapture : new AudioCapture({}, {}, this)),
      m_midiEngine(midiEngine ? midiEngine : new MidiEngine(true, this)),
      m_synthPlayer(synthPlayer ? synthPlayer : new SynthPlayer({}, {}, {}, {}, this)),
      m_reducedMotion(!qEnvironmentVariableIsEmpty("OMAKORD_REDUCED_MOTION")) {
    if (!m_worker->parent())
        m_worker->setParent(this);
    if (!m_exporter->parent())
        m_exporter->setParent(this);
    if (!m_filePicker->parent())
        m_filePicker->setParent(this);
    if (!m_audioCapture->parent())
        m_audioCapture->setParent(this);
    if (!m_midiEngine->parent())
        m_midiEngine->setParent(this);
    if (!m_synthPlayer->parent())
        m_synthPlayer->setParent(this);

    m_statusText = tr("Ready");
    m_liveWaveform = zeroVariantList(LiveAnalyzer::kWaveformBars);
    m_liveChroma = zeroVariantList(12);

    connect(&m_noteModel, &NoteModel::changed, this, &Backend::updateChordTelemetry);
    connect(&m_noteModel, &NoteModel::bpmChanged, this, &Backend::bpmChanged);
    connect(&m_noteModel, &NoteModel::dirtyChanged, this, &Backend::dirtyChanged);
    connect(m_exporter, &ExportManager::changed, this, &Backend::exportTargetsChanged);
    connect(m_worker, &WorkerClient::busyChanged, this, &Backend::busyChanged);

    connect(m_worker, &WorkerClient::statusFinished, this, [this](const WorkerStatusResult &res) {
        m_workerReady = res.ok && res.ready;
        m_missingDependencies = res.missing;
        if (!res.ok) {
            if (!m_missingDependencies.contains(QStringLiteral("omakord-worker")))
                m_missingDependencies.prepend(QStringLiteral("omakord-worker"));
            setErrorMessage(res.error);
            setStatusText(tr("Worker unavailable"));
        } else if (!res.ready) {
            setStatusText(tr("Worker setup required (%1)").arg(m_missingDependencies.join(QStringLiteral(", "))));
        } else {
            setStatusText(tr("AI worker ready"));
        }
        emit workerStatusChanged();
    });

    connect(m_worker, &WorkerClient::setupFinished, this, [this](const WorkerGenericResult &res) {
        if (!res.ok) {
            setErrorMessage(res.error);
            setStatusText(tr("Setup failed"));
            return;
        }
        clearError();
        setStatusText(tr("Model setup complete"));
        triggerPulse(QStringLiteral("setup"));
        checkWorkerStatus();
    });

    connect(m_worker, &WorkerClient::transcribeFinished, this, [this](const WorkerTranscribeResult &res) {
        if (!m_pendingCaptureWav.isEmpty()) {
            QFile::remove(m_pendingCaptureWav);
            m_pendingCaptureWav.clear();
        }
        if (!res.ok) {
            setErrorMessage(res.error);
            setStatusText(tr("Transcription failed"));
            return;
        }
        clearError();
        m_noteModel.setBpm(res.bpm);
        m_noteModel.setNotes(res.notes, /*pushUndo=*/true, /*markAsDirty=*/true);
        m_lastExportPath = res.midiPath;
        setPlayhead(0.0);
        setStatusText(tr("Transcribed %1 notes (%2)").arg(res.notes.size()).arg(res.engine));
        triggerPulse(QStringLiteral("transcribe"));
    });

    // PipeWire system audio capture -> real-time LiveAnalyzer + automatic worker transcription.
    connect(m_audioCapture, &AudioCapture::recordingChanged, this, [this] {
        const bool rec = m_audioCapture->recording();
        if (rec != m_recording) {
            m_recording = rec;
            emit recordingChanged();
            if (!rec) {
                m_audioLivePitches.clear();
                resetLiveTelemetry();
                emit liveNotesChanged();
                emit activeNotesChanged();
                updateChordTelemetry();
            }
        }
    });
    connect(m_audioCapture, &AudioCapture::elapsedSecondsChanged, this, &Backend::captureElapsedChanged);
    connect(m_audioCapture, &AudioCapture::liveAnalysisUpdated, this,
            [this](double level,
                   const QVariantList &waveform,
                   const QVariantList &chroma,
                   const QString &chord,
                   const QString &degree,
                   const QVector<int> &pitches) {
                m_liveLevel = level;
                m_liveWaveform = waveform;
                m_liveChroma = chroma;
                m_liveChord = chord;
                m_liveDegree = degree;
                m_audioLivePitches = pitches;
                emit liveTelemetryChanged();
                emit liveNotesChanged();
                emit activeNotesChanged();

                if (m_livePitches.isEmpty()) {
                    if (chord != m_currentChord) {
                        m_currentChord = chord;
                        emit currentChordChanged();
                        if (chord != QLatin1String("---"))
                            triggerPulse(QStringLiteral("chord"));
                    }
                    if (degree != m_currentDegree) {
                        m_currentDegree = degree;
                        emit currentDegreeChanged();
                    }
                }
                if (chord != QLatin1String("---"))
                    appendChordHistory(chord, degree, captureElapsed(), pitches);
            });
    connect(m_audioCapture, &AudioCapture::captureFinished, this, [this](const QString &wavPath) {
        if (!m_pendingCaptureWav.isEmpty() && m_pendingCaptureWav != wavPath)
            QFile::remove(m_pendingCaptureWav);
        m_pendingCaptureWav = wavPath;

        const QFileInfo fi(wavPath);
        m_sourceName = fi.fileName();
        emit sourceNameChanged();
        triggerPulse(QStringLiteral("capture"));

        const QString outDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                               + QStringLiteral("/omakord-transcribe");
        QDir().mkpath(outDir);
        const QString outMid = QDir(outDir).filePath(fi.completeBaseName() + QStringLiteral(".mid"));
        setStatusText(tr("Transcribing capture..."));
        m_worker->transcribeAsync(wavPath, outMid);
    });
    connect(m_audioCapture, &AudioCapture::errorOccurred, this, [this](const QString &message) {
        setErrorMessage(message);
        setStatusText(tr("Capture failed"));
    });

    // Live ALSA/PipeWire MIDI input -> chord telemetry + Piano Roll & TelemetryBar highlight.
    connect(m_midiEngine, &MidiEngine::availabilityChanged, this, &Backend::midiStatusChanged);
    connect(m_midiEngine, &MidiEngine::activePitchesChanged, this, [this](const QVector<int> &pitches) {
        const bool addedNotes = pitches.size() > m_livePitches.size();
        m_livePitches = pitches;
        emit liveNotesChanged();
        emit activeNotesChanged();

        const QString previousChord = m_currentChord;
        updateChordTelemetry();
        if (!m_livePitches.isEmpty() && addedNotes && m_currentChord == previousChord)
            triggerPulse(QStringLiteral("midi"));
    });

    // Built-in PipeWire Synth / FluidSynth playback + live mirroring to virtual MIDI Out.
    connect(m_synthPlayer, &SynthPlayer::soundFontChanged, this, &Backend::synthStatusChanged);
    connect(m_synthPlayer, &SynthPlayer::playingChanged, this, [this] {
        if (!m_synthPlayer->playing() && m_playing) {
            stopMirroredMidiNotes();
            if (!m_recording)
                resetLiveTelemetry();
            m_playing = false;
            emit playingChanged();
        }
    });
    connect(m_synthPlayer, &SynthPlayer::playheadChanged, this, [this](double seconds) {
        if (!m_playing)
            return;
        setPlayhead(seconds);
        updateMirroredMidiNotes(seconds);
        if (!m_recording)
            updatePlaybackTelemetry(seconds);
    });
    connect(m_synthPlayer, &SynthPlayer::playbackFinished, this, [this] {
        stopMirroredMidiNotes();
        if (!m_recording)
            resetLiveTelemetry();
        if (m_playing) {
            m_playing = false;
            emit playingChanged();
        }
        setStatusText(tr("Ready"));
    });
    connect(m_synthPlayer, &SynthPlayer::errorOccurred, this, [this](const QString &message) {
        stopMirroredMidiNotes();
        if (!m_recording)
            resetLiveTelemetry();
        if (m_playing) {
            m_playing = false;
            emit playingChanged();
        }
        setErrorMessage(message);
        setStatusText(tr("Playback failed"));
    });
}

Backend::~Backend() {
    stopMirroredMidiNotes();
}

QVariantList Backend::exportTargets() const {
    return m_exporter ? m_exporter->targetsVariant() : QVariantList{};
}

QString Backend::defaultExportTarget() const {
    return m_exporter ? m_exporter->defaultTargetId() : QString{};
}

QVariantList Backend::liveNotes() const {
    const QVector<int> &src = !m_livePitches.isEmpty() ? m_livePitches : m_audioLivePitches;
    QVariantList list;
    list.reserve(src.size());
    for (int pitch : src)
        list.append(pitch);
    return list;
}

QString Backend::liveNotesText() const {
    const QVector<int> &src = !m_livePitches.isEmpty() ? m_livePitches : m_audioLivePitches;
    return pitchesToNames(src);
}

QString Backend::activeNotesText() const {
    if (!m_livePitches.isEmpty())
        return pitchesToNames(m_livePitches);
    if (m_recording && !m_audioLivePitches.isEmpty())
        return pitchesToNames(m_audioLivePitches);
    QVector<int> active;
    for (const auto &n : m_noteModel.notes()) {
        if (m_playhead >= n.start - 0.01 && m_playhead <= n.end + 0.01)
            active.append(n.pitch);
    }
    if (active.isEmpty() && !m_playing && !m_noteModel.notes().isEmpty()) {
        const double firstStart = m_noteModel.notes().first().start;
        for (const auto &n : m_noteModel.notes()) {
            if (n.start <= firstStart + 0.05)
                active.append(n.pitch);
        }
    }
    std::sort(active.begin(), active.end());
    active.erase(std::unique(active.begin(), active.end()), active.end());
    return pitchesToNames(active);
}

void Backend::setActiveView(int view) {
    const int clamped = qBound(static_cast<int>(PianoRoll), view, static_cast<int>(Harmoniser));
    if (clamped == m_activeView)
        return;
    m_activeView = clamped;
    emit activeViewChanged();
    triggerPulse(QStringLiteral("view"));
}

void Backend::toggleSplitView() {
    m_splitView = !m_splitView;
    emit splitViewChanged();
    triggerPulse(QStringLiteral("split"));
}

void Backend::togglePlay() {
    if (m_playing) {
        if (m_synthPlayer)
            m_synthPlayer->stop();
        stopMirroredMidiNotes();
        if (!m_recording)
            resetLiveTelemetry();
        m_playing = false;
        emit playingChanged();
        setStatusText(tr("Paused"));
        return;
    }

    if (m_noteModel.count() == 0) {
        setStatusText(tr("No notes to play"));
        return;
    }

    const double dur = m_noteModel.duration();
    double startSec = m_playhead;
    if (dur > 0.0 && startSec >= dur - 0.02) {
        startSec = 0.0;
        setPlayhead(0.0);
    }

    clearError();
    if (m_synthPlayer && m_synthPlayer->playNotes(m_noteModel.notes(), startSec)) {
        m_playing = true;
        emit playingChanged();
        setStatusText(tr("Playing (%1)").arg(m_synthPlayer->engineName()));
        updateMirroredMidiNotes(startSec);
        if (!m_recording)
            updatePlaybackTelemetry(startSec);
    }
}

void Backend::toggleRecord() {
    if (!m_audioCapture)
        return;

    if (m_audioCapture->recording()) {
        setStatusText(tr("Stopping capture..."));
        m_audioCapture->stop();
        return;
    }

    clearError();
    clearChordHistory();
    resetLiveTelemetry();
    if (m_audioCapture->start()) {
        setStatusText(tr("Recording system audio..."));
        triggerPulse(QStringLiteral("capture"));
    }
}

void Backend::setPlayhead(double seconds) {
    const double clamped = std::max(0.0, seconds);
    if (qFuzzyCompare(clamped + 1.0, m_playhead + 1.0))
        return;
    m_playhead = clamped;
    emit playheadChanged();
    updateChordTelemetry();
}

void Backend::setBpm(double bpm) {
    m_noteModel.setBpm(bpm);
}

void Backend::setKeySignature(const QString &key) {
    if (key == m_keySignature)
        return;
    m_keySignature = key;
    if (m_audioCapture && m_audioCapture->analyzer())
        m_audioCapture->analyzer()->setKeySignature(key);
    emit keySignatureChanged();
    updateChordTelemetry();
}

void Backend::setTuning(const QString &tuning) {
    if (tuning == m_tuning)
        return;
    m_tuning = tuning;
    emit tuningChanged();
}

void Backend::setReducedMotion(bool enabled) {
    if (m_reducedMotion == enabled)
        return;
    m_reducedMotion = enabled;
    emit reducedMotionChanged();
}

void Backend::toggleReducedMotion() {
    setReducedMotion(!m_reducedMotion);
}

void Backend::openFileDialog() {
    const QList<FilePicker::Filter> filters = {
        {tr("Audio & MIDI"), {"*.mid", "*.midi", "*.wav", "*.mp3", "*.flac", "*.ogg"}},
        {tr("MIDI files"), {"*.mid", "*.midi"}},
        {tr("Audio files"), {"*.wav", "*.mp3", "*.flac", "*.ogg"}},
    };
    m_filePicker->openFile(tr("Open Audio or MIDI"), filters, [this](const QString &path) {
        if (!path.isEmpty())
            openFile(path);
    });
}

void Backend::openFile(const QString &path) {
    QString localPath = path;
    if (localPath.startsWith(QStringLiteral("file://")))
        localPath = QUrl(localPath).toLocalFile();

    const QFileInfo fi(localPath);
    if (!fi.exists()) {
        setErrorMessage(tr("File not found: %1").arg(localPath));
        return;
    }

    clearError();
    m_sourceName = fi.fileName();
    emit sourceNameChanged();

    const QString suffix = fi.suffix().toLower();
    if (suffix == QLatin1String("mid") || suffix == QLatin1String("midi")) {
        QString err;
        if (!m_noteModel.loadMidiFile(localPath, &err)) {
            setErrorMessage(err);
            return;
        }
        m_lastExportPath = localPath;
        setPlayhead(0.0);
        setStatusText(tr("Loaded %1").arg(fi.fileName()));
        triggerPulse(QStringLiteral("load"));
        return;
    }

    // Audio files are sent to the AI transcription worker.
    const QString outDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                           + QStringLiteral("/omakord-transcribe");
    QDir().mkpath(outDir);
    const QString outMid = QDir(outDir).filePath(fi.completeBaseName() + QStringLiteral(".mid"));
    setStatusText(tr("Transcribing %1...").arg(fi.fileName()));
    triggerPulse(QStringLiteral("transcribe-start"));
    m_worker->transcribeAsync(localPath, outMid);
}

void Backend::exportMidiDialog() {
    const QList<FilePicker::Filter> filters = {
        {tr("MIDI files"), {"*.mid"}},
    };
    const QString suggested = QFileInfo(m_sourceName).completeBaseName() + QStringLiteral(".mid");
    m_filePicker->saveFile(tr("Export MIDI"), suggested, filters, [this](const QString &path) {
        if (path.isEmpty())
            return;
        QString targetPath = path;
        if (!targetPath.endsWith(QStringLiteral(".mid"), Qt::CaseInsensitive))
            targetPath += QStringLiteral(".mid");
        QString err;
        if (!m_noteModel.saveMidiAtomic(targetPath, &err)) {
            setErrorMessage(err);
            return;
        }
        clearError();
        m_lastExportPath = targetPath;
        setStatusText(tr("Exported %1").arg(QFileInfo(targetPath).fileName()));
        triggerPulse(QStringLiteral("export"));
    });
}

void Backend::exportAndOpenInTarget(const QString &targetId) {
    QString err;
    const QUrl url = m_exporter->prepareDragUrl(m_noteModel, {}, QFileInfo(m_sourceName).completeBaseName(), &err);
    if (!url.isLocalFile()) {
        setErrorMessage(err);
        return;
    }
    if (!m_exporter->launchInTarget(url.toLocalFile(), targetId, &err)) {
        setErrorMessage(err);
        return;
    }
    clearError();
    setStatusText(tr("Opened MIDI in %1").arg(targetId.isEmpty() ? defaultExportTarget() : targetId));
}

QString Backend::prepareDragMidiPath() {
    QString err;
    const QUrl url = m_exporter->prepareDragUrl(m_noteModel, {}, QFileInfo(m_sourceName).completeBaseName(), &err);
    if (!url.isValid()) {
        setErrorMessage(err);
        return {};
    }
    return url.toString();
}

void Backend::setDefaultExportTarget(const QString &targetId) {
    if (!m_exporter)
        return;
    m_exporter->setDefaultTargetId(targetId);
    m_exporter->saveConfig();
}

void Backend::checkWorkerStatus() {
    if (m_worker)
        m_worker->checkStatusAsync();
}

void Backend::runWorkerSetup() {
    if (!m_worker)
        return;
    clearError();
    setStatusText(tr("Installing Basic Pitch model..."));
    m_worker->runSetupAsync();
}

void Backend::clearError() {
    setErrorMessage({});
}

void Backend::clearChordHistory() {
    m_lastHistoryChord.clear();
    if (m_chordHistory.isEmpty())
        return;
    m_chordHistory.clear();
    emit chordHistoryChanged();
}

void Backend::previewNote(int pitch, int velocity) {
    if (m_synthPlayer && !m_playing)
        m_synthPlayer->previewPitch(pitch, velocity);
}

void Backend::requestQuit() {
    if (hasUnsavedChanges()) {
        emit quitConfirmationRequested();
        return;
    }
    QCoreApplication::quit();
}

void Backend::forceQuit() {
    QCoreApplication::quit();
}

void Backend::setStatusText(const QString &text) {
    if (text == m_statusText)
        return;
    m_statusText = text;
    emit statusTextChanged();
}

void Backend::setErrorMessage(const QString &text) {
    if (text == m_errorMessage)
        return;
    m_errorMessage = text;
    emit errorMessageChanged();
}

void Backend::updateChordTelemetry() {
    QVector<int> activePitches;
    // Live MIDI input takes precedence over live capture and playhead notes while keys are held.
    if (!m_livePitches.isEmpty()) {
        activePitches = m_livePitches;
    } else if (m_recording && !m_audioLivePitches.isEmpty()) {
        activePitches = m_audioLivePitches;
    } else {
        const auto &allNotes = m_noteModel.notes();
        for (const auto &n : allNotes) {
            if (m_playhead >= n.start - 0.01 && m_playhead <= n.end + 0.01)
                activePitches.append(n.pitch);
        }
        // If paused at 0 and nothing starts at 0, inspect the earliest note cluster.
        if (activePitches.isEmpty() && !m_playing && !allNotes.isEmpty()) {
            const double firstStart = allNotes.first().start;
            for (const auto &n : allNotes) {
                if (n.start <= firstStart + 0.05)
                    activePitches.append(n.pitch);
            }
        }
    }

    const QString chord = (m_recording && m_livePitches.isEmpty() && !m_liveChord.isEmpty())
        ? m_liveChord
        : NoteModel::detectChordFromPitches(activePitches);
    const QString degree = computeDegree(chord, m_keySignature);
    if (chord != m_currentChord) {
        m_currentChord = chord;
        emit currentChordChanged();
        if (chord != QLatin1String("---"))
            triggerPulse(QStringLiteral("chord"));
    }
    if (degree != m_currentDegree) {
        m_currentDegree = degree;
        emit currentDegreeChanged();
    }
    emit activeNotesChanged();
}

void Backend::updatePlaybackTelemetry(double seconds) {
    double chromaBins[12] = {};
    QVector<int> activePitches;
    double velEnergy = 0.0;
    for (const auto &n : m_noteModel.notes()) {
        if (seconds >= n.start && seconds < n.end) {
            const double v = std::clamp(n.velocity / 127.0, 0.1, 1.0);
            const int pc = ((n.pitch % 12) + 12) % 12;
            chromaBins[pc] = std::max(chromaBins[pc], v);
            velEnergy += v;
            activePitches.append(n.pitch);
        }
    }

    QVariantList chromaList;
    chromaList.reserve(12);
    for (int i = 0; i < 12; ++i)
        chromaList.append(chromaBins[i]);

    const double level = activePitches.isEmpty()
        ? 0.0
        : std::clamp(0.28 + 0.22 * std::sqrt(velEnergy), 0.0, 0.96);

    QVariantList waveList;
    waveList.reserve(LiveAnalyzer::kWaveformBars);
    for (int i = 0; i < LiveAnalyzer::kWaveformBars; ++i) {
        if (activePitches.isEmpty()) {
            waveList.append(0.0);
        } else {
            double sum = 0.0;
            const double phaseT = seconds + i * 0.0022;
            for (int p : activePitches) {
                const double freq = 440.0 * std::pow(2.0, (p - 69) / 12.0);
                sum += std::sin(6.283185307179586 * freq * phaseT);
            }
            const double amp = std::abs(sum) / std::max(1.0, static_cast<double>(activePitches.size()));
            waveList.append(std::clamp(amp * level * 1.15, 0.04, 1.0));
        }
    }

    m_liveLevel = level;
    m_liveWaveform = waveList;
    m_liveChroma = chromaList;
    m_liveChord = m_currentChord;
    m_liveDegree = m_currentDegree;
    emit liveTelemetryChanged();

    if (m_currentChord != QLatin1String("---"))
        appendChordHistory(m_currentChord, m_currentDegree, seconds, activePitches);
}

void Backend::resetLiveTelemetry() {
    m_liveLevel = 0.0;
    m_liveWaveform = zeroVariantList(LiveAnalyzer::kWaveformBars);
    m_liveChroma = zeroVariantList(12);
    m_liveChord = QStringLiteral("---");
    m_liveDegree = QStringLiteral("--");
    emit liveTelemetryChanged();
}

void Backend::appendChordHistory(const QString &chord,
                                 const QString &degree,
                                 double timeSec,
                                 const QVector<int> &pitches) {
    if (chord.isEmpty() || chord == QLatin1String("---") || chord == m_lastHistoryChord)
        return;
    m_lastHistoryChord = chord;

    QVariantMap entry;
    entry.insert(QStringLiteral("chord"), chord);
    entry.insert(QStringLiteral("degree"), degree);
    entry.insert(QStringLiteral("time"), timeSec);
    entry.insert(QStringLiteral("notes"), pitchesToNames(pitches));
    m_chordHistory.append(entry);
    while (m_chordHistory.size() > 32)
        m_chordHistory.removeFirst();
    emit chordHistoryChanged();
}

void Backend::triggerPulse(const QString &reason) {
    emit glitchPulse(reason);
}

void Backend::updateMirroredMidiNotes(double seconds) {
    if (!m_midiEngine || !m_midiEngine->available())
        return;

    QHash<QPair<int, int>, int> activeVelocities;
    for (const auto &n : m_noteModel.notes()) {
        if (seconds >= n.start && seconds < n.end) {
            const QPair<int, int> key(n.channel, n.pitch);
            activeVelocities.insert(key, n.velocity);
        }
    }

    for (auto it = m_mirroredMidiNotes.begin(); it != m_mirroredMidiNotes.end();) {
        if (!activeVelocities.contains(*it)) {
            m_midiEngine->sendNoteOff(it->second, it->first);
            it = m_mirroredMidiNotes.erase(it);
        } else {
            ++it;
        }
    }

    for (auto it = activeVelocities.cbegin(); it != activeVelocities.cend(); ++it) {
        if (!m_mirroredMidiNotes.contains(it.key())) {
            m_midiEngine->sendNoteOn(it.key().second, it.value(), it.key().first);
            m_mirroredMidiNotes.insert(it.key());
        }
    }
}

void Backend::stopMirroredMidiNotes() {
    if (!m_midiEngine || m_mirroredMidiNotes.isEmpty()) {
        m_mirroredMidiNotes.clear();
        return;
    }
    for (const auto &entry : m_mirroredMidiNotes)
        m_midiEngine->sendNoteOff(entry.second, entry.first);
    m_mirroredMidiNotes.clear();
}
