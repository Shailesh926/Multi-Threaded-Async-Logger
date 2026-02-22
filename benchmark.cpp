#include "Logger.cpp"
#include <iostream>
#include <chrono>
#include <string>
#include <vector>
#include <thread>
#include <atomic>

int main() {
    const int NUM_THREADS = 4;
    const int MSGS_PER_THREAD = 250'000;
    const int TOTAL_MSGS = NUM_THREADS * MSGS_PER_THREAD;
    
    std::string test_msg = "Order matched: BUY 100 AAPL @ 150.25 | TS: 123456789";
    
    std::chrono::high_resolution_clock::time_point start_push, end_push, end_flush;

    {
        // Capacity is 2^21 
        Logger logger("benchmark_mt.log", 1048576 * 2); 

        std::atomic<bool> start_gun{false};
        std::vector<std::thread> producers;

        std::cout << "Spawning " << NUM_THREADS << " producer threads...\n";

        for (int i = 0; i < NUM_THREADS; ++i) {
            producers.emplace_back([&logger, &start_gun, test_msg, MSGS_PER_THREAD, i]() {
                
                std::string thread_msg = "[Producer " + std::to_string(i) + "] " + test_msg;

                // Spin-Wait
                while (!start_gun.load(std::memory_order_acquire)) {
                    std::this_thread::yield(); 
                }
                
                for (int j = 0; j < MSGS_PER_THREAD; ++j) {
                    logger.log(thread_msg); 
                }
            });
        }

        // Give OS time to initialize all threads
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        std::cout << "Firing starting gun...\n";
        
        start_push = std::chrono::high_resolution_clock::now();
        
        start_gun.store(true, std::memory_order_release); 

        for (auto& t : producers) {
            t.join();
        }
        
        end_push = std::chrono::high_resolution_clock::now();
        
        std::cout << "All threads finished pushing. Waiting for background disk flush...\n";
    }
    end_flush = std::chrono::high_resolution_clock::now();

    auto push_time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end_push - start_push).count();
    auto flush_time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end_flush - end_push).count();   
    
    std::cout << "\n--- Multi-Threaded Benchmark Results ---\n";
    std::cout << "Total Logs Pushed:  " << TOTAL_MSGS << "\n";
    std::cout << "Threads Competing:  " << NUM_THREADS << "\n";
    std::cout << "Total Enqueue Time: " << push_time_ms << " ms\n";
    
    if (push_time_ms > 0) {
        std::cout << "Throughput:         " << (TOTAL_MSGS / (push_time_ms / 1000.0)) << " messages/second\n";
        std::cout << "Avg latency per log:" << (push_time_ms * 1000.0 / TOTAL_MSGS) << " microseconds\n";
    } else {
        std::cout << "Push time < 1ms, cannot calculate accurate throughput/latency without nanosecond precision.\n";
    }
    
    std::cout << "Flush Time:         " << flush_time_ms << " ms\n";    
    
    return 0;
}