#include "queue.cpp"         
#include <mutex>
#include <condition_variable>
#include <stdexcept>

template <typename T>
class BoundingQueue {
public:
    explicit BoundingQueue(size_t maxSize)
        : maxSize_(maxSize), inner_(maxSize) {}

    void push(const T& value) {
        std::unique_lock<std::mutex> lock(mutex_);
        notFull_.wait(lock, [this] { return inner_.size() < maxSize_; });
        inner_.push(value);
        notEmpty_.notify_one();
    }

    void push(T&& value) {
        std::unique_lock<std::mutex> lock(mutex_);
        notFull_.wait(lock, [this] { return inner_.size() < maxSize_; });
        inner_.push(std::move(value));
        notEmpty_.notify_one();
    }

    T pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        notEmpty_.wait(lock, [this] { return !inner_.empty(); });
        T val = inner_.front();
        inner_.pop();
        notFull_.notify_one();
        return val;
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return inner_.empty();
    }

    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return inner_.size();
    }

private:
    size_t maxSize_;
    Queue<T> inner_;             
    mutable std::mutex mutex_;
    std::condition_variable notFull_;
    std::condition_variable notEmpty_;
};