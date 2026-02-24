#pragma once

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <mutex>
#include <iomanip>
#include <filesystem>

namespace fs = std::filesystem;

struct OHLCBar {
    std::chrono::system_clock::time_point timestamp;
    double open = 0.0, high = 0.0, low = 0.0, close = 0.0;
    long volume = 0;
    int tick_count = 0;

    void update(double price, long vol = 0) {
        if (tick_count == 0) {
            open = high = low = close = price;
        } else {
            if (price > high) high = price;
            if (price < low) low = price;
            close = price;
        }
        volume += vol;
        tick_count++;
    }

    bool isEmpty() const {
        return tick_count == 0;
    }
};

enum class Timeframe {
    SEC_30 = 30,
    MIN_1 = 60,
    MIN_5 = 300,
    HOUR_1 = 3600,
};

class OHLCBarAggregator {
public:
    OHLCBarAggregator() {
        if (!fs::exists("./ohlc_data")) {
            fs::create_directories("./ohlc_data");
        }
        m_timeframes = {Timeframe::SEC_30, Timeframe::MIN_1, Timeframe::MIN_5, Timeframe::HOUR_1};
    }

    void onPrice(const std::string& symbol, double price, long volume) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto now = std::chrono::system_clock::now();
        auto epoch = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();

        for (auto tf : m_timeframes) {
            int seconds = static_cast<int>(tf);
            long long bucket = (epoch / seconds) * seconds;
            auto bucket_tp = std::chrono::system_clock::from_time_t(bucket);

            auto& bar = m_bars[symbol][tf];

            if (!bar.isEmpty() && bar.timestamp != bucket_tp) {
                saveToCSV(symbol, tf, bar);
                bar = OHLCBar(); // Reset
            }

            if (bar.isEmpty()) {
                bar.timestamp = bucket_tp;
            }
            bar.update(price, volume);
        }
    }

    void flushAll() {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& symbol_pair : m_bars) {
            for (auto& tf_pair : symbol_pair.second) {
                if (!tf_pair.second.isEmpty()) {
                    saveToCSV(symbol_pair.first, tf_pair.first, tf_pair.second);
                }
            }
        }
    }

    void printCurrentState() {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::cout << "\n--- Current OHLC State ---" << std::endl;
        for (auto& symbol_pair : m_bars) {
            std::cout << "Symbol: " << symbol_pair.first << std::endl;
            for (auto& tf_pair : symbol_pair.second) {
                const auto& bar = tf_pair.second;
                if (!bar.isEmpty()) {
                    std::cout << "  TF " << timeframeToString(tf_pair.first) << ": "
                              << "O:" << bar.open << " H:" << bar.high << " L:" << bar.low << " C:" << bar.close 
                              << " V:" << bar.volume << " Ticks:" << bar.tick_count << std::endl;
                }
            }
        }
        std::cout << "--------------------------\n" << std::endl;
    }

private:
    std::string timeframeToString(Timeframe tf) {
        switch (tf) {
            case Timeframe::SEC_30: return "30s";
            case Timeframe::MIN_1: return "1m";
            case Timeframe::MIN_5: return "5m";
            case Timeframe::HOUR_1: return "1h";
            default: return "unknown";
        }
    }

    void saveToCSV(const std::string& symbol, Timeframe tf, const OHLCBar& bar) {
        std::string filename = "./ohlc_data/" + symbol + "_" + timeframeToString(tf) + ".csv";
        std::ofstream file(filename, std::ios::app);
        if (file.is_open()) {
            auto timestamp = std::chrono::duration_cast<std::chrono::seconds>(bar.timestamp.time_since_epoch()).count();
            file << timestamp << ","
                 << std::fixed << std::setprecision(5) << bar.open << ","
                 << bar.high << "," << bar.low << "," << bar.close << ","
                 << bar.volume << "," << bar.tick_count << "\n";
        }
    }

    std::vector<Timeframe> m_timeframes;
    std::map<std::string, std::map<Timeframe, OHLCBar>> m_bars;
    std::mutex m_mutex;
};
