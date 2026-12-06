#include "liveanalyzer.h"

#include <QHash>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSmootherFrames = 5;

const char *kNoteNames[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

struct ChordTemplate {
    const char *suffix;
    std::vector<int> intervals;
};

const std::vector<ChordTemplate> &chordTemplates() {
    static const std::vector<ChordTemplate> templates = {
        {"",     {0, 4, 7}},
        {"m",    {0, 3, 7}},
        {"7",    {0, 4, 7, 10}},
        {"maj7", {0, 4, 7, 11}},
        {"m7",   {0, 3, 7, 10}},
        {"sus2", {0, 2, 7}},
        {"sus4", {0, 5, 7}},
        {"dim",  {0, 3, 6}},
        {"aug",  {0, 4, 8}},
    };
    return templates;
}

int parsePitchClass(const QString &name) {
    if (name.isEmpty())
        return -1;
    static const QHash<QString, int> map = {
        {"C", 0},  {"B#", 0},
        {"C#", 1}, {"Db", 1},
        {"D", 2},
        {"D#", 3}, {"Eb", 3},
        {"E", 4},  {"Fb", 4},
        {"F", 5},  {"E#", 5},
        {"F#", 6}, {"Gb", 6},
        {"G", 7},
        {"G#", 8}, {"Ab", 8},
        {"A", 9},
        {"A#", 10}, {"Bb", 10},
        {"B", 11}, {"Cb", 11},
    };
    return map.value(name, -1);
}

QVariantList zeroList(int count) {
    QVariantList list;
    list.reserve(count);
    for (int i = 0; i < count; ++i)
        list.append(0.0);
    return list;
}

} // namespace

LiveAnalyzer::LiveAnalyzer(int sampleRate, QObject *parent)
    : QObject(parent),
      m_sampleRate(sampleRate > 0 ? sampleRate : kDefaultSampleRate),
      m_waveform(zeroList(kWaveformBars)),
      m_chroma(zeroList(12)) {
    rebuildCoefficients();
}

void LiveAnalyzer::setSampleRate(int sampleRate) {
    if (sampleRate <= 0 || sampleRate == m_sampleRate)
        return;
    m_sampleRate = sampleRate;
    rebuildCoefficients();
}

void LiveAnalyzer::setKeySignature(const QString &key) {
    if (key == m_keySignature)
        return;
    m_keySignature = key;
    const QString deg = computeDegree(m_chord, m_keySignature);
    if (deg != m_degree) {
        m_degree = deg;
        emit telemetryUpdated();
    }
}

void LiveAnalyzer::reset() {
    m_ring.clear();
    m_hopAccum = 0;
    m_hasPendingByte = false;
    m_pendingByte = 0;
    m_smoothWindow.clear();
    m_level = 0.0;
    m_waveform = zeroList(kWaveformBars);
    m_chroma = zeroList(12);
    m_chord = QStringLiteral("---");
    m_degree = QStringLiteral("--");
    m_activePitches.clear();
    emit telemetryUpdated();
}

void LiveAnalyzer::rebuildCoefficients() {
    for (int i = 0; i < kPitchCount; ++i) {
        const int midi = kMinMidiPitch + i;
        const double freq = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
        const double omega = 2.0 * kPi * freq / static_cast<double>(m_sampleRate);
        m_goertzelCoeffs[static_cast<size_t>(i)] = 2.0 * std::cos(omega);

        if (midi < 48)
            m_octaveWeights[static_cast<size_t>(i)] = 0.55;
        else if (midi < 60)
            m_octaveWeights[static_cast<size_t>(i)] = 0.85;
        else
            m_octaveWeights[static_cast<size_t>(i)] = 1.0;
    }
}

void LiveAnalyzer::processPcmBytes(const QByteArray &pcmS16LE) {
    if (pcmS16LE.isEmpty())
        return;

    QByteArray combined;
    const char *src = pcmS16LE.constData();
    int len = pcmS16LE.size();

    if (m_hasPendingByte) {
        combined.reserve(len + 1);
        combined.append(m_pendingByte);
        combined.append(pcmS16LE);
        m_hasPendingByte = false;
        src = combined.constData();
        len = combined.size();
    }

    if ((len & 1) != 0) {
        m_pendingByte = src[len - 1];
        m_hasPendingByte = true;
        --len;
    }

    const int sampleCount = len / 2;
    if (sampleCount <= 0)
        return;

    QVector<float> samples;
    samples.resize(sampleCount);
    const auto *raw = reinterpret_cast<const uchar *>(src);
    for (int i = 0; i < sampleCount; ++i) {
        const qint16 s = qFromLittleEndian<qint16>(raw + i * 2);
        samples[i] = static_cast<float>(s) / 32768.0f;
    }
    processPcmSamples(samples.constData(), samples.size(), 0);
}

void LiveAnalyzer::processPcmSamples(const QVector<float> &samples, int sampleRate) {
    processPcmSamples(samples.constData(), samples.size(), sampleRate);
}

void LiveAnalyzer::processPcmSamples(const QVector<qint16> &samples, int sampleRate) {
    QVector<float> converted;
    converted.resize(samples.size());
    for (int i = 0; i < samples.size(); ++i)
        converted[i] = static_cast<float>(samples[i]) / 32768.0f;
    processPcmSamples(converted.constData(), converted.size(), sampleRate);
}

void LiveAnalyzer::processPcmSamples(const float *samples, int count, int sampleRate) {
    if (!samples || count <= 0)
        return;
    if (sampleRate > 0 && sampleRate != m_sampleRate)
        setSampleRate(sampleRate);

    for (int i = 0; i < count; ++i) {
        m_ring.push_back(samples[i]);
        if (static_cast<int>(m_ring.size()) > kWindowSize)
            m_ring.pop_front();

        ++m_hopAccum;
        if (m_hopAccum >= kHopSize) {
            m_hopAccum = 0;
            analyzeWindow();
        }
    }
}

void LiveAnalyzer::analyzeWindow() {
    const int winN = static_cast<int>(m_ring.size());
    if (winN < kHopSize)
        return;

    // 1. RMS level & 48-bar peak waveform from the most recent hop (1024 samples).
    const int hopStart = winN - kHopSize;
    double sumSq = 0.0;
    for (int i = hopStart; i < winN; ++i) {
        const double x = static_cast<double>(m_ring[static_cast<size_t>(i)]);
        sumSq += x * x;
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(kHopSize));
    double rawLevel = 0.0;
    if (rms >= 1e-4) {
        const double db = 20.0 * std::log10(rms);
        rawLevel = std::clamp((db + 50.0) / 50.0, 0.0, 1.0);
    }
    if (rawLevel >= m_level) {
        m_level = rawLevel;
    } else {
        m_level = m_level * 0.65 + rawLevel * 0.35;
        if (rawLevel == 0.0 && m_level < 0.01)
            m_level = 0.0;
    }

    QVariantList wave;
    wave.reserve(kWaveformBars);
    for (int b = 0; b < kWaveformBars; ++b) {
        const int segStart = hopStart + (b * kHopSize) / kWaveformBars;
        const int segEnd = hopStart + ((b + 1) * kHopSize) / kWaveformBars;
        double peak = 0.0;
        for (int i = segStart; i < segEnd; ++i) {
            const double a = std::abs(static_cast<double>(m_ring[static_cast<size_t>(i)]));
            if (a > peak)
                peak = a;
        }
        wave.append(std::clamp(peak, 0.0, 1.0));
    }
    m_waveform = wave;

    // 2. 12-bin harmonic chromagram via Goertzel across octaves C2..B5 (MIDI 36..83).
    std::array<double, 12> rawChroma{};
    std::array<double, 12> normChroma{};

    if (rms >= 0.004) {
        std::vector<double> windowed(static_cast<size_t>(winN));
        const double denom = static_cast<double>(winN - 1);
        for (int i = 0; i < winN; ++i) {
            const double w = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) / denom));
            windowed[static_cast<size_t>(i)] = static_cast<double>(m_ring[static_cast<size_t>(i)]) * w;
        }

        const double normScale = static_cast<double>(winN) * 0.5;
        const double invNormSq = 1.0 / (normScale * normScale);

        for (int idx = 0; idx < kPitchCount; ++idx) {
            const double coeff = m_goertzelCoeffs[static_cast<size_t>(idx)];
            double s1 = 0.0;
            double s2 = 0.0;
            for (int n = 0; n < winN; ++n) {
                const double s0 = windowed[static_cast<size_t>(n)] + coeff * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            const double power = std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2);
            const double energy = power * invNormSq * m_octaveWeights[static_cast<size_t>(idx)];
            const int pc = (kMinMidiPitch + idx) % 12;
            rawChroma[static_cast<size_t>(pc)] += energy;
        }

        double maxEnergy = 0.0;
        for (double e : rawChroma) {
            if (e > maxEnergy)
                maxEnergy = e;
        }
        if (maxEnergy > 1e-9) {
            for (size_t pc = 0; pc < 12; ++pc)
                normChroma[pc] = std::clamp(rawChroma[pc] / maxEnergy, 0.0, 1.0);
        }
    }

    QVariantList chromaList;
    chromaList.reserve(12);
    for (size_t pc = 0; pc < 12; ++pc)
        chromaList.append(normChroma[pc]);
    m_chroma = chromaList;

    // 3. Chord recognition + temporal majority smoothing (~150-250ms).
    const ChordCandidate instant = (rms >= 0.004)
        ? detectChordFromChroma(normChroma)
        : ChordCandidate{};

    m_smoothWindow.push_back(instant);
    while (static_cast<int>(m_smoothWindow.size()) > kSmootherFrames)
        m_smoothWindow.pop_front();

    QHash<QString, int> counts;
    for (const auto &c : m_smoothWindow)
        counts[c.label] += 1;

    QString winnerLabel = m_chord;
    int bestCount = -1;
    // Iterate newest to oldest so ties favor the latest stable detection.
    for (auto it = m_smoothWindow.rbegin(); it != m_smoothWindow.rend(); ++it) {
        const int cnt = counts.value(it->label);
        if (cnt > bestCount) {
            bestCount = cnt;
            winnerLabel = it->label;
        }
    }

    QVector<int> winnerPitches;
    for (auto it = m_smoothWindow.rbegin(); it != m_smoothWindow.rend(); ++it) {
        if (it->label == winnerLabel) {
            winnerPitches = it->pitches;
            break;
        }
    }

    const QString prevChord = m_chord;
    m_chord = winnerLabel;
    m_degree = computeDegree(m_chord, m_keySignature);
    m_activePitches = winnerPitches;

    emit telemetryUpdated();
    if (m_chord != prevChord)
        emit chordDetected(m_chord, m_degree, m_activePitches);
}

LiveAnalyzer::ChordCandidate LiveAnalyzer::detectChordFromChroma(const std::array<double, 12> &normChroma) const {
    double chromaNormSq = 0.0;
    for (double v : normChroma)
        chromaNormSq += v * v;
    const double chromaNorm = std::sqrt(chromaNormSq);
    if (chromaNorm < 1e-6)
        return {};

    double bestScore = 0.0;
    int bestRoot = -1;
    const ChordTemplate *bestTemplate = nullptr;

    for (int root = 0; root < 12; ++root) {
        if (normChroma[static_cast<size_t>(root)] < 0.25)
            continue;
        for (const auto &tmpl : chordTemplates()) {
            double dot = 0.0;
            for (int iv : tmpl.intervals)
                dot += normChroma[static_cast<size_t>((root + iv) % 12)];
            const double tmplNorm = std::sqrt(static_cast<double>(tmpl.intervals.size()));
            const double cosine = dot / (chromaNorm * tmplNorm);
            // Tiny tie-breaker favoring root prominence when cosine scores are nearly identical.
            const double score = cosine + 0.015 * normChroma[static_cast<size_t>(root)];
            if (score > bestScore) {
                bestScore = score;
                bestRoot = root;
                bestTemplate = &tmpl;
            }
        }
    }

    // Require clear harmonic triad/seventh correlation (reject single sine tones ~0.58).
    if (!bestTemplate || bestRoot < 0 || bestScore < 0.65)
        return {};

    ChordCandidate out;
    out.label = QString::fromLatin1(kNoteNames[bestRoot]) + QString::fromLatin1(bestTemplate->suffix);
    out.pitches.reserve(static_cast<int>(bestTemplate->intervals.size()));
    for (int iv : bestTemplate->intervals)
        out.pitches.append(60 + bestRoot + iv);
    return out;
}

QString LiveAnalyzer::computeDegree(const QString &chordLabel, const QString &keySignature) {
    if (chordLabel.isEmpty() || chordLabel == QLatin1String("---"))
        return QStringLiteral("--");

    QString root = chordLabel.left(1);
    if (chordLabel.size() > 1 && (chordLabel[1] == '#' || chordLabel[1] == 'b'))
        root = chordLabel.left(2);
    const int chordPc = parsePitchClass(root);
    if (chordPc < 0)
        return QStringLiteral("--");

    const QString quality = chordLabel.mid(root.size());
    const bool isDim = quality.startsWith(QStringLiteral("dim"));
    const bool isMinor = !isDim
                         && quality.startsWith(QLatin1Char('m'))
                         && !quality.startsWith(QStringLiteral("maj"));

    int keyPc = 0; // C default
    const QStringList keyParts = keySignature.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (!keyParts.isEmpty()) {
        const int parsed = parsePitchClass(keyParts.first());
        if (parsed >= 0)
            keyPc = parsed;
    }

    const int interval = (chordPc - keyPc + 12) % 12;
    static const char *kRoman[12] = {
        "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII"
    };
    QString numeral = QString::fromLatin1(kRoman[interval]);
    if (isMinor || isDim) {
        // Keep leading accidental lowercase too (e.g. biii) and lowercase roman letters.
        numeral = numeral.toLower();
    }
    if (isDim)
        numeral += QStringLiteral("°");
    return numeral;
}
