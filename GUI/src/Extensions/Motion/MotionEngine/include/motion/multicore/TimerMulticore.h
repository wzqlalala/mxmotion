#pragma once

#include <map>
#include <iostream>
#include <string>

#include "motion/core/Timer.h"

#include "motion/multicore/MulticoreDefines.h"
#include "motion/math/MulticoreMath.h"

namespace motion {

/// @addtogroup 多核_module
/// @{

/// Wrapper class for a timer object.
struct TimerData {
    TimerData() : runs(0) {}

    void Reset() {
        runs = 0;
        timer.reset();
    }

    double GetSec() { return timer(); }
    double GetMsec() { return timer() * 1000.0; }

    void start() {
        runs++;
        timer.start();
    }
    void stop() { timer.stop(); }

    MotionTimer<double> timer;
    int runs;
};

/// 工具函数 class for managing a collection of timer objects.
class MOTION_MULTICORE_API MotionTimerMulticore {
  public:
    MotionTimerMulticore() : total_timers(0) {}
    ~MotionTimerMulticore() {}

    void AddTimer(const std::string& name) {
        TimerData temp;
        timer_list[name] = temp;
        total_timers++;
    }

    void Reset() {
        for (auto& timer : timer_list) {
            timer.second.Reset();
        }
    }

    void start(const std::string& name) { timer_list.at(name).start(); }

    void stop(const std::string& name) { timer_list.at(name).stop(); }

    // 返回 time associated with a specific timer
    double GetTime(const std::string& name) const {
        if (timer_list.count(name) == 0) {
            return 0;
        }
        return timer_list.at(name).timer();
    }

    // 返回 number of times a specific timer was called
    int GetRuns(const std::string& name) const {
        if (timer_list.count(name) == 0) {
            return 0;
        }
        return timer_list.at(name).runs;
    }

    void PrintReport() const {
        std::cout << "Timer Report:" << std::endl;
        std::cout << "------------" << std::endl;
        for (auto& timer : timer_list) {
            std::cout << "Name:\t" << timer.first << "\t" << timer.second.timer() << "\n";
        }
        std::cout << "------------" << std::endl;
    }

    int total_timers;
    std::map<std::string, TimerData> timer_list;
    std::map<std::string, TimerData>::iterator it;
};

/// @} 多核_module

} // end namespace motion
