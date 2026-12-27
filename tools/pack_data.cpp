// data/places.bin ve data/borders.bin'i üretir: build_places.py ile build_borders.py'nin çıktısını, programın
// belleğe eşleyip olduğu gibi kullanacağı biçime çevirir (src/packed.hpp). Depoda sonucu durur.
//
//     make data        kaynak dosyalar .cache altındadır
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "../src/packed.hpp"

using namespace vakit;

namespace {

std::string read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    if (!file || !(text << file.rdbuf())) throw std::runtime_error(std::string(path) + " okunamadı");
    return text.str();
}

class Output {
public:
    template <class T>
    void add(const T* data, std::size_t count) {
        const std::uint32_t size = std::uint32_t(count);
        bytes_.append(reinterpret_cast<const char*>(&size), 4);
        bytes_.append(reinterpret_cast<const char*>(data), count * sizeof(T));
        bytes_.resize((bytes_.size() + 3) / 4 * 4);
    }
    template <class List>
    void add(const List& list) { add(list.data(), list.size()); }
    void save(const std::string& path) const {
        if (!(std::ofstream(path, std::ios::binary) << bytes_)) throw std::runtime_error(path + " yazılamadı");
        std::printf("%s: %.1f MB\n", path.c_str(), double(bytes_.size()) / 1e6);
    }

private:
    std::string bytes_;
};

template <class T>
T fitted(long long value, const char* what) {
    if (value < std::numeric_limits<T>::min() || value > std::numeric_limits<T>::max()) throw std::runtime_error(std::string(what) + " sığmıyor: " + std::to_string(value));
    return T(value);
}

void pack_places(const std::string& source, const std::string& target) {
    using namespace packed;
    std::istringstream lines(source);
    std::string head, line;
    for (int i = 0; i < 3; ++i) std::getline(lines, line), head += (i ? "\n" : "") + line;
    std::vector<std::string> codes;
    std::istringstream countries(line);
    for (std::string country; std::getline(countries, country, '\t');) codes.push_back(country.substr(0, 2));

    std::string text;
    std::vector<Entry> entries;
    std::vector<Dot> dots;
    while (std::getline(lines, line)) {
        std::vector<std::string> f;
        std::istringstream fields(line);
        for (std::string field; std::getline(fields, field, '\t');) f.push_back(field);
        if (f.size() != 9) throw std::runtime_error("yer dosyası bozuk: " + line);
        std::string plain = " ";
        append_plain(plain, f[0]);
        const std::size_t other = plain.size() - 1;
        append_plain(plain, f[1]);
        const auto country = std::find(codes.begin(), codes.end(), f[2]) - codes.begin();
        if (country == std::ptrdiff_t(codes.size())) throw std::runtime_error("ülkesi yok: " + line);
        const auto degrees = [](const std::string& value) { return std::int32_t(std::lround(std::atof(value.c_str()) * kDotSteps)); };
        dots.push_back({degrees(f[5]), degrees(f[6]), std::uint32_t(entries.size()), fitted<std::uint8_t>(country, "ülke")});
        entries.push_back({std::uint32_t(text.size()), 0, fitted<std::int16_t>(std::atoi(f[7].c_str()), "rakım"), fitted<std::uint16_t>(std::atoi(f[3].c_str()), "bölge"),
                           fitted<std::uint16_t>(std::atoi(f[4].c_str()), "dilim"), fitted<std::uint8_t>(f[0].size(), "ad"), fitted<std::uint8_t>(f[1].size(), "öbür ad"),
                           fitted<std::uint8_t>(plain.size(), "sade ad"), fitted<std::uint8_t>(other, "sade ad"), 0});
        text += f[0] + f[1] + plain;
    }
    if (entries.size() >= 1u << 24) throw std::runtime_error("yer sayısı sığmıyor");
    auto cell = [](const Dot& d) { return cell_row(d.latitude / kDotSteps) * kCellColumns + cell_column(d.longitude / kDotSteps); };
    std::stable_sort(dots.begin(), dots.end(), [&](const Dot& a, const Dot& b) { return cell(a) < cell(b); });
    std::vector<std::int32_t> cells(kCellRows * kCellColumns + 1);
    for (std::size_t i = 0; i < dots.size(); ++i) entries[dots[i].place].dot = std::uint32_t(i), ++cells[cell(dots[i]) + 1];
    std::partial_sum(cells.begin(), cells.end(), cells.begin());

    Output out;
    out.add(head), out.add(cells), out.add(dots), out.add(entries), out.add(text);
    out.save(target);
}

template <class T>
T take(const std::string& data, std::size_t& at) {
    T value;
    if (at + sizeof value > data.size()) throw std::runtime_error("sınır dosyası eksik");
    std::memcpy(&value, data.data() + at, sizeof value);
    at += sizeof value;
    return value;
}

void pack_borders(const std::string& source, const std::string& target) {
    using namespace packed;
    struct Point {
        std::int32_t x, y;
    };
    struct Part {
        Borders::Line line;
        int block;  // yakın çizgiler dosyada da yakın olsun; bakılan sayfa azalır
    };
    std::vector<Part> parts[Borders::kKinds];
    std::vector<std::vector<std::uint8_t>> bodies[Borders::kKinds];
    std::size_t at = 0, dropped = 0;
    for (std::uint32_t lines = take<std::uint32_t>(source, at); lines > 0; --lines) {
        const int kind = take<std::uint8_t>(source, at);
        std::vector<Point> points(take<std::uint16_t>(source, at));
        if (kind >= Borders::kKinds || points.size() < 2) throw std::runtime_error("sınır dosyası bozuk");
        points[0].x = take<std::int32_t>(source, at), points[0].y = take<std::int32_t>(source, at);
        for (std::size_t i = 1; i < points.size(); ++i) {
            points[i].x = points[i - 1].x + take<std::int16_t>(source, at);
            points[i].y = points[i - 1].y + take<std::int16_t>(source, at);
        }
        std::vector<World::Point> degrees;
        for (const Point& p : points) degrees.push_back({float(p.x / kBorderSteps), float(p.y / kBorderSteps)});
        std::vector<float> detail(points.size());
        find_detail(degrees.data(), degrees.size(), detail.data());

        for (std::size_t first = 0; first + 1 < points.size();) {
            const Point start = points[first];
            Point low = start, high = start;
            std::size_t last = first;
            while (last + 1 < points.size() && last + 1 < first + Borders::kLongest) {
                const Point p = points[last + 1], l{std::min(low.x, p.x), std::min(low.y, p.y)}, h{std::max(high.x, p.x), std::max(high.y, p.y)};
                if (std::max({start.x - l.x, start.y - l.y, h.x - start.x, h.y - start.y}) > SHRT_MAX) break;
                low = l, high = h, ++last;
            }
            std::vector<std::uint8_t> body;
            Point previous = start;
            std::uint32_t count = 1;
            auto add = [&](std::int32_t step) {
                if (step > kEscape && step <= SCHAR_MAX) return body.push_back(std::uint8_t(step));
                const std::uint16_t wide = std::uint16_t(fitted<std::int16_t>(step, "sınır adımı"));
                body.push_back(std::uint8_t(kEscape)), body.push_back(std::uint8_t(wide)), body.push_back(std::uint8_t(wide >> 8));
            };
            for (std::size_t i = first + 1; i <= last; ++i) {
                const bool always = i == last;
                // En yakın ölçekte bile çizilmeyecek nokta; farkı iki bayta sığdığı sürece atılır.
                const bool unseen = !always && detail[i] < 1 / 1600.0f && std::abs(points[i + 1].x - previous.x) <= SHRT_MAX && std::abs(points[i + 1].y - previous.y) <= SHRT_MAX;
                if (unseen) {
                    ++dropped;
                    continue;
                }
                body.push_back(std::uint8_t(always ? kAlways : Borders::level(detail[i])));
                add(points[i].x - previous.x), add(points[i].y - previous.y);
                previous = points[i], ++count;
            }
            Part part;
            part.line = {start.x, start.y, std::int16_t(low.x - start.x), std::int16_t(low.y - start.y), std::int16_t(high.x - start.x), std::int16_t(high.y - start.y), 0, count};
            part.block = int((low.y + high.y) / 2 / kBorderSteps + 90) / 5 * 72 + int((low.x + high.x) / 2 / kBorderSteps + 180) / 5;
            parts[kind].push_back(part), bodies[kind].push_back(body);
            first = last;
        }
    }
    std::vector<std::uint32_t> counts;
    std::vector<Borders::Line> all;
    std::vector<std::uint8_t> body;
    for (int kind = 0; kind < Borders::kKinds; ++kind) {
        std::vector<int> order(parts[kind].size());
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return parts[kind][a].block < parts[kind][b].block; });
        counts.push_back(std::uint32_t(order.size()));
        for (int i : order) {
            if (body.size() >= 1u << 24) throw std::runtime_error("noktalar sığmıyor");
            all.push_back(parts[kind][i].line), all.back().at = std::uint32_t(body.size());
            body.insert(body.end(), bodies[kind][i].begin(), bodies[kind][i].end());
        }
    }
    Output out;
    out.add(counts), out.add(all), out.add(body);
    out.save(target);
    std::printf("%zu çizgi; hiç görünmeyen %zu nokta atıldı\n", all.size(), dropped);
}

}  // namespace

int main(int count, char** arguments) {
    if (count != 4) return std::fprintf(stderr, "kullanım: %s places.tsv borders.raw data/\n", arguments[0]), 2;
    try {
        pack_places(read_file(arguments[1]), std::string(arguments[3]) + "/places.bin");
        pack_borders(read_file(arguments[2]), std::string(arguments[3]) + "/borders.bin");
    } catch (const std::exception& error) {
        return std::fprintf(stderr, "%s\n", error.what()), 1;
    }
}
