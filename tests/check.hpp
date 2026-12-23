// Testlerin ortak parçaları: koşul sayacı ve sade CSV okuyucu.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

inline std::atomic<int> failures{0};

__attribute__((format(printf, 2, 3)))
inline void check(bool ok, const char* format, ...) {
    if (ok) return;
    // Aynı hatadan yüzlerce satır basmanın yararı yok.
    if (++failures > 20) return;
    std::va_list args;
    va_start(args, format);
    std::printf("HATA: ");
    std::vprintf(format, args);
    std::printf("\n");
    va_end(args);
}

inline int report(const char* name) {
    std::printf("%s: %s", name, failures ? "BAŞARISIZ" : "tamam");
    if (failures) std::printf(" (%d hata)", failures.load());
    std::printf("\n");
    return failures ? 1 : 0;
}

using Row = std::map<std::string, std::string>;

inline std::vector<std::string> split(const std::string& line, char separator) {
    std::vector<std::string> fields;
    std::stringstream stream(line);
    for (std::string field; std::getline(stream, field, separator);) fields.push_back(field);
    return fields;
}

inline std::vector<Row> read_csv(const std::string& path) {
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file, line)) {
        std::printf("HATA: %s okunamadı\n", path.c_str());
        std::exit(1);
    }
    auto header = split(line, ',');
    std::vector<Row> rows;
    while (std::getline(file, line)) {
        auto fields = split(line, ',');
        Row row;
        for (size_t i = 0; i < header.size(); ++i) {
            row[header[i]] = i < fields.size() ? fields[i] : "";
        }
        rows.push_back(row);
    }
    return rows;
}

// İşi işlemci çekirdeklerine dağıtır; body(i) çağrıları birbirinden bağımsız olmalı.
template <class Body>
void parallel_for(size_t count, Body body) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> workers;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i) {
        workers.emplace_back([&] {
            for (size_t j; (j = next++) < count;) body(j);
        });
    }
    for (auto& worker : workers) worker.join();
}

inline double number(const Row& row, const char* key) { return std::stod(row.at(key)); }
