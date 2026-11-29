#ifndef MOTION_C_SWEEPANDPRUNE_H
#define MOTION_C_SWEEPANDPRUNE_H

#if (_MSC_VER >= 1200)
#pragma warning(4 : 4786)
#endif

#include "motion/collision/edgetempest/CBroadPhaseCollider.h"
#include "motion/geometry/Geometry.h"

#ifdef COMPILER_GCC
#include <ext/hash_map>
namespace motionhash = ::__gnu_cxx;
#else
#include <hash_map>
namespace motionhash = ::stdext;  // NOTE: in Visual C++ Toolkit 2003 is ::std;
#endif

namespace motion {
namespace collision {

///
/// 类： the 'sweep and prune' broad-phase collision.
///  This phase organizes all the min-max endpoints of the
/// AABB boxes of bodies into three sorted lists for the
/// x,y,z world axes. Overlapping pairs are roughly
/// detected in quasi-linear time during the sorting operation,
/// which is almost linear especially if a previous sorting is
/// available (i.e.: please exploit coherence as much as possible)
///  This algorithm uses an hash search to store/retrieve the
/// partial overlaps, for maximum speed efficiency - however it
/// may need lot of memory for storing the partial overlaps, when
/// number of objects is high (>1000).
///

template <class model_type>
class MotionSweepAndPrune : public MotionBroadPhaseCollider<model_type> {
  protected:
    typedef typename MotionIntervalEndpoint<model_type> MotionEndPoint;
    typedef typename std::list<MotionEndPoint*> MotionAxisOfCoordinates;
    typedef typename motionhash::hash_map<unsigned int, MotionMates<model_type>*> MotionMatesPtrMap;

    MotionAxisOfCoordinates m_axisX;  ///< X-Axis. The x-coordinates of AABB interval endpoints.
    MotionAxisOfCoordinates m_axisY;  ///< Y-Axis. The y-coordinates of AABB interval endpoints.
    MotionAxisOfCoordinates m_axisZ;  ///< Z-Axis. The z-coordinates of AABB interval endpoints.

    MotionMatesPtrList m_reported;  ///< A list containing the currently reported overlaps.

    MotionMatesPtrMap m_mates;  ///< An hash map with partial overlaps (only true overlaps if their counter =3)

  public:
    /// Constructor
    MotionSweepAndPrune(){};

    /// Destructor
    virtual ~MotionSweepAndPrune(void) {
        removeAllChMates();  // this because mates were instanced
    }

    /// Clears all data instanced by this algorithm.
    virtual void Clear(void) {
        m_axisX.clear();
        m_axisY.clear();
        m_axisZ.clear();
        m_reported.clear();
        removeAllChMates();
    };

    /// Adds a 碰撞模型 to the broad-phase
    /// engine (custom data may be allocated).
    virtual void Add(model_type* model) {
        m_axisX.push_back(&model->m_absoluteAABB.m_beginX);
        m_axisX.push_back(&model->m_absoluteAABB.m_endX);
        m_axisY.push_back(&model->m_absoluteAABB.m_beginY);
        m_axisY.push_back(&model->m_absoluteAABB.m_endY);
        m_axisZ.push_back(&model->m_absoluteAABB.m_beginZ);
        m_axisZ.push_back(&model->m_absoluteAABB.m_endZ);
    };

    /// Removes a 碰撞模型 from the broad-phase
    /// engine (custom data may be deallocated).
    virtual void Remove(model_type* model) {
        // assert(m_configuration);
        m_axisX.remove(&model->m_absoluteAABB.m_beginX);
        m_axisX.remove(&model->m_absoluteAABB.m_endX);
        m_axisY.remove(&model->m_absoluteAABB.m_beginY);
        m_axisY.remove(&model->m_absoluteAABB.m_endY);
        m_axisZ.remove(&model->m_absoluteAABB.m_beginZ);
        m_axisZ.remove(&model->m_absoluteAABB.m_endZ);

        // Delete references in reported pairs
        MotionMatesPtrList::iterator repmates = m_reported.begin();
        while (repmates != m_reported.end()) {
            MotionMates<model_type>* mymates = *repmates;
            if ((mymates->GetModelA() == model) || (mymates->GetModelB() == model)) {
                MotionMatesPtrList::iterator delmates = repmates;
                repmates++;
                m_reported.erase(delmates);
            } else {
                repmates++;
            }
        }

        // Delete references in partial pairs
        MotionMatesPtrMap::iterator mates = m_mates.begin();
        while (mates != m_mates.end()) {
            if ((mates->second->GetModelA() == model) || (mates->second->GetModelB() == model)) {
                MotionMatesPtrMap::iterator delmates = mates;
                mates++;
                delete delmates->second;  // also delete allocated mates data!
                m_mates.erase(delmates);
            } else {
                mates++;
            }
        }
    };

    /// Run the 'sweep and prune' algorithm, which finds the
    /// overlapping pairs of 包围盒es using three sort operations.
    /// If you call this function mutiple times, the execution
    /// time will be really small, because x,y,z lists usually change
    /// few intervals, so sorting takes few operations (exploits time coherency)
    /// After the algorithm has run, you can look into the list of
    /// reported pairs using the GetReportedMates()
    virtual void Run() {
        sort(m_axisX);
        sort(m_axisY);
        sort(m_axisZ);

        // purgeUnusedChMates();
    };

    /// After the 宽相碰撞检测 algorithm has run, you can use
    /// this method to access the list with the reported pairs of
    /// overlapping models.
    virtual MotionMatesPtrList& GetReportedMates() { return m_reported; }

  private:
    /// 获取 connection between two bodies A and B, using the
    /// hash mapping, to avoid linear time complexity.
    MotionMates<model_type>* getChMates(model_type* A, model_type* B) {
        assert(A);
        assert(B);
        assert(A != B);
        typename MotionMatesPtrMap::iterator mates = m_mates.find(MotionMates<model_type>::getHashkey(A, B));
        if (mates == m_mates.end())
            return 0;
        return mates->second;
    };

    /// Store the connection between two bodies A and B, using the
    /// hash mapping, to avoid linear time complexity.
    MotionMates<model_type>* addChMates(model_type* A, model_type* B) {
        assert(A);
        assert(B);
        assert(A != B);
        assert(m_mates.find(MotionMates<model_type>::getHashkey(A, B)) == m_mates.end());
        MotionMates<model_type>* mates = new MotionMates<model_type>(A, B);
        m_mates.insert(std::pair<unsigned int, MotionMates<model_type>*>(mates->getHashkey(), mates));
        return mates;
    };

    void removeAllChMates() {
        MotionMatesPtrMap::iterator mates = m_mates.begin();
        while (mates != m_mates.end()) {
            delete mates->second;
            mates++;
        }

        m_mates.clear();

        //*****TO CHECK****
    }

    void purgeUnusedChMates() {
        MotionMatesPtrMap::iterator mates = m_mates.begin();
        while (mates != m_mates.end()) {
            if (mates->second->m_snp_axis_overlap_count == 0) {
                MotionMatesPtrMap::iterator delmates = mates;
                mates++;
                delete delmates->second;
                m_mates.erase(delmates);
            } else {
                mates++;
            }
        }
    }

  protected:
    /// Coordinate Sorting Algorithm.
    /// Performs custom (non STL) list sorting
    void sort(MotionAxisOfCoordinates& axis) {
        if (axis.empty())
            return;
        typename MotionAxisOfCoordinates::iterator left;
        typename MotionAxisOfCoordinates::iterator right;
        typename MotionAxisOfCoordinates::iterator scan = axis.begin();
        left = scan;
        ++scan;

        //--- Scan list from left to right
        for (; scan != axis.end();) {
            right = scan;
            ++right;
            //--- Check if we encountered an element that was smaller
            //--- than its left neighbor
            if (isWrong(*left, *scan)) {
                //--- If so we continuously swap the element to the left
                //--- in the list until its left neighbor is no longer
                //--- bigger than itself
                typename MotionAxisOfCoordinates::iterator _right;
                typename MotionAxisOfCoordinates::iterator _left;
                _right = scan;
                _left = left;
                do {
                    // Boxes was crossing: test if 宽相碰撞检测 collision
                    // must be reported
                    swapAction(*_left, *_right);
                    // std::iter_swap(_right,_left); //***vc6
                    std::swap(*_right, *_left);  //***vc2003
                    _right = _left;
                    if (_left == axis.begin())
                        break;
                    --_left;
                } while (isWrong(*_left, *_right));
            }
            //--- Now we can pick up the overall left-to-right scan again
            left = scan;
            scan = right;
        }
    };

    /// Wrongly Sorted Query Method.
    /// Computes whatever the two end
    /// points appears in the proper order along a
    /// coordinate axis.
    ///
    /// @param left     A pointer to the endpoint that has the
    ///                 left position in the list (head is assumed
    ///                 to be left most and tail rightmost).
    /// @param right    A pointer to the endpoint that has the
    ///                 right position in the list.
    ///
    /// @return         If left and right should be swapped
    ///                 then the return value it true otherwise
    ///                 it is false.

    const bool isWrong(MotionEndPoint* left, MotionEndPoint* right) {
        //--- Values must be sorted in increasing order from left to right
        if (right->m_value < left->m_value)
            return true;
        //--- Endpoints must be sorted so ``begin '' comes before ``end''
        if (right->m_value == left->m_value) {
            if ((right->m_type == 0) && (left->m_type == 1))
                return true;
        }
        return false;
    };

    /// Swap Action.
    /// NOTE: The method is called before the actual swap!!!
    ///
    /// The method is assumed to perform all the appropriate
    /// semantic actions, corresponding to the swap.
    ///
    /// @param left     A pointer to the endpoint that has the
    ///                 left position in the list (head is assumed
    ///                 to be left most and tail rightmost).
    /// @param right    A pointer to the endpoint that has the
    ///                 right position in the list.

    void swapAction(MotionEndPoint* left, MotionEndPoint* right) {
        MotionMates<model_type>* mates = this->getChMates(left->m_model, right->m_model);
        if (mates == 0) {
            mates = this->addChMates(left->m_model, right->m_model);
        }

        if ((left->m_type == 1) && (right->m_type == 0)) {
            ++(mates->m_snp_axis_overlap_count);
            if (mates->m_snp_axis_overlap_count == 3) {
                mates->m_snp_reported_overlap = m_reported.insert(m_reported.end(), mates);
                mates->m_snp_overlap_reported = true;
            }
        }

        if ((left->m_type == 0) && (right->m_type == 1)) {
            --(mates->m_snp_axis_overlap_count);
            if (mates->m_snp_axis_overlap_count == 2) {
                if (mates->m_snp_overlap_reported) {
                    m_reported.erase(mates->m_snp_reported_overlap);
                    mates->m_snp_overlap_reported = false;
                }
            }
        }
    };

  public:
    const double getMin(MotionAxisOfCoordinates& axis) { return (axis.front())->m_value; };
    const double getMax(MotionAxisOfCoordinates& axis) { return (axis.back())->m_value; };

    /// Debugging test tool:  consistency test method (for a single axis)
    const bool isConsistent(MotionAxisOfCoordinates& axis) {
        if (axis.empty())
            return true;
        typename MotionAxisOfCoordinates::iterator scan = axis.begin();
        typename MotionAxisOfCoordinates::iterator right = scan;
        ++right;
        for (; right != axis.end();) {
            if ((*scan)->m_value > (*right)->m_value)
                return false;
            scan = right;
            ++right;
        }
        return true;
    };

    const bool isConsistentX() { return isConsistent(this->m_axisX); }
    const bool isConsistentY() { return isConsistent(this->m_axisY); }
    const bool isConsistentZ() { return isConsistent(this->m_axisZ); }
    int nEndpointsX() { return m_axisX.size(); }
    int nEndpointsY() { return m_axisY.size(); }
    int nEndpointsZ() { return m_axisZ.size(); }
    int nReported() { return m_reported.size(); }
    int nMates() { return m_mates.size(); }

};  // end of s&p class

}  // end namespace collision
}  // end namespace motion

#endif
