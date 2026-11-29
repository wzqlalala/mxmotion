#ifndef MOTION_EXCEPTION_H
#define MOTION_EXCEPTION_H

#include <string>

namespace motion {

/// Class for exceptions for throw() catch() mechanism.
/// Each class can contain a message in form of text.

class MotionException : public std::exception {
  protected:
    std::string m_swhat;

  public:
    /// Constructor for a basic exception: sets the exception
    /// message as a string 'swhat'.
    MotionException(std::string swhat) : m_swhat(swhat){};

    /// 拷贝构造函数
    MotionException(const MotionException& right) : m_swhat(right.what()){};

    /// Assignment = operator
    MotionException& operator=(const MotionException& right) {
        m_swhat = right.what();
        return *this;
    }

    virtual ~MotionException() throw(){};

    virtual const char* what() const throw() { return m_swhat.c_str(); }
};

}  // end namespace motion

#endif
