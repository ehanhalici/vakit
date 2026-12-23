// src/moon_data.inc üretir: JPL DE441 ile SOFA iauMoon98 arasındaki fark.
//
//   python3 tools/fetch_moon_vectors.py
//   make moon-data
//
// Fark, kSpan günlük parçalarda Chebyshev katsayılarıyla (kUnit km'nin katları)
// saklanır. Yazdırılan hata uydurmada kullanılan örneklerdendir; bağımsız sınama
// tests/test_moon.cpp içindeki Horizons karşılaştırmasıdır.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "sofa.h"
#include "sofam.h"

int main(int argc, char** argv) {
    const int span = argc > 1 ? std::atoi(argv[1]) : 16;
    const int terms = argc > 2 ? std::atoi(argv[2]) : 17;
    const double unit = 0.02;  // km
    const char* output = argc > 3 ? argv[3] : nullptr;

    std::FILE* input = std::fopen(".cache/moon/vectors.csv", "r");
    if (!input) return std::perror("vectors.csv"), 1;
    struct Sample { double jd, residual[3]; };
    std::vector<Sample> samples;
    double jd, x[3];
    while (std::fscanf(input, "%lf,%lf,%lf,%lf", &jd, x, x + 1, x + 2) == 4) {
        double pv[2][3];
        iauMoon98(DJ00, jd - DJ00, pv);
        Sample sample{jd, {}};
        for (int k = 0; k < 3; ++k) sample.residual[k] = x[k] - pv[0][k] * DAU / 1000;
        samples.push_back(sample);
    }
    std::fclose(input);

    const double first = samples.front().jd + span;  // iki uçta bir parça pay
    const int per_span = 2 * span, margin = 2;
    const int segments = (int(samples.size()) - 1) / per_span - 2;
    std::vector<int> table;
    double worst = 0, sum = 0, worst_raw = 0;
    long count = 0;
    for (int s = 0; s < segments; ++s) {
        const int begin = (s + 1) * per_span;
        // Normal denklemler; komşu parçadan `margin` örnek uçları bastırır.
        std::vector<std::vector<double>> matrix(terms, std::vector<double>(terms + 3));
        auto basis = [&](int i) {
            std::vector<double> t(terms);
            double u = 2.0 * (i - begin) / per_span - 1;
            t[0] = 1, t[1] = u;
            for (int n = 2; n < terms; ++n) t[n] = 2 * u * t[n - 1] - t[n - 2];
            return t;
        };
        for (int i = begin - margin; i <= begin + per_span + margin; ++i) {
            auto t = basis(i);
            for (int a = 0; a < terms; ++a) {
                for (int b = 0; b < terms; ++b) matrix[a][b] += t[a] * t[b];
                for (int k = 0; k < 3; ++k) matrix[a][terms + k] += t[a] * samples[i].residual[k];
            }
        }
        for (int c = 0; c < terms; ++c) {
            int pivot = c;
            for (int r = c; r < terms; ++r)
                if (std::fabs(matrix[r][c]) > std::fabs(matrix[pivot][c])) pivot = r;
            std::swap(matrix[c], matrix[pivot]);
            for (int r = 0; r < terms; ++r) {
                if (r == c) continue;
                double factor = matrix[r][c] / matrix[c][c];
                for (int j = c; j < terms + 3; ++j) matrix[r][j] -= factor * matrix[c][j];
            }
        }
        const size_t base = table.size();
        for (int k = 0; k < 3; ++k)
            for (int a = 0; a < terms; ++a)
                table.push_back(int(std::lround(matrix[a][terms + k] / matrix[a][a] / unit)));
        for (int i = begin; i < begin + per_span; ++i) {
            auto t = basis(i);
            double square = 0, raw = 0;
            for (int k = 0; k < 3; ++k) {
                double value = 0;
                for (int a = 0; a < terms; ++a) value += table[base + k * terms + a] * unit * t[a];
                square += std::pow(samples[i].residual[k] - value, 2);
                raw += std::pow(samples[i].residual[k], 2);
            }
            worst = std::max(worst, std::sqrt(square));
            worst_raw = std::max(worst_raw, std::sqrt(raw));
            sum += square, ++count;
        }
    }
    int largest = 0;
    for (int value : table) largest = std::max(largest, std::abs(value));
    std::fprintf(stderr, "%d gün, %d terim: %d parça, en büyük %d; kalan hata rms %.3f km, "
                 "en kötü %.3f km (düzeltmesiz %.1f km)\n",
                 span, terms, segments, largest, std::sqrt(sum / count), worst, worst_raw);
    if (largest > 32767) return std::fprintf(stderr, "int16 taştı\n"), 1;
    if (!output) return 0;

    std::FILE* file = std::fopen(output, "w");
    if (!file) return std::perror(output), 1;
    std::fprintf(file, "// tools/build_moon.cpp üretti; elle değiştirmeyin. JPL DE441 - iauMoon98.\n"
                 "constexpr double kFirstDay = %.1f;  // JD (TT)\n"
                 "constexpr int kSpan = %d;           // gün\n"
                 "constexpr int kTerms = %d;\n"
                 "constexpr int kSegments = %d;\n"
                 "constexpr double kUnit = %g;        // km\n"
                 "constexpr short kCorrection[kSegments][3][kTerms] = {\n",
                 first, span, terms, segments, unit);
    for (size_t i = 0; i < table.size(); i += 3 * terms) {
        std::fputc('{', file);
        for (int k = 0; k < 3; ++k) {
            std::fputc('{', file);
            for (int a = 0; a < terms; ++a)
                std::fprintf(file, a ? ",%d" : "%d", table[i + k * terms + a]);
            std::fputs(k < 2 ? "}," : "}", file);
        }
        std::fputs("},\n", file);
    }
    std::fputs("};\n", file);
    return std::fclose(file);
}
