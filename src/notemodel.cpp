#include "notemodel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QQueue>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

void appendUint16BE(QByteArray &out, uint16_t v) {
    out.append(static_cast<char>((v >> 8) & 0xFF));
    out.append(static_cast<char>(v & 0xFF));
}

void appendUint32BE(QByteArray &out, uint32_t v) {
    out.append(static_cast<char>((v >> 24) & 0xFF));
    out.append(static_cast<char>((v >> 16) & 0xFF));
    out.append(static_cast<char>((v >> 8) & 0xFF));
    out.append(static_cast<char>(v & 0xFF));
}

void appendVlq(QByteArray &out, uint32_t value) {
    uint8_t buffer[5];
    int count = 0;
    buffer[count++] = static_cast<uint8_t>(value & 0x7F);
    while ((value >>= 7) > 0) {
        buffer[count++] = static_cast<uint8_t>((value & 0x7F) | 0x80);
    }
    for (int i = count - 1; i >= 0; --i) {
        out.append(static_cast<char>(buffer[i]));
    }
}

bool readUint16BE(const QByteArray &data, int &pos, uint16_t &out) {
    if (pos + 2 > data.size())
        return false;
    const auto *p = reinterpret_cast<const uint8_t *>(data.constData() + pos);
    out = static_cast<uint16_t>((p[0] << 8) | p[1]);
    pos += 2;
    return true;
}

bool readUint32BE(const QByteArray &data, int &pos, uint32_t &out) {
    if (pos + 4 > data.size())
        return false;
    const auto *p = reinterpret_cast<const uint8_t *>(data.constData() + pos);
    out = (static_cast<uint32_t>(p[0]) << 24)
        | (static_cast<uint32_t>(p[1]) << 16)
        | (static_cast<uint32_t>(p[2]) << 8)
        | static_cast<uint32_t>(p[3]);
    pos += 4;
    return true;
}

bool readVlq(const QByteArray &data, int &pos, int end, uint32_t &out) {
    out = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= end)
            return false;
        const uint8_t byte = static_cast<uint8_t>(data[pos++]);
        out = (out << 7) | (byte & 0x7F);
        if ((byte & 0x80) == 0)
            return true;
    }
    return false;
}

struct TempoPoint {
    uint64_t tick = 0;
    uint32_t usPerQuarter = 500000;
};

double ticksToSeconds(uint64_t tick, uint16_t tpq, const QVector<TempoPoint> &tempoMap) {
    double seconds = 0.0;
    uint64_t prevTick = 0;
    uint32_t currentUs = 500000;
    for (const auto &tp : tempoMap) {
        if (tp.tick >= tick)
            break;
        if (tp.tick > prevTick) {
            seconds += (static_cast<double>(tp.tick - prevTick) / tpq) * (currentUs / 1e6);
            prevTick = tp.tick;
        }
        currentUs = tp.usPerQuarter;
    }
    if (tick > prevTick) {
        seconds += (static_cast<double>(tick - prevTick) / tpq) * (currentUs / 1e6);
    }
    return seconds;
}

MidiNote sanitizeNote(int pitch, double start, double end, int velocity, int channel) {
    MidiNote n;
    n.pitch = qBound(0, pitch, 127);
    n.start = std::max(0.0, start);
    n.end = std::max(n.start + 0.02, end);
    n.velocity = qBound(1, velocity, 127);
    n.channel = qBound(0, channel, 15);
    return n;
}

} // namespace

NoteModel::NoteModel(QObject *parent) : QAbstractListModel(parent) {}

int NoteModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_notes.size();
}

QVariant NoteModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_notes.size())
        return {};
    const MidiNote &n = m_notes.at(index.row());
    switch (role) {
    case PitchRole: return n.pitch;
    case StartRole: return n.start;
    case EndRole: return n.end;
    case VelocityRole: return n.velocity;
    case ChannelRole: return n.channel;
    case NoteNameRole: return pitchToName(n.pitch);
    default: return {};
    }
}

QHash<int, QByteArray> NoteModel::roleNames() const {
    return {
        {PitchRole, "pitch"},
        {StartRole, "start"},
        {EndRole, "end"},
        {VelocityRole, "velocity"},
        {ChannelRole, "channel"},
        {NoteNameRole, "noteName"},
    };
}

double NoteModel::duration() const {
    double maxEnd = 0.0;
    for (const auto &n : m_notes) {
        if (n.end > maxEnd)
            maxEnd = n.end;
    }
    return maxEnd;
}

void NoteModel::setBpm(double bpm) {
    const double clamped = qBound(20.0, bpm, 300.0);
    if (qFuzzyCompare(clamped, m_bpm))
        return;
    m_bpm = clamped;
    emit bpmChanged();
}

QVariantMap NoteModel::noteAt(int index) const {
    if (index < 0 || index >= m_notes.size())
        return {};
    const auto &n = m_notes.at(index);
    return {
        {"pitch", n.pitch},
        {"start", n.start},
        {"end", n.end},
        {"velocity", n.velocity},
        {"channel", n.channel},
        {"noteName", pitchToName(n.pitch)},
    };
}

QVariantList NoteModel::notesList() const {
    QVariantList list;
    list.reserve(m_notes.size());
    for (int i = 0; i < m_notes.size(); ++i)
        list.append(noteAt(i));
    return list;
}

void NoteModel::pushUndoSnapshot() {
    m_undoStack.append(m_notes);
    if (m_undoStack.size() > 100)
        m_undoStack.removeFirst();
    m_redoStack.clear();
    emit historyChanged();
}

void NoteModel::setDirty(bool dirty) {
    if (m_dirty == dirty)
        return;
    m_dirty = dirty;
    emit dirtyChanged();
}

void NoteModel::addNote(int pitch, double start, double end, int velocity, int channel) {
    pushUndoSnapshot();
    const MidiNote note = sanitizeNote(pitch, start, end, velocity, channel);
    beginResetModel();
    m_notes.append(note);
    std::sort(m_notes.begin(), m_notes.end(), [](const MidiNote &a, const MidiNote &b) {
        if (!qFuzzyCompare(a.start + 1.0, b.start + 1.0))
            return a.start < b.start;
        return a.pitch < b.pitch;
    });
    endResetModel();
    setDirty(true);
    emit changed();
}

void NoteModel::removeNote(int index) {
    if (index < 0 || index >= m_notes.size())
        return;
    pushUndoSnapshot();
    beginRemoveRows(QModelIndex(), index, index);
    m_notes.removeAt(index);
    endRemoveRows();
    setDirty(true);
    emit changed();
}

void NoteModel::updateNote(int index, int pitch, double start, double end, int velocity, int channel) {
    if (index < 0 || index >= m_notes.size())
        return;
    pushUndoSnapshot();
    m_notes[index] = sanitizeNote(pitch, start, end, velocity, channel);
    const QModelIndex idx = createIndex(index, 0);
    emit dataChanged(idx, idx);
    setDirty(true);
    emit changed();
}

void NoteModel::clear() {
    if (m_notes.isEmpty())
        return;
    pushUndoSnapshot();
    beginResetModel();
    m_notes.clear();
    endResetModel();
    setDirty(true);
    emit changed();
}

void NoteModel::setNotes(const QVector<MidiNote> &notes, bool pushUndo, bool markAsDirty) {
    if (pushUndo)
        pushUndoSnapshot();
    else {
        m_undoStack.clear();
        m_redoStack.clear();
        emit historyChanged();
    }
    beginResetModel();
    m_notes.clear();
    m_notes.reserve(notes.size());
    for (const auto &n : notes)
        m_notes.append(sanitizeNote(n.pitch, n.start, n.end, n.velocity, n.channel));
    std::sort(m_notes.begin(), m_notes.end(), [](const MidiNote &a, const MidiNote &b) {
        if (!qFuzzyCompare(a.start + 1.0, b.start + 1.0))
            return a.start < b.start;
        return a.pitch < b.pitch;
    });
    endResetModel();
    setDirty(markAsDirty);
    emit changed();
}

void NoteModel::undo() {
    if (m_undoStack.isEmpty())
        return;
    m_redoStack.append(m_notes);
    beginResetModel();
    m_notes = m_undoStack.takeLast();
    endResetModel();
    setDirty(true);
    emit historyChanged();
    emit changed();
}

void NoteModel::redo() {
    if (m_redoStack.isEmpty())
        return;
    m_undoStack.append(m_notes);
    beginResetModel();
    m_notes = m_redoStack.takeLast();
    endResetModel();
    setDirty(true);
    emit historyChanged();
    emit changed();
}

void NoteModel::markClean() {
    setDirty(false);
}

QByteArray NoteModel::toMidiBytes(int ticksPerQuarter) const {
    const uint16_t tpq = static_cast<uint16_t>(qBound(24, ticksPerQuarter, 1920));
    const double ticksPerSecond = (m_bpm / 60.0) * tpq;
    const uint32_t usPerQuarter = static_cast<uint32_t>(std::llround(60000000.0 / m_bpm));

    struct RawEvent {
        uint64_t tick;
        int order; // 0 = tempo, 1 = note-off, 2 = note-on
        QByteArray bytes;
    };

    QVector<RawEvent> events;
    events.reserve(m_notes.size() * 2 + 1);

    // Tempo meta-event at tick 0.
    QByteArray tempoBytes;
    tempoBytes.append(static_cast<char>(0xFF));
    tempoBytes.append(static_cast<char>(0x51));
    tempoBytes.append(static_cast<char>(0x03));
    tempoBytes.append(static_cast<char>((usPerQuarter >> 16) & 0xFF));
    tempoBytes.append(static_cast<char>((usPerQuarter >> 8) & 0xFF));
    tempoBytes.append(static_cast<char>(usPerQuarter & 0xFF));
    events.append({0, 0, tempoBytes});

    for (const auto &n : m_notes) {
        const uint64_t startTick = static_cast<uint64_t>(std::max<long long>(0, std::llround(n.start * ticksPerSecond)));
        const uint64_t endTick = std::max<uint64_t>(
            startTick + 1,
            static_cast<uint64_t>(std::max<long long>(1, std::llround(n.end * ticksPerSecond))));
        const uint8_t ch = static_cast<uint8_t>(n.channel & 0x0F);
        const uint8_t pitch = static_cast<uint8_t>(n.pitch & 0x7F);
        const uint8_t vel = static_cast<uint8_t>(qBound(1, n.velocity, 127));

        QByteArray onBytes;
        onBytes.append(static_cast<char>(0x90 | ch));
        onBytes.append(static_cast<char>(pitch));
        onBytes.append(static_cast<char>(vel));
        events.append({startTick, 2, onBytes});

        QByteArray offBytes;
        offBytes.append(static_cast<char>(0x80 | ch));
        offBytes.append(static_cast<char>(pitch));
        offBytes.append(static_cast<char>(0x00));
        events.append({endTick, 1, offBytes});
    }

    std::stable_sort(events.begin(), events.end(), [](const RawEvent &a, const RawEvent &b) {
        if (a.tick != b.tick)
            return a.tick < b.tick;
        return a.order < b.order;
    });

    QByteArray track;
    uint64_t lastTick = 0;
    for (const auto &ev : events) {
        const uint32_t delta = static_cast<uint32_t>(ev.tick - lastTick);
        appendVlq(track, delta);
        track.append(ev.bytes);
        lastTick = ev.tick;
    }
    // End of track meta-event.
    appendVlq(track, 0);
    track.append(static_cast<char>(0xFF));
    track.append(static_cast<char>(0x2F));
    track.append(static_cast<char>(0x00));

    QByteArray out;
    out.append("MThd", 4);
    appendUint32BE(out, 6);
    appendUint16BE(out, 0); // SMF Type-0
    appendUint16BE(out, 1); // 1 track
    appendUint16BE(out, tpq);

    out.append("MTrk", 4);
    appendUint32BE(out, static_cast<uint32_t>(track.size()));
    out.append(track);
    return out;
}

bool NoteModel::saveMidiAtomic(const QString &path, QString *errorOut, int ticksPerQuarter) {
    if (path.isEmpty()) {
        if (errorOut)
            *errorOut = tr("Destination MIDI path is empty.");
        return false;
    }
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        if (errorOut)
            *errorOut = tr("Could not create directory: %1").arg(info.absolutePath());
        return false;
    }

    // QSaveFile writes to a temporary file beside the target and atomically
    // renames it into place on commit().
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut)
            *errorOut = tr("Could not open %1 for writing: %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray bytes = toMidiBytes(ticksPerQuarter);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        if (errorOut)
            *errorOut = tr("Failed writing MIDI bytes to %1").arg(path);
        return false;
    }
    if (!file.commit()) {
        if (errorOut)
            *errorOut = tr("Failed committing MIDI file %1: %2").arg(path, file.errorString());
        return false;
    }
    markClean();
    return true;
}

bool NoteModel::loadMidiFile(const QString &path, QString *errorOut) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut)
            *errorOut = tr("Could not open MIDI file %1: %2").arg(path, file.errorString());
        return false;
    }
    return loadMidiBytes(file.readAll(), errorOut);
}

bool NoteModel::loadMidiBytes(const QByteArray &data, QString *errorOut) {
    if (data.size() < 14 || data.left(4) != "MThd") {
        if (errorOut)
            *errorOut = tr("Invalid MIDI file: missing MThd header.");
        return false;
    }

    int pos = 4;
    uint32_t headerLen = 0;
    uint16_t format = 0, numTracks = 0, division = 0;
    if (!readUint32BE(data, pos, headerLen) || headerLen < 6
        || !readUint16BE(data, pos, format)
        || !readUint16BE(data, pos, numTracks)
        || !readUint16BE(data, pos, division)) {
        if (errorOut)
            *errorOut = tr("Invalid MIDI header chunk.");
        return false;
    }
    if ((division & 0x8000) != 0 || division == 0) {
        if (errorOut)
            *errorOut = tr("Unsupported SMPTE MIDI time division.");
        return false;
    }
    pos = 8 + static_cast<int>(headerLen);

    struct TickNote {
        int pitch;
        int velocity;
        int channel;
        uint64_t startTick;
        uint64_t endTick;
    };

    QVector<TempoPoint> tempoMap;
    QVector<TickNote> tickNotes;

    for (uint16_t t = 0; t < numTracks && pos + 8 <= data.size(); ++t) {
        const QByteArray chunkId = data.mid(pos, 4);
        pos += 4;
        uint32_t chunkLen = 0;
        if (!readUint32BE(data, pos, chunkLen))
            break;
        const int chunkEnd = std::min(static_cast<int>(data.size()), pos + static_cast<int>(chunkLen));
        if (chunkId != "MTrk") {
            pos = chunkEnd;
            continue;
        }

        uint64_t absTick = 0;
        uint8_t runningStatus = 0;
        QHash<int, QQueue<QPair<uint64_t, int>>> activeNotes; // key = (ch << 8) | pitch -> (startTick, velocity)

        while (pos < chunkEnd) {
            uint32_t delta = 0;
            if (!readVlq(data, pos, chunkEnd, delta))
                break;
            absTick += delta;
            if (pos >= chunkEnd)
                break;

            uint8_t status = static_cast<uint8_t>(data[pos]);
            if (status >= 0x80) {
                ++pos;
                if (status < 0xF0)
                    runningStatus = status;
            } else {
                if (runningStatus == 0)
                    break;
                status = runningStatus;
            }

            if (status == 0xFF) {
                if (pos >= chunkEnd)
                    break;
                const uint8_t metaType = static_cast<uint8_t>(data[pos++]);
                uint32_t len = 0;
                if (!readVlq(data, pos, chunkEnd, len))
                    break;
                if (metaType == 0x51 && len == 3 && pos + 3 <= chunkEnd) {
                    const auto *p = reinterpret_cast<const uint8_t *>(data.constData() + pos);
                    const uint32_t us = (static_cast<uint32_t>(p[0]) << 16)
                                      | (static_cast<uint32_t>(p[1]) << 8)
                                      | static_cast<uint32_t>(p[2]);
                    if (us > 0)
                        tempoMap.append({absTick, us});
                }
                pos = std::min(chunkEnd, pos + static_cast<int>(len));
            } else if (status == 0xF0 || status == 0xF7) {
                uint32_t len = 0;
                if (!readVlq(data, pos, chunkEnd, len))
                    break;
                pos = std::min(chunkEnd, pos + static_cast<int>(len));
            } else {
                const uint8_t type = status & 0xF0;
                const int channel = status & 0x0F;
                if (type == 0xC0 || type == 0xD0) {
                    if (pos + 1 > chunkEnd)
                        break;
                    ++pos;
                } else {
                    if (pos + 2 > chunkEnd)
                        break;
                    const uint8_t d1 = static_cast<uint8_t>(data[pos++]) & 0x7F;
                    const uint8_t d2 = static_cast<uint8_t>(data[pos++]) & 0x7F;
                    const int key = (channel << 8) | d1;
                    if (type == 0x90 && d2 > 0) {
                        activeNotes[key].enqueue({absTick, d2});
                    } else if (type == 0x80 || (type == 0x90 && d2 == 0)) {
                        if (activeNotes.contains(key) && !activeNotes[key].isEmpty()) {
                            const auto started = activeNotes[key].dequeue();
                            tickNotes.append({static_cast<int>(d1), started.second, channel,
                                              started.first, std::max(started.first + 1, absTick)});
                        }
                    }
                }
            }
        }
        pos = chunkEnd;
    }

    std::stable_sort(tempoMap.begin(), tempoMap.end(), [](const TempoPoint &a, const TempoPoint &b) {
        return a.tick < b.tick;
    });

    if (!tempoMap.isEmpty()) {
        setBpm(60000000.0 / static_cast<double>(tempoMap.first().usPerQuarter));
    }

    QVector<MidiNote> parsed;
    parsed.reserve(tickNotes.size());
    for (const auto &tn : tickNotes) {
        MidiNote n;
        n.pitch = tn.pitch;
        n.velocity = tn.velocity;
        n.channel = tn.channel;
        n.start = ticksToSeconds(tn.startTick, division, tempoMap);
        n.end = std::max(n.start + 0.02, ticksToSeconds(tn.endTick, division, tempoMap));
        parsed.append(n);
    }

    setNotes(parsed, /*pushUndo=*/false, /*markAsDirty=*/false);
    return true;
}

QString NoteModel::pitchToName(int pitch) {
    static const char *names[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int clamped = qBound(0, pitch, 127);
    const int octave = (clamped / 12) - 1;
    return QString::fromLatin1(names[clamped % 12]) + QString::number(octave);
}

QString NoteModel::detectChordFromPitches(const QVector<int> &pitches) {
    if (pitches.isEmpty())
        return QStringLiteral("---");

    static const char *names[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };

    QVector<int> sorted = pitches;
    std::sort(sorted.begin(), sorted.end());
    QSet<int> pcs;
    for (int p : sorted)
        pcs.insert(((p % 12) + 12) % 12);

    if (pcs.size() == 1)
        return QString::fromLatin1(names[*pcs.begin()]);

    struct Pattern {
        const char *suffix;
        QVector<int> intervals;
    };
    static const QVector<Pattern> patterns = {
        {"maj7", {0, 4, 7, 11}},
        {"m7",   {0, 3, 7, 10}},
        {"7",    {0, 4, 7, 10}},
        {"dim7", {0, 3, 6, 9}},
        {"m7b5", {0, 3, 6, 10}},
        {"",     {0, 4, 7}},
        {"m",    {0, 3, 7}},
        {"dim",  {0, 3, 6}},
        {"aug",  {0, 4, 8}},
        {"sus4", {0, 5, 7}},
        {"sus2", {0, 2, 7}},
        {"5",    {0, 7}},
    };

    const int bassPc = ((sorted.first() % 12) + 12) % 12;
    // Prefer matching with bass note as root first, then any present pitch class.
    QVector<int> roots{bassPc};
    for (int pc : pcs)
        if (pc != bassPc)
            roots.append(pc);

    for (const auto &pat : patterns) {
        for (int root : roots) {
            bool allPresent = true;
            for (int iv : pat.intervals) {
                if (!pcs.contains((root + iv) % 12)) {
                    allPresent = false;
                    break;
                }
            }
            if (allPresent) {
                QString label = QString::fromLatin1(names[root]) + QString::fromLatin1(pat.suffix);
                if (root != bassPc && pat.intervals.size() >= 3)
                    label += QStringLiteral("/") + QString::fromLatin1(names[bassPc]);
                return label;
            }
        }
    }

    return QString::fromLatin1(names[bassPc]);
}
