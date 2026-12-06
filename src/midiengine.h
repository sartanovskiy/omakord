#pragma once

#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QVariantList>
#include <QVector>

struct _snd_seq;

class MidiEngine : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availabilityChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY availabilityChanged)
    Q_PROPERTY(QVariantList activePitchesVariant READ activePitchesVariant NOTIFY activePitchesChanged)

public:
    explicit MidiEngine(bool openHardware = true, QObject *parent = nullptr);
    ~MidiEngine() override;

    bool available() const { return m_available; }
    QString statusMessage() const { return m_statusMessage; }
    QString clientName() const { return QStringLiteral("Omakord"); }
    int clientId() const { return m_clientId; }
    int inPortId() const { return m_inPort; }
    int outPortId() const { return m_outPort; }

    QVector<int> activePitches() const;
    QVariantList activePitchesVariant() const;

    Q_INVOKABLE bool sendNoteOn(int pitch, int velocity = 100, int channel = 0);
    Q_INVOKABLE bool sendNoteOff(int pitch, int channel = 0);
    Q_INVOKABLE void sendAllNotesOff(int channel = -1);

    // Deterministic test hooks so unit tests verify live pitch tracking without hardware MIDI.
    void injectTestNoteOn(int pitch, int velocity = 100);
    void injectTestNoteOff(int pitch);
    void clearActivePitches();

signals:
    void availabilityChanged();
    void activePitchesChanged(const QVector<int> &pitches);
    void noteOn(int pitch, int velocity);
    void noteOff(int pitch);

private:
    void initAlsaSequencer();
    void shutdownAlsaSequencer();
    void drainIncomingEvents();
    void handleIncomingNoteOn(int pitch, int velocity);
    void handleIncomingNoteOff(int pitch);

    _snd_seq *m_seq = nullptr;
    int m_clientId = -1;
    int m_inPort = -1;
    int m_outPort = -1;
    bool m_available = false;
    QString m_statusMessage;
    QVector<QSocketNotifier *> m_notifiers;
    QSet<int> m_activePitches;
};
