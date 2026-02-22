#pragma once
#include <memory>
#include <stdexcept>
#include <utility>

// CAPACITY is always power of 2, for modulo-optimisation.
template<typename T>
class Queue {
public:
    Queue()
        : capacity_(INITIAL_CAPACITY),
          size_(0),
          front_(0),
          back_(0),
          data_(std::make_unique<T[]>(capacity_)) {}

    explicit Queue(size_t capacity)
        : capacity_(capacity),
          size_(0),
          front_(0),
          back_(0),
          data_(std::make_unique<T[]>(capacity)) {}

    Queue(const Queue& other)
        : capacity_(other.capacity_),
          size_(other.size_),
          front_(0),
          back_(other.size_),
          data_(std::make_unique<T[]>(capacity_)) {
        for (size_t i = 0; i < size_; ++i)
            data_[i] = other.data_[(other.front_ + i) % other.capacity_];
    }

    Queue(Queue&& other) noexcept = default;

    Queue& operator=(Queue other) {
        swap(*this, other);
        return *this;
    }

    friend void swap(Queue& a, Queue& b) noexcept {
        using std::swap;
        swap(a.capacity_, b.capacity_);
        swap(a.size_, b.size_);
        swap(a.front_, b.front_);
        swap(a.back_, b.back_);
        swap(a.data_, b.data_);
    }

    void push(const T& value) {
        ensure_capacity();
        data_[back_] = value;
        back_ = (back_ + 1) & (capacity_ - 1);
        ++size_;
    }

    void push(T&& value) {
        ensure_capacity();
        data_[back_] = std::move(value);
        back_ = (back_ + 1) & (capacity_ - 1);
        ++size_;
    }

    void pop() {
        if (empty())
            throw std::out_of_range("Queue is empty");

        front_ = (front_ + 1) & (capacity_ - 1);
        --size_;
    }

    T& front() {
        if (empty())
            throw std::out_of_range("Queue is empty");
        return data_[front_];
    }

    const T& front() const {
        if (empty())
            throw std::out_of_range("Queue is empty");
        return data_[front_];
    }

    bool empty() const noexcept {
        return size_ == 0;
    }

    size_t size() const noexcept {
        return size_;
    }

private:
    void ensure_capacity() {
        if (size_ < capacity_)
            return;

        size_t new_capacity = capacity_ * 2;
        auto new_data = std::make_unique<T[]>(new_capacity);

        for (size_t i = 0; i < size_; ++i)
            new_data[i] = std::move(data_[(front_ + i) % capacity_]);

        data_ = std::move(new_data);
        capacity_ = new_capacity;
        front_ = 0;
        back_ = size_;
    }

private:
    static constexpr size_t INITIAL_CAPACITY = 8;

    size_t capacity_;
    size_t size_;
    size_t front_;
    size_t back_;
    std::unique_ptr<T[]> data_;
};
