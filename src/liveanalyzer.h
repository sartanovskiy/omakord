#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

#include <array>
#include <deque>
#include <vector>

class LiveAnalyzer : public QObject {
    Q_OBJECT

public:
    static constexpr int kDefaultSampleRate = 22050;
    static constexpr int kWindowSize = 2048;
    static constexpr int kHopSize = 1024;
    static constexpr int kWaveformBars = 48;
    static constexpr int kMinMidiPitch = 36; // C2
    static constexpr int kMaxMidiPitch = 83; // B5
    static constexpr int kPitchCount = kMaxMidiPitch - kMinMidiPitch + 1;

    explicit LiveAnalyzer(int sampleRate = kDefaultSampleRate, QObject *parent = nullptr);

    int sampleRate() const { return m_sampleRate; }
    void setSampleRate(int sampleRate);

    QString keySignature() const { return m_keySignature; }
    void setKeySignature(const QString &key);

    double level() const { return m_level; }
    QVariantList waveform() const { return m_waveform; }
    QVariantList chroma() const { return m_chroma; }
    QString chord() const { return m_chord; }
    QString degree() const { return m_degree; }
    QVector<int> activePitches() const { return m_activePitches; }

    void reset();
    void processPcmBytes(const QByteArray &pcmS16LE);
    void processPcmSamples(const float *samples, int count, int sampleRate = 0);
    void processPcmSamples(const QVector<float> &samples, int sampleRate = 0);
    void processPcmSamples(const QVector<qint16> &samples, int sampleRate = 0);

    static QString computeDegree(const QString &chordLabel,
                                 const QString &keySignature = QStringLiteral("C maj"));

signals:
    void telemetryUpdated();
    void chordDetected(const QString &chord, const QString &degree, const QVector<int> &pitches);

private:
    struct ChordCandidate {
        QString label = QStringLiteral("---");
        QVector<int> pitches;
    };

    void rebuildCoefficients();
    void analyzeWindow();
    ChordCandidate detectChordFromChroma(const std::array<double, 12> &normChroma) const;

    int m_sampleRate = kDefaultSampleRate;
    QString m_keySignature = QStringLiteral("C maj");

    std::array<double, kPitchCount> m_goertzelCoeffs{};
    std::array<double, kPitchCount> m_octaveWeights{};

    std::deque<float> m_ring;
    int m_hopAccum = 0;
    bool m_hasPendingByte = false;
    char m_pendingByte = 0;

    std::deque<ChordCandidate> m_smoothWindow;

    double m_level = 0.0;
    QVariantList m_waveform;
    QVariantList m_chroma;
    QString m_chord = QStringLiteral("---");
    QString m_degree = QStringLiteral("--");
    QVector<int> m_activePitches;
};
