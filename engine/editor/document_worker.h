#pragma once
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>

// File reads produce values. Only the document's tick may publish them to the scene.
class DocumentWorker {
public:
    DocumentWorker() : thread_([this] { run(); }) {}
    ~DocumentWorker() {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        signal_.notify_one();
        thread_.join();
    }
    void post(std::function<void()> job) {
        {
            std::lock_guard lock(mutex_);
            jobs_.push(std::move(job));
        }
        signal_.notify_one();
    }
private:
    void run() {
        std::unique_lock lock(mutex_);
        for (;;) {
            signal_.wait(lock,[this] { return stopping_ || !jobs_.empty(); });
            if (jobs_.empty()) return;
            auto next = std::move(jobs_.front());
            jobs_.pop();
            lock.unlock();
            next();
            lock.lock();
        }
    }
    std::mutex mutex_;
    std::condition_variable signal_;
    std::queue<std::function<void()>> jobs_;
    bool stopping_ = false;
    std::thread thread_;
};
