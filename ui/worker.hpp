// Arka plandaki tek iş parçacığı. Arayüz ona iş verir, sonucu std::future ile alır: bir iş yalnız kendisine
// verilenleri okur, bulduğunu döndürür, arayüzün değiştirdiği hiçbir şeye bakmaz. İşler teker teker yapılır; bu
// yüzden yalnız işlerin kullandığı bir nesne (örneğin PrayerCalendar) kilit istemez.
#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

class Worker {
public:
    Worker() : thread_([this] { run(); }) {}
    ~Worker() {  // süren iş biter, sıradakiler atılır
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_one();
        thread_.join();
    }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // `urgent` iş, bekleyenlerin önüne geçer. İşin fırlattığı hata, sonucu alırken fırlatılır.
    template <class Job>
    auto start(Job job, bool urgent = false) -> std::future<decltype(job())> {
        const auto task = std::make_shared<std::packaged_task<decltype(job())()>>(std::move(job));
        auto result = task->get_future();
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (urgent) jobs_.emplace_front([task] { (*task)(); });
            else jobs_.emplace_back([task] { (*task)(); });
        }
        changed_.notify_one();
        return result;
    }

private:
    void run() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                changed_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
                if (stopping_) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            job();
        }
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::function<void()>> jobs_;
    bool stopping_ = false;
    std::thread thread_;  // sonda: öbürleri hazır olunca başlar
};

// Sonuç geldi mi? Beklemez.
template <class Result>
bool arrived(const std::future<Result>& result) {
    return result.valid() && result.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}
