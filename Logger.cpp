#include "boundingQueue.cpp"
#include <thread>
#include <fstream>
#include <string>
#include <iostream>

class Logger {
public:
    explicit Logger(const std::string& filename, size_t queueCapacity = 1024)
        : queue_(queueCapacity)
    {
        file_.open(filename, std::ios::app);  
        if (!file_.is_open())
            throw std::runtime_error("Logger: could not open file: " + filename);

        consumerThread_ = std::thread(&Logger::consume, this);
    }

    ~Logger() {
        // Poison Pill
        queue_.push("");

        if (consumerThread_.joinable())
            consumerThread_.join();

        file_.close();
    }

    void log(const std::string& message) {
        queue_.push(message);
    }

    void log(std::string&& message) {
        queue_.push(std::move(message));
    }

private:
    void consume() {
        while (true) {
            std::string msg = queue_.pop();

            if (msg.empty())
                break;

            file_ << msg << '\n';

            //Force OS to flush its internal buffer to disk immediately.
            file_.flush();

            if (file_.fail()) {
            std::cerr << "\n[FATAL] Disk I/O failed! Stream broken at message: " << msg << "\n";
            break; 
        }
        }
    }

    BoundingQueue<std::string> queue_;          
    std::ofstream              file_;          
    std::thread                consumerThread_; 
};
