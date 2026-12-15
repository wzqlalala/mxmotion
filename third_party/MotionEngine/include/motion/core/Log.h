#ifndef MOTION_LOG_H
#define MOTION_LOG_H

#include <cassert>

#include "motion/core/Stream.h"
#include "motion/core/ApiCE.h"

namespace motion {

/// 基类 for output of errors, messages, warnings, etc.
/// (logging class). Must be specialized for specific output,
/// for example output to console, to windows, etc. by inheriting
/// custom classes. See below, an example for logging to std::cout

class MotionApi MotionLog : public MotionStreamOutAscii {
  public:
    /// There are different levels of log messages. This is
    /// indifferent for the base class, but more sophisticated
    /// specializations of the MotionLog class may handle message output
    /// in different ways (for example a MotionLogForGUIapplication may
    /// print logs in STATUS level only to the bottom of the window, etc.)
    enum eMotionLogLevel { CHERROR = 0, CHWARNING, CHMESSAGE, CHSTATUS, CHQUIET };

  protected:
    eMotionLogLevel current_level;
    eMotionLogLevel default_level;

    /// Creates the MotionLog, and sets the level at MESSAGE
    MotionLog();

  public:
    /// Forces output of message buffers, if any.
    /// Also, should restore the default eMotionLogLevel
    /// This base class does pretty nothing, but inherited classes
    /// should override this method with more specific implementations.
    virtual void Flush() { RestoreDefaultLevel(); };

    /// 设置 default level, to be used from now on.
    void SetDefaultLevel(eMotionLogLevel mlev) { default_level = mlev; };

    /// 设置 current level, to be used until new flushing.
    void SetCurrentLevel(eMotionLogLevel mlev) { current_level = mlev; };

    /// 获取 current level
    eMotionLogLevel GetCurrentLevel() { return current_level; };

    /// Restore the default level.
    void RestoreDefaultLevel() { current_level = default_level; };

    /// Using the - operator is easy to set the status of the
    /// log, so in you code you can write, for example:
    ///   GetLog() - MotionLog::CHERROR << "a big error in " << mynumber << " items \n" ;
    MotionLog& operator-(eMotionLogLevel mnewlev);

    /// Prints current time to the log
    // void PrintCurTime();

  private:
};

////////////////////////////////////////////////////////
//  LOG TO CONSOLE
//
/// Specialized class for logging errors in std::cout.
/// Messages, warnings, etc. go always into the standard console.

class MotionApi MotionLogConsole : public MotionLog, public MotionStreamOstreamWrapper {
  public:
    /// Create default logger: this will use the std::cout
    MotionLogConsole() : MotionStreamOstreamWrapper(&std::cout) {}

    virtual ~MotionLogConsole(){};

    /// Redirect output stream to file wrapper.
    virtual void Output(const char* data, size_t n) {
        if (current_level != CHQUIET)
            MotionStreamOstreamWrapper::Write(data, n);
    }

  private:
};

////////////////////////////////////////////////////////
////////////////////////////////////////////////////////

/// Global function to get the current MotionLog object
MotionApi MotionLog& GetLog();

/// Global function to set another MotionLog object as current 'global' logging system.
/// For example, a plugin developer may like to see logs on a GUI dialog: if so, he
/// can inherit a specialized MotionLog class (overriding the Output() function) and
/// use the SetLog() function to have it available all times.
/// Doing so, in your code you can write, for example:
///
///   motion::GetLog() << "message";
///

MotionApi void SetLog(MotionLog& new_logobject);

/// Global function to set the default MotionLogConsole output to std::output.
MotionApi void SetLogDefault();

}  // end namespace motion

#endif
