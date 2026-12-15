#ifndef MOTION_OBJECT_H
#define MOTION_OBJECT_H

#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

#include "motion/core/Log.h"
#include "motion/core/Math.h"

#include <vector>

namespace motion {

/// @addtogroup motion_physics
/// @{

// Forward references
class MotionVar;
class MotionTag;

/// 基类 for items which can be named, deleted, copied. etc. as in the editor of a 3d modeler.
class MotionApi MotionObj
{
  public:
    std::string m_name;  ///< name of object
    int m_identifier;    ///< object identifier

  protected:
    double MotionTime;  ///< the time of simulation for the object

  public:
    MotionObj();
    MotionObj(const MotionObj& other);
    virtual ~MotionObj() {}

    /// "Virtual" copy constructor.
    /// Concrete derived classes must implement this.
    virtual MotionObj* Clone() const = 0;

    /// 获取 numerical identifier of the object.
    int GetIdentifier() const { return m_identifier; }
    /// 设置 numerical identifier of the object.
    void SetIdentifier(int id) { m_identifier = id; }

    /// 获取 simulation time of this object
    double GetMotionTime() const { return MotionTime; }
    /// 设置 simulation time of this object.
    void SetMotionTime(double m_time) { MotionTime = m_time; }

    /// 获取 name of the object as C Ascii null-terminated string -for reading only!
    const char* GetName() const { return m_name.c_str(); }
    /// 设置 name of this object, as ascii string
    void SetName(const char myname[]) { m_name = myname; }

    /// 获取 name of the object as C Ascii null-terminated string.
    std::string GetNameString() const { return m_name; }
    /// 设置 name of this object, as std::string
    void SetNameString(const std::string& myname) { m_name = myname; }

    // Set-get generic LONG flags, passed as reference

    void MFlagsSetAllOFF(int& mflag) { mflag = 0; }
    void MFlagsSetAllON(int& mflag) {
        mflag = 0;
        mflag = ~mflag;
    }
    void MFlagSetON(int& mflag, int mask) { mflag |= mask; }
    void MFlagSetOFF(int& mflag, int mask) { mflag &= ~mask; }
    int MFlagGet(int& mflag, int mask) { return (mflag & mask); }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

    // Method to allow mnemonic names in (de)serialization of containers (std::vector, arrays, etc.)
    virtual std::string& ArchiveContainerName() { return m_name; }
};

MOTION_CLASS_VERSION(MotionObj, 0)

// Functions to manipulate STL containers of MotionObj objects

template <class T, class Iterator>
T MotionContainerSearchFromName(const char* m_name, Iterator from, Iterator to) {
    Iterator iter = from;
    while (iter != to) {
        if (!strcmp(m_name, (*iter)->GetName()))
            return (*iter);
        iter++;
    }
    return T(0);
}

template <class T, class Iterator>
T MotionContainerSearchFromID(int myID, Iterator from, Iterator to) {
    Iterator iter = from;
    while (iter != to) {
        if (myID == (*iter)->GetIdentifier())
            return (*iter);
        iter++;
    }
    return T(0);
}

/// @} motion_physics

}  // end namespace motion

#endif
