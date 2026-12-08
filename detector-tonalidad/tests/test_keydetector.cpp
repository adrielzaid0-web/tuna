// Pruebas con audio sintetizado.
#include "../Source/KeyDetector.h"
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace keydet;
static const double kPi = 3.14159265358979323846;

static void addNote (std::vector<float>& out, std::size_t start, std::size_t len, double sr,
                     double midi, double gain, int harmonics, double cents = 0.0)
{
    const double f = 440.0 * std::pow (2.0, (midi - 69.0 + cents / 100.0) / 12.0);
    for (std::size_t i = 0; i < len && start + i < out.size(); ++i)
    {
        const double env = std::min (1.0, i / (0.005 * sr)) * std::min (1.0, (len - i) / (0.02 * sr));
        double v = 0;
        for (int h = 1; h <= harmonics; ++h)
            if (f * h < sr * 0.45) v += std::sin (2 * kPi * f * h * i / sr) / h;
        out[start + i] += (float) (v * gain * env);
    }
}

// Progresión I-IV-V-I (mayor) o i-iv-V-i (menor), con bajo.
static std::vector<float> progression (int root, bool minor, double sr, double cents)
{
    const std::size_t chord = (std::size_t) sr;
    std::vector<float> out (chord * 4, 0.0f);
    const int degrees[] = { 0, 5, 7, 0 };
    for (int c = 0; c < 4; ++c)
    {
        const bool minorChord = minor && degrees[c] != 7;
        const int base = 48 + (root + degrees[c]) % 12;
        for (int iv : { 0, minorChord ? 3 : 4, 7 })
            addNote (out, chord * c, chord, sr, base + iv + 12, 0.12, 8, cents);
        addNote (out, chord * c, chord, sr, base - 12, 0.2, 8, cents);
    }
    return out;
}

static int failures = 0;
static void check (bool ok, const char* what)
{
    if (! ok) { std::printf ("FALLO: %s\n", what); ++failures; }
}

int main()
{
    int total = 0, hits = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (double cents : { 0.0, 30.0, -35.0 })
            for (int root = 0; root < 12; ++root)
                for (bool minor : { false, true })
                {
                    const auto a = progression (root, minor, sr, cents);
                    const auto r = analyse (a.data(), a.size(), sr);
                    ++total;
                    const bool ok = r.kind == Kind::Key && r.best[0].root == root && r.best[0].minor == minor;
                    if (ok) ++hits;
                    else std::printf ("  error: %s %s sr=%.0f cents=%.0f\n", noteName (root), minor ? "menor" : "mayor", sr, cents);
                    check (std::abs (r.tuningCents - cents) < 6.0, "afinacion");
                }
    std::printf ("Progresiones: %d/%d\n", hits, total);
    check (hits == total, "progresiones");

    // Notas sueltas (one-shots / 808): del registro grave al agudo.
    const double sr = 44100.0;
    int noteTotal = 0, noteHits = 0;
    for (int midi = 28; midi <= 84; ++midi)
        for (int harmonics : { 1, 8 })
            for (double seconds : { 0.4, 2.0 })
            {
                std::vector<float> a ((std::size_t) (sr * seconds), 0.0f);
                addNote (a, 0, a.size(), sr, midi, 0.5, harmonics);
                const auto r = analyse (a.data(), a.size(), sr);
                ++noteTotal;
                if (r.kind == Kind::Notes && r.notes[0] == midi % 12) ++noteHits;
                else std::printf ("  error nota midi=%d arm=%d s=%.1f tipo=%d\n", midi, harmonics, seconds, (int) r.kind);
            }
    std::printf ("Notas sueltas: %d/%d\n", noteHits, noteTotal);
    check (noteHits == noteTotal, "notas sueltas");

    std::mt19937 gen (1);
    std::normal_distribution<float> dist (0.0f, 0.2f);
    std::vector<float> noise ((std::size_t) sr * 3);
    for (auto& v : noise) v = dist (gen);
    check (analyse (noise.data(), noise.size(), sr).kind == Kind::Atonal, "ruido = sin tonalidad");

    std::vector<float> silence ((std::size_t) sr, 0.0f);
    check (analyse (silence.data(), silence.size(), sr).kind == Kind::Nothing, "silencio");
    check (analyse (silence.data(), 10, sr).kind == Kind::Nothing, "demasiado corto");

    check (camelotNumber (0, false) == 8 && camelotNumber (9, true) == 8 && camelotNumber (7, false) == 9, "camelot");

    std::printf (failures == 0 ? "TODO OK\n" : "%d fallos\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
