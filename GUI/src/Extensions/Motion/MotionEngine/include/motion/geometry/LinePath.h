#ifndef MOTION_C_LINEPATH_H
#define MOTION_C_LINEPATH_H

#include <cmath>

#include "motion/geometry/Line.h"

namespace motion {
namespace geometry {

/// Geometric object representing an sequence of other MotionLine objects,
/// The MotionLine objects are assumed to be properly concatenated and to have C0 continuity.
class MotionApi MotionLinePath : public MotionLine {
  public:
    std::vector<std::shared_ptr<MotionLine> > lines;
    std::vector<double> end_times;
    std::vector<double> durations;

  public:
    MotionLinePath() {}
    MotionLinePath(const MotionLinePath& source);
    ~MotionLinePath() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinePath* Clone() const override { return new MotionLinePath(*this); }

    virtual GeometryType GetClassType() const override { return LINE_PATH; }

    virtual int Get_complexity() const override { return 2; }

    /// Return curve length.
    /// Sampling does not matter.
    virtual double Length(int sampling) const override;

    /// Curve evaluation (only parU is used, in 0..1 range)
    virtual void Evaluate(MotionVector<>& pos, const double parU) const override;

    /// 返回 start point of the line.
    virtual MotionVector<> GetEndA() const override { return (lines.front())->GetEndA(); }

    /// 返回 end point of the line.
    virtual MotionVector<> GetEndB() const override { return (lines.back())->GetEndB(); }

    /// Get count of sub-lines that have been added:
    size_t GetSubLinesCount() { return lines.size(); }

    /// Access the nth line
    std::shared_ptr<MotionLine> GetSubLineN(size_t n) { return lines[n]; }

    /// 获取 nth line duration
    double GetSubLineDurationN(size_t n) { return durations[n]; }

    /// 设置 nth line duration
    void SetSubLineDurationN(size_t n, double mduration);

    /// Queue a line (push it back to the array of lines)
    void AddSubLine(std::shared_ptr<MotionLine> mline,  ///< line to add
                    double duration = 1             ///< duration of the abscyssa when calling the Evaluate() function
    );

    /// Queue a line (push it back to the array of lines)
    void AddSubLine(MotionLine& mline,       ///< line to add
                    double duration = 1  ///< duration of the abscyssa when calling the Evaluate() function
    );

    /// Insert a line at a specified index  n  in line array.
    /// Note that  n  cannot be higher than GetLineCount().
    void InsertSubLine(size_t n,                       ///< index of line, 0 is first, etc.
                       std::shared_ptr<MotionLine> mline,  ///< line to add
                       double duration = 1  ///< duration of the abscyssa when calling the Evaluate() function
    );

    /// Insert a line at a specified index  n  in line array.
    /// Note that  n  cannot be higher than GetLineCount().
    void InsertSubLine(size_t n,            ///< index of line, 0 is first, etc.
                       MotionLine& mline,       ///< line to add
                       double duration = 1  ///< duration of the abscyssa when calling the Evaluate() function
    );

    /// Erase a line from a specified index  n  in line array.
    /// Note that  n  cannot be higher than GetLineCount().
    void EraseSubLine(size_t n  //<<< index of line, 0 is first, etc.
    );

    /// Tells the duration of the path, sum of the durations of all sub-lines.
    /// This is useful because ifyou use the Evaluate() function on the path, the U
    /// parameter should range between 0 and the max duration.
    double GetPathDuration() const;

    /// Shrink or stretch all the durations of the sub-lines so that the
    /// total duration of the path is equal to a specified value.
    /// For example, you can normalize to 1 so you can use Evaluate() with U in
    /// the 0..1 range like with other lines.
    void SetPathDuration(double mUduration);

    /// Check if the path is topologically connected,
    /// i.e. if all the sub lines are queued to have C0 continuity
    double GetContinuityMaxError() const;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLinePath, 0)

}  // end namespace motion

#endif
