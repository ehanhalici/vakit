#include "marks.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

struct Box {
    float left, width;  // istenen yer
    float weight;
};

// Sırayı bozmadan, istenen yerlerden kaymaların karesi en az olacak biçimde dizer; sol kenarları döner.
std::vector<float> line_up(const std::vector<Box>& boxes, float low, float high, float gap) {
    // Önündekilerin genişliği çıkarılınca iş, azalmayan en yakın diziyi bulmaya iner: ters düşen komşular birleşir.
    struct Group {
        float place, weight;
        int count;
    };
    std::vector<Group> groups;
    float before = 0;
    for (const Box& box : boxes) {
        groups.push_back({box.left - before, box.weight, 1});
        before += box.width + gap;
        while (groups.size() > 1 && groups[groups.size() - 2].place > groups.back().place) {
            const Group b = groups.back();
            groups.pop_back();
            Group& a = groups.back();
            a = {(a.place * a.weight + b.place * b.weight) / (a.weight + b.weight), a.weight + b.weight, a.count + b.count};
        }
    }
    const float last = std::max(low, high - (before - gap));
    std::vector<float> lefts;
    before = 0;
    for (const Group& group : groups) {
        for (int i = 0; i < group.count; ++i) {
            lefts.push_back(std::clamp(group.place, low, last) + before);
            before += boxes[lefts.size() - 1].width + gap;
        }
    }
    return lefts;
}

}  // namespace

Marks place_marks(const std::vector<AlarmMark>& marks, int chosen, float cross, float low, float high, float gap) {
    std::vector<int> order(marks.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return marks[std::size_t(a)].at < marks[std::size_t(b)].at; });

    // Düğme seçili laleyle tek kutu sayılır: sağında veya solunda.
    auto arrange = [&](int side) {
        std::vector<Box> boxes;
        for (int i : order) {
            const AlarmMark& mark = marks[std::size_t(i)];
            const bool joined = i == chosen && side != 0;
            const float extra = joined ? gap + cross : 0;
            boxes.push_back({mark.at - mark.width / 2 - std::max(0.0f, -mark.label) - (side < 0 ? extra : 0), mark.width + std::fabs(mark.label) + extra, i == chosen ? 1000.0f : 1.0f});
        }
        const std::vector<float> lefts = line_up(boxes, low, high, gap);
        Marks placed;
        placed.centers.resize(marks.size());
        for (std::size_t k = 0; k < order.size(); ++k) {
            const AlarmMark& mark = marks[std::size_t(order[k])];
            const bool joined = order[k] == chosen && side != 0;
            placed.centers[std::size_t(order[k])] = lefts[k] + std::max(0.0f, -mark.label) + mark.width / 2 + (joined && side < 0 ? cross + gap : 0);
            if (joined) placed.cross = side > 0 ? lefts[k] + mark.width + std::fabs(mark.label) + gap + cross / 2 : lefts[k] + cross / 2;
        }
        return placed;
    };
    if (chosen < 0 || cross <= 0) return arrange(0);
    const Marks right = arrange(1), left = arrange(-1);
    auto moved = [&](const Marks& placed) {  // lalelerin toplam kayması; seçilininki daha önemli
        float sum = 0;
        for (std::size_t i = 0; i < marks.size(); ++i) sum += std::fabs(placed.centers[i] - marks[i].at) * (int(i) == chosen ? 3 : 1);
        return sum;
    };
    return moved(right) <= moved(left) + 1 ? right : left;
}
