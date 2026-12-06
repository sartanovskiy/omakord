#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

struct MidiNote {
    int pitch = 60;
    double start = 0.0;
    double end = 0.5;
    int velocity = 100;
    int channel = 0;

    bool operator==(const MidiNote &other) const {
        return pitch == other.pitch
            && qFuzzyCompare(start + 1.0, other.start + 1.0)
            && qFuzzyCompare(end + 1.0, other.end + 1.0)
            && velocity == other.velocity
            && channel == other.channel;
    }
};

class NoteModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(double duration READ duration NOTIFY changed)
    Q_PROPERTY(double bpm READ bpm WRITE setBpm NOTIFY bpmChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)

public:
    enum Roles {
        PitchRole = Qt::UserRole + 1,
        StartRole,
        EndRole,
        VelocityRole,
        ChannelRole,
        NoteNameRole,
    };

    explicit NoteModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_notes.size(); }
    double duration() const;
    double bpm() const { return m_bpm; }
    void setBpm(double bpm);

    bool canUndo() const { return !m_undoStack.isEmpty(); }
    bool canRedo() const { return !m_redoStack.isEmpty(); }
    bool dirty() const { return m_dirty; }

    const QVector<MidiNote> &notes() const { return m_notes; }
    Q_INVOKABLE QVariantMap noteAt(int index) const;
    Q_INVOKABLE QVariantList notesList() const;

    Q_INVOKABLE void addNote(int pitch, double start, double end, int velocity = 100, int channel = 0);
    Q_INVOKABLE void removeNote(int index);
    Q_INVOKABLE void updateNote(int index, int pitch, double start, double end, int velocity, int channel = 0);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    void setNotes(const QVector<MidiNote> &notes, bool pushUndo = true, bool markAsDirty = true);
    void markClean();

    QByteArray toMidiBytes(int ticksPerQuarter = 480) const;
    bool saveMidiAtomic(const QString &path, QString *errorOut = nullptr, int ticksPerQuarter = 480);
    bool loadMidiFile(const QString &path, QString *errorOut = nullptr);
    bool loadMidiBytes(const QByteArray &data, QString *errorOut = nullptr);

    static QString pitchToName(int pitch);
    static QString detectChordFromPitches(const QVector<int> &pitches);

signals:
    void changed();
    void bpmChanged();
    void historyChanged();
    void dirtyChanged();

private:
    void pushUndoSnapshot();
    void setDirty(bool dirty);

    QVector<MidiNote> m_notes;
    QVector<QVector<MidiNote>> m_undoStack;
    QVector<QVector<MidiNote>> m_redoStack;
    double m_bpm = 120.0;
    bool m_dirty = false;
};
