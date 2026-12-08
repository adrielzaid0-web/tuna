// Motor de detección de tonalidad. C++17 puro, sin dependencias.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace keydet
{
enum class Kind { Nothing, Atonal, Notes, Key };

struct Candidate
{
    int root = 0;           // 0 = C ... 11 = B
    bool minor = false;
    double score = -1.0;    // correlación con el perfil
};

struct Result
{
    Kind kind = Kind::Nothing;
    std::array<double, 12> chroma {};    // normalizado: el máximo vale 1
    std::array<Candidate, 3> best {};    // válido si kind == Key
    std::vector<int> notes;              // válido si kind == Notes (de más a menos fuerte)
    double confidence = 0.0;             // 0..1, orientativa
    double tuningCents = 0.0;            // desviación respecto a A = 440 Hz
};

namespace detail
{
constexpr double pi = 3.14159265358979323846;

inline void fft (std::vector<std::complex<double>>& a)
{
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * pi / (double) len;
        const std::complex<double> step (std::cos (ang), std::sin (ang));
        for (std::size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k];
                const auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}

// Filtro pasa-bajos (sinc con ventana) + reducción de frecuencia de muestreo.
inline std::vector<float> decimate (const float* x, std::size_t n, int factor)
{
    if (factor <= 1) return std::vector<float> (x, x + n);

    const int half = 16 * factor;
    std::vector<double> h ((std::size_t) (2 * half + 1));
    const double fc = 0.45 / factor;
    double sum = 0.0;
    for (int i = -half; i <= half; ++i)
    {
        const double s = i == 0 ? 2.0 * fc : std::sin (2.0 * pi * fc * i) / (pi * i);
        const double w = 0.5 + 0.5 * std::cos (pi * i / (half + 1));
        h[(std::size_t) (i + half)] = s * w;
        sum += s * w;
    }

    std::vector<float> out (n / (std::size_t) factor);
    for (std::size_t m = 0; m < out.size(); ++m)
    {
        const long long c = (long long) m * factor;
        double acc = 0.0;
        for (int i = -half; i <= half; ++i)
        {
            const long long k = c + i;
            if (k >= 0 && k < (long long) n) acc += x[k] * h[(std::size_t) (i + half)];
        }
        out[m] = (float) (acc / sum);
    }
    return out;
}

struct Peak { double freq, amp; };

inline double correlate (const std::array<double, 12>& chroma,
                         const std::array<double, 12>& profile, int root)
{
    double mc = 0, mp = 0;
    for (int i = 0; i < 12; ++i) { mc += chroma[(std::size_t) i]; mp += profile[(std::size_t) i]; }
    mc /= 12; mp /= 12;
    double num = 0, dc = 0, dp = 0;
    for (int i = 0; i < 12; ++i)
    {
        const double a = chroma[(std::size_t) ((i + root) % 12)] - mc;
        const double b = profile[(std::size_t) i] - mp;
        num += a * b; dc += a * a; dp += b * b;
    }
    return (dc > 0 && dp > 0) ? num / std::sqrt (dc * dp) : 0.0;
}
} // namespace detail

inline Result analyse (const float* mono, std::size_t numSamples, double sampleRate)
{
    using namespace detail;
    Result r;
    if (mono == nullptr || sampleRate < 8000.0 || numSamples < (std::size_t) (sampleRate * 0.05))
        return r;

    const int factor = std::max (1, (int) std::lround (sampleRate / 11025.0));
    const auto x = decimate (mono, numSamples, factor);
    const double sr = sampleRate / factor;

    constexpr std::size_t N = 8192, hop = 2048;
    const double binHz = sr / (double) N;
    const std::size_t loBin = (std::size_t) std::ceil (30.0 / binHz);
    const std::size_t hiBin = std::min (N / 2 - 3, (std::size_t) (2200.0 / binHz));

    std::vector<std::vector<Peak>> frames;
    std::vector<double> frameWeight;
    double tonalSum = 0.0, energySum = 0.0;
    std::vector<std::complex<double>> buf (N);
    std::vector<double> mag (N / 2), prefix (N / 2 + 1);

    for (std::size_t start = 0; start < x.size(); start += hop)
    {
        // En samples cortos la ventana se ajusta al audio disponible.
        const std::size_t len = std::min (N, x.size() - start);
        if (start > 0 && len < N / 2) break;

        double energy = 0.0;
        for (std::size_t i = 0; i < N; ++i)
        {
            double v = 0.0;
            if (i < len)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) len);
                v = x[start + i] * w;
                energy += (double) x[start + i] * x[start + i];
            }
            buf[i] = v;
        }
        const double rms = std::sqrt (energy / (double) len);
        if (! (rms > 1.0e-4)) continue;   // silencio (o NaN)

        fft (buf);
        prefix[0] = 0.0;
        for (std::size_t k = 0; k < N / 2; ++k)
        {
            mag[k] = std::abs (buf[k]);
            prefix[k + 1] = prefix[k] + mag[k];
        }

        double maxMag = 0.0, total = 0.0;
        for (std::size_t k = loBin; k <= hiBin; ++k)
        {
            maxMag = std::max (maxMag, mag[k]);
            total += mag[k] * mag[k];
        }
        if (total <= 0.0) continue;

        // Con ventanas cortas el lóbulo principal es más ancho.
        const std::size_t lobe = (std::size_t) std::ceil (2.0 * (double) N / (double) len);
        const std::size_t span = 12 * lobe;

        std::vector<Peak> peaks;
        double peakEnergy = 0.0;
        std::size_t counted = 0;   // primer bin aún sin sumar
        for (std::size_t k = loBin; k <= hiBin; ++k)
        {
            if (mag[k] < 0.03 * maxMag || mag[k] <= mag[k - 1] || mag[k] < mag[k + 1]) continue;
            const std::size_t a = k > span ? k - span : 0, b = std::min (N / 2, k + span);
            const double localMean = (prefix[b] - prefix[a]) / (double) (b - a);
            if (mag[k] < 3.0 * localMean) continue;

            const double l = std::log (mag[k - 1] + 1e-12), c = std::log (mag[k] + 1e-12),
                         rr = std::log (mag[k + 1] + 1e-12);
            const double den = l - 2 * c + rr;
            const double offset = den < 0 ? 0.5 * (l - rr) / den : 0.0;
            peaks.push_back ({ ((double) k + offset) * binHz, mag[k] });

            const std::size_t from = std::max (counted, k > lobe ? k - lobe : 0);
            const std::size_t to = std::min (hiBin, k + lobe);
            for (std::size_t j = from; j <= to; ++j) peakEnergy += mag[j] * mag[j];
            counted = std::max (counted, to + 1);
        }

        tonalSum += std::min (1.0, peakEnergy / total) * energy;
        energySum += energy;

        // Atenúa armónicos que no son octavas (3º, 5º...), para que no cuenten como notas.
        const auto original = peaks;
        for (auto& p : peaks)
            for (const auto& f : original)
            {
                if (f.freq >= p.freq) break;
                const double ratio = p.freq / f.freq;
                const int h = (int) std::lround (ratio);
                if (h >= 3 && h <= 12 && (h & (h - 1)) != 0 && f.amp > p.amp
                    && std::abs (ratio - h) < 0.015 * h)
                {
                    p.amp *= 0.2;
                    break;
                }
            }

        frames.push_back (std::move (peaks));
        frameWeight.push_back (rms);
    }

    if (energySum <= 0.0) return r;

    // Afinación global: media circular de la desviación de cada pico.
    double cs = 0.0, sn = 0.0;
    for (std::size_t i = 0; i < frames.size(); ++i)
        for (const auto& p : frames[i])
        {
            if (p.freq < 80.0) continue;
            const double midi = 69.0 + 12.0 * std::log2 (p.freq / 440.0);
            const double w = p.amp * p.amp * frameWeight[i];
            cs += w * std::cos (2 * pi * midi);
            sn += w * std::sin (2 * pi * midi);
        }
    const double tuning = std::atan2 (sn, cs) / (2 * pi);   // atan2(0, 0) = 0
    r.tuningCents = tuning * 100.0;

    std::array<double, 12> chroma {};
    for (std::size_t i = 0; i < frames.size(); ++i)
    {
        std::array<double, 12> f {};
        double sum = 0.0;
        for (const auto& p : frames[i])
        {
            const double midi = 69.0 + 12.0 * std::log2 (p.freq / 440.0) - tuning;
            const int pc = (((int) std::lround (midi)) % 12 + 12) % 12;
            f[(std::size_t) pc] += p.amp;
            sum += p.amp;
        }
        if (sum > 0.0)
            for (std::size_t k = 0; k < 12; ++k) chroma[k] += frameWeight[i] * f[k] / sum;
    }

    const double peak = *std::max_element (chroma.begin(), chroma.end());
    const double tonalness = tonalSum / energySum;
    if (peak > 0.0)
        for (std::size_t k = 0; k < 12; ++k) r.chroma[k] = chroma[k] / peak;

    if (peak <= 0.0 || tonalness < 0.35)
    {
        r.kind = Kind::Atonal;
        return r;
    }

    std::vector<int> strong;
    for (int k = 0; k < 12; ++k)
        if (r.chroma[(std::size_t) k] >= 0.2) strong.push_back (k);

    // Con menos de 3 notas distintas no se puede saber si es mayor o menor.
    if (strong.size() < 3)
    {
        std::sort (strong.begin(), strong.end(), [&] (int a, int b)
                   { return r.chroma[(std::size_t) a] > r.chroma[(std::size_t) b]; });
        r.kind = Kind::Notes;
        r.notes = strong;
        r.confidence = tonalness;
        return r;
    }

    // Perfiles de Krumhansl-Kessler y Temperley (se promedian).
    static const std::array<double, 12> kMaj { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const std::array<double, 12> kMin { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    static const std::array<double, 12> tMaj { 5.0, 2.0, 3.5, 2.0, 4.5, 4.0, 2.0, 4.5, 2.0, 3.5, 1.5, 4.0 };
    static const std::array<double, 12> tMin { 5.0, 2.0, 3.5, 4.5, 2.0, 4.0, 2.0, 4.5, 3.5, 2.0, 1.5, 4.0 };

    std::vector<Candidate> all;
    for (int root = 0; root < 12; ++root)
    {
        all.push_back ({ root, false, 0.5 * (correlate (r.chroma, kMaj, root) + correlate (r.chroma, tMaj, root)) });
        all.push_back ({ root, true,  0.5 * (correlate (r.chroma, kMin, root) + correlate (r.chroma, tMin, root)) });
    }
    std::sort (all.begin(), all.end(), [] (const Candidate& a, const Candidate& b) { return a.score > b.score; });

    r.kind = Kind::Key;
    for (std::size_t i = 0; i < 3; ++i) r.best[i] = all[i];
    const double fit = std::clamp ((all[0].score - 0.4) / 0.45, 0.0, 1.0);
    const double margin = std::clamp ((all[0].score - all[1].score) / 0.15, 0.0, 1.0);
    r.confidence = fit * (0.4 + 0.6 * margin);
    return r;
}

inline const char* noteName (int pc)
{
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((pc % 12) + 12) % 12];
}

inline std::array<int, 7> scaleNotes (int root, bool minor)
{
    const std::array<int, 7> steps = minor ? std::array<int, 7> { 0, 2, 3, 5, 7, 8, 10 }
                                           : std::array<int, 7> { 0, 2, 4, 5, 7, 9, 11 };
    std::array<int, 7> out {};
    for (std::size_t i = 0; i < 7; ++i) out[i] = (root + steps[i]) % 12;
    return out;
}

// Código Camelot (para mezclar): C mayor = 8B, A menor = 8A.
inline int camelotNumber (int root, bool minor)
{
    const int major = minor ? (root + 3) % 12 : root;
    return (major * 7 + 7) % 12 + 1;
}
} // namespace keydet
