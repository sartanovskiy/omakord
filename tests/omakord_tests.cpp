#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "exportmanager.h"
#include "filepicker.h"
#include "notemodel.h"
#include "theme.h"
#include "translator.h"
#include "workerclient.h"

namespace {

class FakeFilePicker : public FilePicker {
public:
    explicit FakeFilePicker(QObject *parent = nullptr) : FilePicker(parent) {}

    QString nextOpenPath;
    QString nextSavePath;
    int openCalls = 0;
    int saveCalls = 0;

    void openFile(const QString &, const QList<Filter> &,
                  std::function<void(const QString &)> callback) override {
        ++openCalls;
        if (callback)
            callback(nextOpenPath);
    }

    void saveFile(const QString &, const QString &, const QList<Filter> &,
                  std::function<void(const QString &)> callback) override {
        ++saveCalls;
        if (callback)
            callback(nextSavePath);
    }
};

} // namespace

class OmakordTests : public QObject {
    Q_OBJECT

private slots:
    void themeFallsBackToDefaults() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.background(), QString("#08090D"));
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.foreground(), QString("#E6EDF3"));
        QCOMPARE(theme.accentForeground(), QString("black"));
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.colors().size(), 16);
    }

    void themeReadsColorsTomlAndWatchesChanges() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        const QString colorsPath = dir.path() + "/theme/colors.toml";
        writeFile(colorsPath,
                  "background = \"#101218\"\n"
                  "foreground = \"#F0F4F8\"\n"
                  "accent = \"#112233\"\n"
                  "color0 = \"#010203\"\n"
                  "color1 = \"#AA1122\"\n"
                  "color15 = \"#FAFAFA\"\n");

        Theme theme(dir.path());
        QCOMPARE(theme.background(), QString("#101218"));
        QCOMPARE(theme.foreground(), QString("#F0F4F8"));
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
        QCOMPARE(theme.color(0), QString("#010203"));
        QCOMPARE(theme.color(1), QString("#AA1122"));
        QCOMPARE(theme.color(15), QString("#FAFAFA"));

        // Updating colors.toml triggers a live reload via QFileSystemWatcher.
        writeFile(colorsPath,
                  "background = \"#090A0E\"\n"
                  "foreground = \"#E0E4E8\"\n"
                  "accent = \"#00E5FF\"\n");
        QTRY_COMPARE(theme.accent(), QString("#00E5FF"));
        QCOMPARE(theme.background(), QString("#090A0E"));
    }

    void themeFollowsHyprlandRounding() {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json");
        const QString command = dir.filePath("hyprctl");
        writeFile(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        writeFile(response, "{\"int\":0}");

        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        writeFile(response, "{\"int\":8}");
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackAndSwitchesLive() {
        QTemporaryDir dir;
        const QString langFile = dir.filePath("language");
        writeFile(dir.filePath("pt.json"), R"({"Save": "Guardar", "Open": "Abrir"})");
        writeFile(dir.filePath("pt-BR.json"), R"({"Save": "Salvar"})");
        writeFile(dir.filePath("ru.json"),
                  R"({"Save": "Сохранить", "%n notes": {"one": "%n нота", "few": "%n ноты", "many": "%n нот", "other": "%n ноты"}})");

        Translator translator(langFile, dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());

        writeFile(langFile, "pt-BR\n");
        QTRY_COMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));

        writeFile(langFile, "ru\n");
        QTRY_COMPARE(translator.language(), QString("ru"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Сохранить"));
        QCOMPARE(translator.translate("Main", "%n notes", nullptr, 1), QString("%n нота"));
        QCOMPARE(translator.translate("Main", "%n notes", nullptr, 3), QString("%n ноты"));
        QCOMPARE(translator.translate("Main", "%n notes", nullptr, 5), QString("%n нот"));
    }

    void translatorLoadsBundledCatalogs() {
        QTemporaryDir dir;
        const QString langFile = dir.filePath("language");
        writeFile(langFile, "ru\n");
        Translator translator(langFile, ":/i18n");
        QCOMPARE(translator.language(), QString("ru"));
        QVERIFY(!translator.translate("Main", "Open").isEmpty());
        QVERIFY(!translator.translate("Main", "Export").isEmpty());
        QCOMPARE(translator.translate("Main", "%n notes", nullptr, 2), QString("%n ноты"));
    }

    void noteModelUndoRedoAndMidiRoundtrip() {
        NoteModel model;
        QCOMPARE(model.count(), 0);
        QVERIFY(!model.canUndo());
        QVERIFY(!model.canRedo());
        QVERIFY(!model.dirty());

        model.setBpm(128.0);
        model.addNote(60, 0.0, 0.5, 100, 0);
        model.addNote(64, 0.5, 1.0, 92, 0);
        model.addNote(67, 1.0, 1.5, 110, 1);
        QCOMPARE(model.count(), 3);
        QVERIFY(model.canUndo());
        QVERIFY(model.dirty());
        QCOMPARE(NoteModel::pitchToName(60), QString("C4"));
        QCOMPARE(NoteModel::pitchToName(69), QString("A4"));

        // Undo and redo restore exact note state.
        model.undo();
        QCOMPARE(model.count(), 2);
        QVERIFY(model.canRedo());

        model.redo();
        QCOMPARE(model.count(), 3);
        QVERIFY(!model.canRedo());

        // Atomic save and binary SMF Type-0 roundtrip read.
        QTemporaryDir dir;
        const QString midPath = dir.filePath("roundtrip.mid");
        QString err;
        QVERIFY2(model.saveMidiAtomic(midPath, &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(midPath));

        NoteModel reloaded;
        QVERIFY2(reloaded.loadMidiFile(midPath, &err), qPrintable(err));
        QCOMPARE(reloaded.count(), 3);
        QVERIFY(qAbs(reloaded.bpm() - 128.0) < 0.25);

        const auto notes = reloaded.notes();
        QCOMPARE(notes[0].pitch, 60);
        QCOMPARE(notes[0].velocity, 100);
        QCOMPARE(notes[0].channel, 0);
        QVERIFY(qAbs(notes[0].start - 0.0) < 0.01);
        QVERIFY(qAbs(notes[0].end - 0.5) < 0.01);

        QCOMPARE(notes[1].pitch, 64);
        QCOMPARE(notes[1].velocity, 92);
        QVERIFY(qAbs(notes[1].start - 0.5) < 0.01);
        QVERIFY(qAbs(notes[1].end - 1.0) < 0.01);

        QCOMPARE(notes[2].pitch, 67);
        QCOMPARE(notes[2].velocity, 110);
        QCOMPARE(notes[2].channel, 1);
        QVERIFY(qAbs(notes[2].start - 1.0) < 0.01);
        QVERIFY(qAbs(notes[2].end - 1.5) < 0.01);
    }

    void workerClientParsesJsonAndErrors() {
        const QByteArray statusJson = R"({
            "ok": true,
            "ready": true,
            "data_dir": "/tmp/omakord",
            "engines": [{"id": "basic-pitch", "installed": true}],
            "missing": []
        })";
        const auto status = WorkerClient::parseStatusOutput(statusJson, {}, 0);
        QVERIFY(status.ok);
        QVERIFY(status.ready);
        QCOMPARE(status.dataDir, QString("/tmp/omakord"));
        QCOMPARE(status.engines.size(), 1);
        QVERIFY(status.missing.isEmpty());

        const QByteArray transcribeJson = R"({
            "ok": true,
            "engine": "basic-pitch",
            "duration_sec": 2.5,
            "bpm": 118.5,
            "midi_path": "/tmp/out.mid",
            "notes": [
                {"pitch": 60, "start": 0.1, "end": 0.6, "velocity": 96},
                {"pitch": 64, "start": 0.6, "end": 1.2, "velocity": 102}
            ]
        })";
        const auto tr = WorkerClient::parseTranscribeOutput(transcribeJson, {}, 0);
        QVERIFY(tr.ok);
        QCOMPARE(tr.engine, QString("basic-pitch"));
        QCOMPARE(tr.bpm, 118.5);
        QCOMPARE(tr.notes.size(), 2);
        QCOMPARE(tr.notes[0].pitch, 60);
        QCOMPARE(tr.notes[1].velocity, 102);

        const QByteArray errJson = R"({"ok": false, "error": "Model weights missing", "code": "MODEL_MISSING"})";
        const auto failed = WorkerClient::parseTranscribeOutput(errJson, "Error: Model weights missing\n", 1);
        QVERIFY(!failed.ok);
        QCOMPARE(failed.errorCode, QString("MODEL_MISSING"));
        QCOMPARE(failed.error, QString("Model weights missing"));
    }

    void workerClientInvokesFakeWorkerAndReportsMissing() {
        QTemporaryDir dir;
        const QString fakeWorker = dir.filePath("fake-worker.sh");
        writeFile(fakeWorker,
                  "#!/bin/sh\n"
                  "case \"$1\" in\n"
                  "  status)\n"
                  "    echo '{\"ok\":true,\"ready\":true,\"data_dir\":\"/tmp/d\",\"engines\":[{\"id\":\"basic-pitch\",\"installed\":true}],\"missing\":[]}'\n"
                  "    ;;\n"
                  "  setup)\n"
                  "    echo '{\"ok\":true,\"engine\":\"basic-pitch\",\"installed\":true}'\n"
                  "    ;;\n"
                  "  transcribe)\n"
                  "    echo '{\"ok\":true,\"engine\":\"basic-pitch\",\"duration_sec\":1.0,\"bpm\":120.0,\"midi_path\":\"/tmp/a.mid\",\"notes\":[{\"pitch\":60,\"start\":0.0,\"end\":0.5,\"velocity\":100}]}'\n"
                  "    ;;\n"
                  "  *)\n"
                  "    echo '{\"ok\":false,\"error\":\"bad cmd\",\"code\":\"INVALID_ARGUMENTS\"}'\n"
                  "    exit 2\n"
                  "    ;;\n"
                  "esac\n");
        QVERIFY(QFile::setPermissions(fakeWorker, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        WorkerClient client(fakeWorker);
        const auto st = client.checkStatusSync();
        QVERIFY(st.ok);
        QVERIFY(st.ready);

        const auto tr = client.transcribeSync("/tmp/in.wav", "/tmp/a.mid");
        QVERIFY(tr.ok);
        QCOMPARE(tr.notes.size(), 1);
        QCOMPARE(tr.notes[0].pitch, 60);

        WorkerClient missingClient("/nonexistent/omakord-worker-bin");
        const auto missingStatus = missingClient.checkStatusSync();
        QVERIFY(!missingStatus.ok);
        QVERIFY(!missingStatus.error.isEmpty());
    }

    void exportManagerDetectsTargetsAndPersistsConfig() {
        QTemporaryDir dir;
        const QString binDir = dir.filePath("bin");
        QVERIFY(QDir().mkpath(binDir));
        for (const char *name : {"reaper", "mscore", "xdg-open"}) {
            const QString exe = binDir + "/" + QLatin1String(name);
            writeFile(exe, "#!/bin/sh\nexit 0\n");
            QVERIFY(QFile::setPermissions(exe, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        }

        const QString configPath = dir.filePath("config/omakord/config.json");
        ExportManager manager(configPath, {binDir});
        const auto targets = manager.detectedTargets();
        QCOMPARE(targets.size(), 3);
        QCOMPARE(targets[0].id, QString("reaper"));
        QCOMPARE(targets[1].id, QString("mscore"));
        QCOMPARE(targets[2].id, QString("xdg-open"));

        manager.setDefaultTargetId("mscore");
        QVERIFY(manager.saveConfig());
        QVERIFY(QFileInfo::exists(configPath));

        ExportManager reloaded(configPath, {binDir});
        QCOMPARE(reloaded.defaultTargetId(), QString("mscore"));

        NoteModel model;
        model.addNote(60, 0.0, 0.5, 100, 0);
        QString err;
        const QUrl dragUrl = reloaded.prepareDragUrl(model, dir.filePath("drag"), "clip", &err);
        QVERIFY2(dragUrl.isLocalFile(), qPrintable(err));
        QVERIFY(QFileInfo::exists(dragUrl.toLocalFile()));
        QVERIFY(reloaded.launchInTarget(dragUrl.toLocalFile(), "reaper", &err, /*dryRun=*/true));
    }

    void backendCoordinatesViewsPickerAndSignals() {
        QTemporaryDir dir;
        const QString midPath = dir.filePath("sample.mid");
        {
            NoteModel seed;
            seed.addNote(60, 0.0, 0.5, 100, 0);
            seed.addNote(64, 0.0, 0.5, 100, 0);
            seed.addNote(67, 0.0, 0.5, 100, 0);
            QVERIFY(seed.saveMidiAtomic(midPath));
        }

        auto *picker = new FakeFilePicker();
        picker->nextOpenPath = midPath;
        picker->nextSavePath = dir.filePath("exported.mid");

        auto *worker = new WorkerClient("/nonexistent/worker");
        auto *exporter = new ExportManager(dir.filePath("cfg.json"), {});

        Backend backend(worker, exporter, picker);
        QSignalSpy pulseSpy(&backend, &Backend::glitchPulse);

        backend.setActiveView(2);
        QCOMPARE(backend.activeView(), 2);
        QVERIFY(pulseSpy.count() >= 1);

        backend.toggleSplitView();
        QVERIFY(backend.splitView());

        backend.toggleReducedMotion();
        QVERIFY(backend.reducedMotion());

        backend.openFileDialog();
        QCOMPARE(picker->openCalls, 1);
        QCOMPARE(backend.noteModel()->count(), 3);
        QCOMPARE(backend.currentChord(), QString("C"));

        backend.exportMidiDialog();
        QCOMPARE(picker->saveCalls, 1);
        QVERIFY(QFileInfo::exists(picker->nextSavePath));
    }

    void cliCommandsEmitValidJson() {
        QTemporaryDir dir;
        const QString fakeWorker = dir.filePath("fake-worker.sh");
        writeFile(fakeWorker,
                  "#!/bin/sh\n"
                  "case \"$1\" in\n"
                  "  status) echo '{\"ok\":true,\"ready\":true,\"data_dir\":\"/tmp/d\",\"engines\":[{\"id\":\"basic-pitch\",\"installed\":true}],\"missing\":[]}' ;;\n"
                  "  setup) echo '{\"ok\":true,\"engine\":\"basic-pitch\",\"installed\":true}' ;;\n"
                  "  transcribe) echo '{\"ok\":true,\"engine\":\"basic-pitch\",\"duration_sec\":1.2,\"bpm\":120.0,\"midi_path\":\"/tmp/out.mid\",\"notes\":[{\"pitch\":60,\"start\":0.0,\"end\":0.5,\"velocity\":100}]}' ;;\n"
                  "esac\n");
        QVERIFY(QFile::setPermissions(fakeWorker, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        WorkerClient worker(fakeWorker);
        ExportManager exporter(dir.filePath("config.json"), {});

        const auto helpRes = runCli({"--help"}, &worker, &exporter);
        QCOMPARE(helpRes.exitCode, 0);
        QVERIFY(helpRes.stdoutText.contains("omakord"));

        const auto statusRes = runCli({"status", "--json"}, &worker, &exporter);
        QCOMPARE(statusRes.exitCode, 0);
        const auto statusObj = QJsonDocument::fromJson(statusRes.stdoutText.toUtf8()).object();
        QCOMPARE(statusObj.value("ok").toBool(), true);
        QCOMPARE(statusObj.value("ready").toBool(), true);
        QVERIFY(statusObj.contains("targets"));

        const auto trRes = runCli({"transcribe", "/tmp/in.wav", "--output", dir.filePath("t.mid"), "--json"}, &worker, &exporter);
        QCOMPARE(trRes.exitCode, 0);
        const auto trObj = QJsonDocument::fromJson(trRes.stdoutText.toUtf8()).object();
        QCOMPARE(trObj.value("ok").toBool(), true);
        QCOMPARE(trObj.value("notes").toArray().size(), 1);

        const QString srcMid = dir.filePath("in.mid");
        const QString dstMid = dir.filePath("out.mid");
        {
            NoteModel seed;
            seed.addNote(60, 0.0, 0.5, 100, 0);
            seed.addNote(64, 0.0, 0.5, 100, 0);
            seed.addNote(67, 0.0, 0.5, 100, 0);
            QVERIFY(seed.saveMidiAtomic(srcMid));
        }
        const auto expRes = runCli({"export", srcMid, "--output", dstMid, "--json"}, &worker, &exporter);
        QCOMPARE(expRes.exitCode, 0);
        const auto expObj = QJsonDocument::fromJson(expRes.stdoutText.toUtf8()).object();
        QCOMPARE(expObj.value("ok").toBool(), true);
        QVERIFY(QFileInfo::exists(dstMid));

        const auto chordsRes = runCli({"chords", srcMid, "--at", "0.1", "--json"}, &worker, &exporter);
        QCOMPARE(chordsRes.exitCode, 0);
        const auto chordsObj = QJsonDocument::fromJson(chordsRes.stdoutText.toUtf8()).object();
        QCOMPARE(chordsObj.value("ok").toBool(), true);
        QCOMPARE(chordsObj.value("chord").toString(), QStringLiteral("C"));
        QCOMPARE(chordsObj.value("degree").toString(), QStringLiteral("I"));

        const auto setupRes = runCli({"setup", "--json"}, &worker, &exporter);
        QCOMPARE(setupRes.exitCode, 0);
        const auto setupObj = QJsonDocument::fromJson(setupRes.stdoutText.toUtf8()).object();
        QCOMPARE(setupObj.value("ok").toBool(), true);
    }

    void mainQmlLoadsCleanlyOffscreen() {
        QQuickStyle::setStyle("Material");
        QTemporaryDir dir;
        Translator translator(dir.filePath("language"), ":/i18n");
        Theme theme(dir.path());
        Backend backend(new WorkerClient("/nonexistent/worker"),
                        new ExportManager(dir.filePath("cfg.json"), {}),
                        new FakeFilePicker());

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));

        QCOMPARE(engine.rootObjects().size(), 1);
    }

private:
    static void writeFile(const QString &path, const QByteArray &contents) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(contents), contents.size());
    }
};

QTEST_MAIN(OmakordTests)
#include "omakord_tests.moc"
