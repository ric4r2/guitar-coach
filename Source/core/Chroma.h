#pragma once
#include <array>
#include <vector>

// Which pitch classes are sounding: for checking strummed chords and double stops, where one pitch is not enough.
// A spectrum of about 170 ms after the strum, its peaks folded onto the 12 pitch classes.
namespace chroma
{
    using Profile = std::array<float, 12>;   // C, C#, ..., B; sums to 1 when anything was heard

    // x: n samples at sampleRate (n a power of two). Peaks between 70 Hz and 1.6 kHz count.
    Profile compute (const float* x, int n, double sampleRate);

    struct Match
    {
        bool ok = false;
        float inChord = 0.0f;    // share of the sound in the chord's pitch classes
        float weakest = 0.0f;    // the quietest chord note, against the average chord note (1 = all even)
        int missingPc = -1;      // the chord note least heard, when not ok
        int extraPc = -1;        // the loudest pitch class that is not in the chord
    };
    // expected: the chord's pitch classes (0..11), two or more
    Match match (const Profile&, const std::vector<int>& expectedPcs);
}
