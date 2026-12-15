#ifndef MOTION_FUNCT_SEQUENCE_H
#define MOTION_FUNCT_SEQUENCE_H

#include <list>
#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Node for the list of functions in a MotionFunction_Sequence object.
class MotionApi MotionFseqNode {
  public:
    std::shared_ptr<MotionFunction> fx;
    double duration;
    double weight;
    double t_start;
    double t_end;
    double Iy;
    double Iydt;
    double Iydtdt;
    bool y_cont;
    bool ydt_cont;
    bool ydtdt_cont;

    void SetDuration(double mdur);
    void SetTend(double mt_end) {
        t_end = mt_end;
        if (t_end < t_start)
            t_end = t_start;
        duration = t_end - t_start;
    }

    MotionFseqNode();
    MotionFseqNode(std::shared_ptr<MotionFunction> myfx, double mdur);
    MotionFseqNode(const MotionFseqNode& other);
    ~MotionFseqNode() {}

    /// Method to allow serialization of transient data to archives.
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    void ArchiveIN(MotionArchiveIn& marchive);
};

MOTION_CLASS_VERSION(MotionFseqNode, 0)

/// Sequence function:
///   `y = sequence_of_functions(f1(y), f2(y), f3(y))`
/// All other function types can be inserted into this.
/// This function is very important because very complex motion
/// laws can be created by sequencing many basic MotionFunctions.
class MotionApi MotionFunction_Sequence : public MotionFunction {
  private:
    std::list<MotionFseqNode> functions;  ///< the list of sub functions
    double start;                     ///< start time for sequence

  public:
    MotionFunction_Sequence() : start(0) {}
    MotionFunction_Sequence(const MotionFunction_Sequence& other);
    ~MotionFunction_Sequence() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Sequence* Clone() const override { return new MotionFunction_Sequence(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_SEQUENCE; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    /// The sequence of functions starts at this x value.
    void Set_start(double m_start) { start = m_start; }
    double Get_start() const { return start; }

    /// Access the list of the sub-functions.
    std::list<MotionFseqNode>& Get_list() { return functions; }

    /// Scans all the seq.of functions and setup the timings and continuity
    /// offsets, to satisfy all constraints.
    /// This must be called whenever a new function is inserted, or its
    /// timing and continuity constraints are changed.
    void Setup();

    /// Insert function after the fx with defined "position" index in list.
    ///  - If index is higher than available objects, it simply goes to the end.
    ///  - If index = 0 insert at the beginning,
    ///  - If index = -1 insert at the end.
    /// Inserted functions will be deleted automatically when this object will be deleted.
    /// The fx segment has its own 'weight': use 1.0 for default, or different weights
    /// if you want that Get_weight() will give different results depending on the "x" parameter.
    /// Set c0=true if you want to force C0 continuity with previous function (an offset
    /// will be implicitly added to the function, as y=f(x)+Offset). Same for C1 and C2 continuity,
    /// using c1 and c2 flags.
    bool InsertFunct(std::shared_ptr<MotionFunction> myfx,  ///< the function to insert
                     double duration,                   ///< duration of the time segment for this function
                     double weight = 1,                 ///< optional weight scalar
                     bool c0 = false,                   ///< impose continuity to previous f() by offsetting/slanting
                     bool c1 = false,                   ///< impose continuity to previous f() by offsetting/slanting
                     bool c2 = false,                   ///< impose continuity to previous f() by offsetting/slanting
                     int position = -1                  ///< position index, 0,1,2,3.. (if -1 insert at the end)
    );

    /// Remove and deletes function with defined "position", and returns true.
    ///	 - If position = 0, removes always head (beginning),
    ///  - If position = -1 removes tail (end).
    ///  - If position > max number of current nodes, removes tail anyway, but returns false.
    bool KillFunct(int position);

    /// 返回 MotionFunction with given "position".
    ///  - If position = 0, returns always head (beginning),
    ///  - If position = -1 returns tail (end).
    ///  - If position > max number of current nodes, returns tail fx anyway.
    std::shared_ptr<MotionFunction> GetNthFunction(int position);

    /// As above, but returns the function node (containing function pointer,
    /// function duration, continuity flags with previous node, etc.)
    MotionFseqNode* GetNthNode(int position);

    /// As above, but returning duration. (return value is reference, so it
    /// can be also changed later, but remember Setup() for the
    /// MotionFunction_Sequence after you modified this return value by reference ***TO DO***).
    /// If no function, returns 0.
    double GetNthDuration(int position);

    virtual double Get_weight(double x) const override;

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    virtual int HandleNumber() const override;
    virtual bool HandleAccess(int handle_id, double mx, double my, bool set_mode) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

}  // end namespace motion

#endif
