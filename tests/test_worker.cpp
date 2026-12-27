// Arka plan işçisi: sıra, öncelik, hata, kapanış. `make analyze` bunu ThreadSanitizer ile de çalıştırır.
#include "../ui/worker.hpp"

#include <stdexcept>
#include <vector>

#include "check.hpp"

int main() {
    // Kapı kapalıyken verilen işler sırayla, acil olan hepsinden önce yapılır.
    {
        Worker worker;
        std::promise<void> gate;
        std::vector<int> order;  // kilitsiz: yalnız işler yazar, arayüz son sonuçtan sonra okur
        worker.start([&] { gate.get_future().wait(); });
        std::future<int> last;
        for (int i = 0; i < 5; ++i) last = worker.start([&order, i] { return order.push_back(i), i; });
        worker.start([&order] { order.push_back(99); }, true);
        check(!arrived(last), "iş kapıdan önce bitti");
        gate.set_value();
        check(last.get() == 4 && order == std::vector<int>({99, 0, 1, 2, 3, 4}), "işlerin sırası");
    }
    // Hata, işçiyi durdurmaz; sonucu isteyene ulaşır.
    {
        Worker worker;
        auto broken = worker.start([]() -> int { throw std::runtime_error("bozuk"); });
        auto fine = worker.start([] { return 7; });
        bool thrown = false;
        try {
            broken.get();
        } catch (const std::runtime_error&) {
            thrown = true;
        }
        check(thrown && fine.get() == 7, "hata iletilmedi veya işçi durdu");
    }
    // Kapanırken süren iş biter, bekleyenler atılır; sonucu istenmemiş iş sorun olmaz.
    for (int round = 0; round < 500; ++round) {
        std::atomic<int> started = 0, finished = 0;
        {
            Worker worker;
            for (int i = 0; i < 20; ++i) worker.start([&] { ++started, std::this_thread::yield(), ++finished; }, i % 3 == 0);
        }
        check(started == finished, "kapanışta %d iş başladı, %d iş bitti", started.load(), finished.load());
    }
    // Aynı nesne işten işe, kilitsiz geçer.
    {
        Worker worker;
        const auto counter = std::make_shared<long>(0);
        std::future<long> total;
        for (int i = 1; i <= 20000; ++i) total = worker.start([counter, i] { return *counter += i; }, i % 7 == 0);
        worker.start([] {}).get();
        check(worker.start([counter] { return *counter; }).get() == 20000L * 20001 / 2, "toplam");
    }
    return report("test_worker");
}
