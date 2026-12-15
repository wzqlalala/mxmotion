#ifndef MOTION_C_BRUTEFORCE_H
#define MOTION_C_BRUTEFORCE_H

#include "motion/geometry/Geometry.h"
#include "motion/collision/edgetempest/CBroadPhaseCollider.h"

namespace motion {
namespace collision {

///
/// The 'brute force' broad-phase exploits a bad
/// combinatorial complexity. Therefore it is here just
/// for benchmark and profiling.
///

template <class model_type>
class MotionBruteForce : public MotionBroadPhaseCollider<model_type> {
  protected:
    MotionMatesPtrList m_reported;        ///< A list containing all possible overlaps
    std::list<model_type*> m_models;  ///< A list of inserted models

  public:
    MotionBruteForce(){};
    virtual ~MotionBruteForce() { Clear(); };

    /// Clears all data instanced by this algorithm.
    virtual void Clear(void) {
        m_models.clear();

        while (!m_reported.empty()) {
            std::list<MotionMates<model_type>*>::iterator mates = m_reported.begin();
            delete *mates;
            m_reported.erase(mates);
        }
        m_reported.clear();  // unuseful?
    }

    /// Adds a 碰撞模型 to the broad-phase
    /// engine (custom data may be allocated).
    virtual void Add(model_type* model) {
        std::list<model_type*>::iterator pastmodel = m_models.begin();
        while (pastmodel != m_models.end()) {
            MotionMates<model_type>* newmates = new MotionMates<model_type>(*pastmodel, model);
            m_reported.push_back(newmates);
            pastmodel++;
        }

        m_models.push_back(model);
    }

    /// Removes a single 碰撞模型 from the broad-phase
    /// engine (custom data may be deallocated).
    //***TO CHECK***
    virtual void Remove(model_type* model) {
        m_models.remove(model);

        MotionMatesPtrList::iterator imate = m_reported.begin();
        while (imate != m_reported.end()) {
            if (((*imate)->GetModelA() == model) || ((*imate)->GetModelB() == model)) {
                MotionMatesPtrList::iterator idelmate = imate;
                imate++;
                delete (*idelmate);
                m_reported.erase(idelmate);
            } else
                imate++;
        }
    }

    /// Run the 'brute force' algorithm, which finds the
    /// overlapping pairs of 包围盒es
    virtual void Run(){// nothing to do because overlaps are already instanced at 'Add() time..
    };

    /// After the 宽相碰撞检测 algorithm has run, you can use
    /// this method to access the list with the reported pairs of
    /// overlapping models.
    virtual MotionMatesPtrList& GetReportedMates() { return m_reported; };
};

}  // end namespace collision
}  // end namespace motion

#endif
