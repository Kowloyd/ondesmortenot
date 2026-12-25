#include "Dsp.h"

namespace ondes
{
WaveTables::WaveTables()
{
    std::vector<double> sine (size), wave (size);
    for (int i = 0; i < size; ++i) sine[std::size_t (i)] = std::sin (kTwoPi * i / size);
    data.assign (std::size_t (numShapes * levels * (size + 3)), 0.0f);

    for (int s = 0; s < numShapes; ++s)
    {
        std::fill (wave.begin(), wave.end(), 0.0);
        int n = 1;
        for (int level = 0; level < levels; ++level)
        {
            for (; n <= (1 << level); ++n)
            {
                double a = 0;
                switch (s)
                {
                    case triangle:   a = (n & 1) ? ((n & 2) ? -1.0 : 1.0) * 0.81 / (double (n) * n) : 0.0; break;
                    case softSaw:    a = 0.62 / n * std::exp (-(n - 1) / 14.0); break;
                    case softSquare: a = (n & 1) ? 1.05 / n * std::exp (-(n - 1) / 16.0) : 0.0; break;
                    default:         a = 0.62 / n * std::exp (-(n - 1) / 160.0); break;
                }
                if (a != 0.0)
                    for (int i = 0; i < size; ++i)
                        wave[std::size_t (i)] += a * sine[std::size_t ((std::int64_t (n) * i) & (size - 1))];
            }
            float* d = data.data() + std::size_t ((s * levels + level) * (size + 3)) + 1;
            for (int i = -1; i < size + 2; ++i) d[i] = float (wave[std::size_t ((i + size) & (size - 1))]);
        }
    }
}
}
