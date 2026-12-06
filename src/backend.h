#pragma once

#include "audiocapture.h"
#include "exportmanager.h"
#include "filepicker.h"
#include "midiengine.h"
#include "notemodel.h"
#include "synthplayer.h"
#include "workerclient.h"

#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

struct CliResult {
    int exitCode = 0;
    QString stdoutText;
    QString stderrText;
};

CliResult runCli(const QStringList &args,
                 WorkerClient *worker = nullptr,
                 ExportManager *exporter = nullptr);

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(NoteModel *noteModel READ noteModel CONSTANT)
    Q_PROPERTY(int activeView READ activeView WRITE setActiveView NOTIFY activeViewChanged)
    Q_PROPERTY(bool splitView READ splitView NOTIFY splitViewChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double playhead READ playhead WRITE setPlayhead NOTIFY playheadChanged)
    Q_PROPERTY(double bpm READ bpm WRITE setBpm NOTIFY bpmChanged)
    Q_PROPERTY(QString keySignature READ keySignature WRITE setKeySignature NOTIFY keySignatureChanged)
    Q_PROPERTY(QString tuning READ tuning WRITE setTuning NOTIFY tuningChanged)
    Q_PROPERTY(QString currentChord READ currentChord NOTIFY currentChordChanged)
    Q_PROPERTY(QString currentDegree READ currentDegree NOTIFY currentDegreeChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceNameChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(bool workerReady READ workerReady NOTIFY workerStatusChanged)
    Q_PROPERTY(QStringList missingDependencies READ missingDependencies NOTIFY workerStatusChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(QVariantList exportTargets READ exportTargets NOTIFY exportTargetsChanged)
    Q_PROPERTY(QString defaultExportTarget READ defaultExportTarget NOTIFY exportTargetsChanged)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY dirtyChanged)
    Q_PROPERTY(double captureElapsed READ captureElapsed NOTIFY captureElapsedChanged)
    Q_PROPERTY(QVariantList liveNotes READ liveNotes NOTIFY liveNotesChanged)
    Q_PROPERTY(QString liveNotesText READ liveNotesText NOTIFY liveNotesChanged)
    Q_PROPERTY(bool midiAvailable READ midiAvailable NOTIFY midiStatusChanged)
    Q_PROPERTY(QString midiStatus READ midiStatus NOTIFY midiStatusChanged)
    Q_PROPERTY(bool synthReady READ synthReady NOTIFY synthStatusChanged)
    Q_PROPERTY(QString synthEngine READ synthEngine NOTIFY synthStatusChanged)
    Q_PROPERTY(QString soundFontPath READ soundFontPath NOTIFY synthStatusChanged)
    Q_PROPERTY(bool captureAvailable READ captureAvailable CONSTANT)
    Q_PROPERTY(double liveLevel READ liveLevel NOTIFY liveTelemetryChanged)
    Q_PROPERTY(QVariantList liveWaveform READ liveWaveform NOTIFY liveTelemetryChanged)
    Q_PROPERTY(QVariantList liveChroma READ liveChroma NOTIFY liveTelemetryChanged)
    Q_PROPERTY(QString liveChord READ liveChord NOTIFY liveTelemetryChanged)
    Q_PROPERTY(QString liveDegree READ liveDegree NOTIFY liveTelemetryChanged)
    Q_PROPERTY(QVariantList chordHistory READ chordHistory NOTIFY chordHistoryChanged)
    Q_PROPERTY(QString activeNotesText READ activeNotesText NOTIFY activeNotesChanged)

public:
    enum ViewMode {
        PianoRoll = 0,
        Staff = 1,
        Fretboard = 2,
        Harmoniser = 3,
    };
    Q_ENUM(ViewMode)

    explicit Backend(WorkerClient *worker = nullptr,
                     ExportManager *exporter = nullptr,
                     FilePicker *filePicker = nullptr,
                     AudioCapture *audioCapture = nullptr,
                     MidiEngine *midiEngine = nullptr,
                     SynthPlayer *synthPlayer = nullptr,
                     QObject *parent = nullptr);
    ~Backend() override;

    NoteModel *noteModel() { return &m_noteModel; }
    AudioCapture *audioCapture() const { return m_audioCapture; }
    MidiEngine *midiEngine() const { return m_midiEngine; }
    SynthPlayer *synthPlayer() const { return m_synthPlayer; }
    int activeView() const { return m_activeView; }
    bool splitView() const { return m_splitView; }
    bool playing() const { return m_playing; }
    bool recording() const { return m_recording; }
    bool busy() const { return m_worker && m_worker->busy(); }
    double playhead() const { return m_playhead; }
    double bpm() const { return m_noteModel.bpm(); }
    QString keySignature() const { return m_keySignature; }
    QString tuning() const { return m_tuning; }
    QString currentChord() const { return m_currentChord; }
    QString currentDegree() const { return m_currentDegree; }
    QString sourceName() const { return m_sourceName; }
    QString statusText() const { return m_statusText; }
    QString errorMessage() const { return m_errorMessage; }
    bool workerReady() const { return m_workerReady; }
    QStringList missingDependencies() const { return m_missingDependencies; }
    bool reducedMotion() const { return m_reducedMotion; }
    QVariantList exportTargets() const;
    QString defaultExportTarget() const;
    bool hasUnsavedChanges() const { return m_noteModel.dirty(); }
    double captureElapsed() const { return m_audioCapture ? m_audioCapture->elapsedSeconds() : 0.0; }
    QVariantList liveNotes() const;
    QString liveNotesText() const;
    bool midiAvailable() const { return m_midiEngine && m_midiEngine->available(); }
    QString midiStatus() const { return m_midiEngine ? m_midiEngine->statusMessage() : QString(); }
    bool synthReady() const { return m_synthPlayer && m_synthPlayer->ready(); }
    QString synthEngine() const { return m_synthPlayer ? m_synthPlayer->engineName() : QStringLiteral("Unavailable"); }
    QString soundFontPath() const { return m_synthPlayer ? m_synthPlayer->soundFontPath() : QString(); }
    bool captureAvailable() const { return m_audioCapture && m_audioCapture->available(); }
    double liveLevel() const { return m_liveLevel; }
    QVariantList liveWaveform() const { return m_liveWaveform; }
    QVariantList liveChroma() const { return m_liveChroma; }
    QString liveChord() const { return m_liveChord; }
    QString liveDegree() const { return m_liveDegree; }
    QVariantList chordHistory() const { return m_chordHistory; }
    QString activeNotesText() const;

    Q_INVOKABLE void setActiveView(int view);
    Q_INVOKABLE void toggleSplitView();
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void toggleRecord();
    Q_INVOKABLE void setPlayhead(double seconds);
    Q_INVOKABLE void setBpm(double bpm);
    Q_INVOKABLE void setKeySignature(const QString &key);
    Q_INVOKABLE void setTuning(const QString &tuning);
    Q_INVOKABLE void setReducedMotion(bool enabled);
    Q_INVOKABLE void toggleReducedMotion();

    Q_INVOKABLE void openFileDialog();
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void exportMidiDialog();
    Q_INVOKABLE void exportAndOpenInTarget(const QString &targetId = {});
    Q_INVOKABLE QString prepareDragMidiPath();
    Q_INVOKABLE void setDefaultExportTarget(const QString &targetId);

    Q_INVOKABLE void checkWorkerStatus();
    Q_INVOKABLE void runWorkerSetup();
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void clearChordHistory();
    Q_INVOKABLE void previewNote(int pitch, int velocity = 100);
    Q_INVOKABLE void requestQuit();
    Q_INVOKABLE void forceQuit();

signals:
    void activeViewChanged();
    void splitViewChanged();
    void playingChanged();
    void recordingChanged();
    void busyChanged();
    void playheadChanged();
    void bpmChanged();
    void keySignatureChanged();
    void tuningChanged();
    void currentChordChanged();
    void currentDegreeChanged();
    void sourceNameChanged();
    void statusTextChanged();
    void errorMessageChanged();
    void workerStatusChanged();
    void reducedMotionChanged();
    void exportTargetsChanged();
    void dirtyChanged();
    void captureElapsedChanged();
    void liveNotesChanged();
    void midiStatusChanged();
    void synthStatusChanged();
    void liveTelemetryChanged();
    void chordHistoryChanged();
    void activeNotesChanged();
    void glitchPulse(const QString &reason);
    void quitConfirmationRequested();

private:
    void setStatusText(const QString &text);
    void setErrorMessage(const QString &text);
    void updateChordTelemetry();
    void updatePlaybackTelemetry(double seconds);
    void resetLiveTelemetry();
    void appendChordHistory(const QString &chord, const QString &degree, double timeSec, const QVector<int> &pitches);
    void triggerPulse(const QString &reason);
    void updateMirroredMidiNotes(double seconds);
    void stopMirroredMidiNotes();

    NoteModel m_noteModel;
    WorkerClient *m_worker = nullptr;
    ExportManager *m_exporter = nullptr;
    FilePicker *m_filePicker = nullptr;
    AudioCapture *m_audioCapture = nullptr;
    MidiEngine *m_midiEngine = nullptr;
    SynthPlayer *m_synthPlayer = nullptr;

    int m_activeView = PianoRoll;
    bool m_splitView = false;
    bool m_playing = false;
    bool m_recording = false;
    double m_playhead = 0.0;
    QVector<int> m_livePitches;
    QVector<int> m_audioLivePitches;
    QSet<QPair<int, int>> m_mirroredMidiNotes;
    QString m_keySignature = QStringLiteral("C maj");
    QString m_tuning = QStringLiteral("12-EDO");
    QString m_currentChord = QStringLiteral("---");
    QString m_currentDegree = QStringLiteral("--");
    double m_liveLevel = 0.0;
    QVariantList m_liveWaveform;
    QVariantList m_liveChroma;
    QString m_liveChord = QStringLiteral("---");
    QString m_liveDegree = QStringLiteral("--");
    QVariantList m_chordHistory;
    QString m_lastHistoryChord;
    QString m_sourceName = QStringLiteral("Untitled");
    QString m_statusText;
    QString m_errorMessage;
    bool m_workerReady = false;
    QStringList m_missingDependencies;
    bool m_reducedMotion = false;
    QString m_lastExportPath;
    QString m_pendingCaptureWav;
};
