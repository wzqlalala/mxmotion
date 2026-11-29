#ifndef MOTION_LOADERU_H
#define MOTION_LOADERU_H

#include "motion/physics/Loader.h"

namespace motion {

/// Class of loaders for MotionLoadableU objects (which support line loads).

class MotionLoaderU : public MotionLoader {
  public:
    typedef MotionLoadableU type_loadable;

    std::shared_ptr<MotionLoadableU> loadable;

    MotionLoaderU(std::shared_ptr<MotionLoadableU> mloadable) : loadable(mloadable) {}
    virtual ~MotionLoaderU() {}

    /// Children classes must provide this function that evaluates F = F(u)
    /// This will be evaluated during ComputeQ() to perform integration over the domain.
    virtual void ComputeF(const double U,        ///< parametric coordinate in line
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) = 0;

    void SetLoadable(std::shared_ptr<MotionLoadableU> mloadable) { loadable = mloadable; }
    virtual std::shared_ptr<MotionLoadable> GetLoadable() override { return loadable; }
    std::shared_ptr<MotionLoadableU> GetLoadableU() { return loadable; }
};

/// Class of loaders for MotionLoadableU objects (which support line loads), for loads of distributed type,
/// so these loads will undergo Gauss quadrature to integrate them in the surface.

class MotionLoaderUdistributed : public MotionLoaderU {
  public:
    MotionLoaderUdistributed(std::shared_ptr<MotionLoadableU> mloadable) : MotionLoaderU(mloadable) {}
    virtual ~MotionLoaderUdistributed() {}

    virtual int GetIntegrationPointsU() = 0;

    /// Computes Q = integral (N'*F*detJ du)
    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) override {
        assert(GetIntegrationPointsU() <= MotionQuadrature::GetStaticTables()->Lroots.size());

        Q.setZero(loadable->LoadableGet_ndof_w());
        MotionVectorDynamic<> mF(loadable->Get_field_ncoords());
        mF.setZero();

        const std::vector<double>& Ulroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsU() - 1];
        const std::vector<double>& Uweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsU() - 1];

        MotionVectorDynamic<> mNF(Q.size());  // temporary value for loop

        // Gauss quadrature :  Q = sum (N'*F*detJ * wi)
        for (unsigned int iu = 0; iu < Ulroots.size(); iu++) {
            double detJ;
            // Compute F= F(u)
            this->ComputeF(Ulroots[iu], mF, state_x, state_w);
            // Compute mNF= N(u)'*F
            loadable->ComputeNF(Ulroots[iu], mNF, detJ, mF, state_x, state_w);
            // Compute Q+= mNF detJ * wi
            mNF *= (detJ * Uweight[iu]);
            Q += mNF;
        }
    }
};

/// Class of loaders for MotionLoadableU objects (which support line loads) of atomic type,
/// that is, with a concentrated load in a point Pu.

class MotionLoaderUatomic : public MotionLoaderU {
  public:
    double Pu;

    MotionLoaderUatomic(std::shared_ptr<MotionLoadableU> mloadable) : MotionLoaderU(mloadable), Pu(0) {}

    /// Computes Q = N'*F
    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) override {
        Q.setZero(loadable->LoadableGet_ndof_w());
        MotionVectorDynamic<> mF(loadable->Get_field_ncoords());
        mF.setZero();

        // Compute F=F(u)
        this->ComputeF(Pu, mF, state_x, state_w);

        // Compute N(u)'*F
        double detJ;
        loadable->ComputeNF(Pu, Q, detJ, mF, state_x, state_w);
    }

    /// 设置 position, on the surface where the atomic load is applied
    void SetApplication(double mu) { Pu = mu; }
};

}  // end namespace motion

#endif
