#include "midiengine.h"

#include <alsa/asoundlib.h>
#include <algorithm>
#include <cerrno>
#include <poll.h>

MidiEngine::MidiEngine(bool openHardware, QObject *parent)
    : QObject(parent) {
    if (openHardware) {
        initAlsaSequencer();
    } else {
        m_available = false;
        m_statusMessage = tr("ALSA MIDI disabled (offline mode)");
    }
}

MidiEngine::~MidiEngine() {
    shutdownAlsaSequencer();
}

void MidiEngine::initAlsaSequencer() {
    int err = snd_seq_open(&m_seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK);
    if (err < 0 || !m_seq) {
        m_seq = nullptr;
        m_available = false;
        m_statusMessage = tr("ALSA sequencer unavailable (%1)").arg(QString::fromLocal8Bit(snd_strerror(err)));
        return;
    }

    snd_seq_set_client_name(m_seq, "Omakord");
    m_clientId = snd_seq_client_id(m_seq);

    m_inPort = snd_seq_create_simple_port(
        m_seq,
        "Omakord In",
        SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE
            | SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (m_inPort < 0) {
        const int portErr = m_inPort;
        shutdownAlsaSequencer();
        m_statusMessage = tr("Failed to create MIDI In port (%1)").arg(QString::fromLocal8Bit(snd_strerror(portErr)));
        return;
    }

    m_outPort = snd_seq_create_simple_port(
        m_seq,
        "Omakord Out",
        SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (m_outPort < 0) {
        const int portErr = m_outPort;
        shutdownAlsaSequencer();
        m_statusMessage = tr("Failed to create MIDI Out port (%1)").arg(QString::fromLocal8Bit(snd_strerror(portErr)));
        return;
    }

    const int npfds = snd_seq_poll_descriptors_count(m_seq, POLLIN);
    if (npfds > 0) {
        QVector<struct pollfd> pfds(npfds);
        const int count = snd_seq_poll_descriptors(m_seq, pfds.data(), static_cast<unsigned int>(npfds), POLLIN);
        for (int i = 0; i < count; ++i) {
            auto *notifier = new QSocketNotifier(pfds[i].fd, QSocketNotifier::Read, this);
            connect(notifier, &QSocketNotifier::activated, this, [this](QSocketDescriptor) {
                drainIncomingEvents();
            });
            m_notifiers.append(notifier);
        }
    }

    m_available = true;
    m_statusMessage = tr("MIDI ready (%1:%2 / %1:%3)").arg(m_clientId).arg(m_inPort).arg(m_outPort);
}

void MidiEngine::shutdownAlsaSequencer() {
    for (QSocketNotifier *notifier : m_notifiers) {
        notifier->setEnabled(false);
        delete notifier;
    }
    m_notifiers.clear();

    if (m_seq) {
        snd_seq_close(m_seq);
        m_seq = nullptr;
    }
    m_clientId = -1;
    m_inPort = -1;
    m_outPort = -1;
    m_available = false;
}

void MidiEngine::drainIncomingEvents() {
    if (!m_seq)
        return;

    snd_seq_event_t *ev = nullptr;
    while (true) {
        const int rc = snd_seq_event_input(m_seq, &ev);
        if (rc < 0) {
            if (rc == -EAGAIN || rc == -ENOSPC)
                break;
            break;
        }
        if (!ev)
            break;

        switch (ev->type) {
        case SND_SEQ_EVENT_NOTEON:
            if (ev->data.note.velocity > 0)
                handleIncomingNoteOn(ev->data.note.note, ev->data.note.velocity);
            else
                handleIncomingNoteOff(ev->data.note.note);
            break;
        case SND_SEQ_EVENT_NOTEOFF:
            handleIncomingNoteOff(ev->data.note.note);
            break;
        case SND_SEQ_EVENT_CONTROLLER:
            // CC 120 (All Sound Off) and CC 123 (All Notes Off) clear held notes.
            if (ev->data.control.param == 120 || ev->data.control.param == 123)
                clearActivePitches();
            break;
        default:
            break;
        }
    }
}

void MidiEngine::handleIncomingNoteOn(int pitch, int velocity) {
    const int clampedPitch = qBound(0, pitch, 127);
    const int clampedVel = qBound(1, velocity, 127);
    m_activePitches.insert(clampedPitch);
    emit noteOn(clampedPitch, clampedVel);
    emit activePitchesChanged(activePitches());
}

void MidiEngine::handleIncomingNoteOff(int pitch) {
    const int clampedPitch = qBound(0, pitch, 127);
    const bool removed = m_activePitches.remove(clampedPitch);
    emit noteOff(clampedPitch);
    if (removed)
        emit activePitchesChanged(activePitches());
}

QVector<int> MidiEngine::activePitches() const {
    QVector<int> sorted(m_activePitches.cbegin(), m_activePitches.cend());
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

QVariantList MidiEngine::activePitchesVariant() const {
    QVariantList list;
    const QVector<int> sorted = activePitches();
    list.reserve(sorted.size());
    for (int p : sorted)
        list.append(p);
    return list;
}

bool MidiEngine::sendNoteOn(int pitch, int velocity, int channel) {
    if (!m_available || !m_seq || m_outPort < 0)
        return false;

    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, m_outPort);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_noteon(&ev,
                          static_cast<unsigned char>(qBound(0, channel, 15)),
                          static_cast<unsigned char>(qBound(0, pitch, 127)),
                          static_cast<unsigned char>(qBound(1, velocity, 127)));
    return snd_seq_event_output_direct(m_seq, &ev) >= 0;
}

bool MidiEngine::sendNoteOff(int pitch, int channel) {
    if (!m_available || !m_seq || m_outPort < 0)
        return false;

    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, m_outPort);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_noteoff(&ev,
                           static_cast<unsigned char>(qBound(0, channel, 15)),
                           static_cast<unsigned char>(qBound(0, pitch, 127)),
                           0);
    return snd_seq_event_output_direct(m_seq, &ev) >= 0;
}

void MidiEngine::sendAllNotesOff(int channel) {
    if (!m_available || !m_seq || m_outPort < 0)
        return;

    const int first = (channel >= 0 && channel <= 15) ? channel : 0;
    const int last = (channel >= 0 && channel <= 15) ? channel : 15;
    for (int ch = first; ch <= last; ++ch) {
        snd_seq_event_t ev;
        snd_seq_ev_clear(&ev);
        snd_seq_ev_set_source(&ev, m_outPort);
        snd_seq_ev_set_subs(&ev);
        snd_seq_ev_set_direct(&ev);
        snd_seq_ev_set_controller(&ev, static_cast<unsigned char>(ch), 123, 0);
        snd_seq_event_output_direct(m_seq, &ev);
    }
}

void MidiEngine::injectTestNoteOn(int pitch, int velocity) {
    handleIncomingNoteOn(pitch, velocity);
}

void MidiEngine::injectTestNoteOff(int pitch) {
    handleIncomingNoteOff(pitch);
}

void MidiEngine::clearActivePitches() {
    if (m_activePitches.isEmpty())
        return;
    m_activePitches.clear();
    emit activePitchesChanged({});
}
