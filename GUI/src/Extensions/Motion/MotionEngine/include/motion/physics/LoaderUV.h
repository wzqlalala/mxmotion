#ifndef MOTION_LOADERUV_H
#define MOTION_LOADERUV_H

#include "motion/physics/Loader.h"

namespace motion {

/// Class of loaders for MotionLoadableUV objects (which support surface loads).

class MotionLoaderUV : public MotionLoader {
  public:
    typedef MotionLoadableUV type_loadable;

    std::shared_ptr<MotionLoadableUV> loadable;

    MotionLoaderUV(std::shared_ptr<MotionLoadableUV> mloadable) : loadable(mloadable) {}
    virtual ~MotionLoaderUV() {}

    /// Children classes must provide this function that evaluates F = F(u,v)
    /// This will be evaluated during ComputeQ() to perform integration over the domain.
    virtual void ComputeF(const double U,        ///< parametric coordinate in surface
                          const double V,        ///< parametric coordinate in surface
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) = 0;

    void SetLoadable(std::shared_ptr<MotionLoadableUV> mloadable) { loadable = mloadable; }
    virtual std::shared_ptr<MotionLoadable> GetLoadable() override { return loadable; }
    std::shared_ptr<MotionLoadableUV> GetLoadableUV() { return loadable; }
};

/// Class of loaders for MotionLoadableUV objects (which support surface loads), for loads of distributed type,
/// so these loads will undergo Gauss quadrature to integrate them in the surface.

class MotionLoaderUVdistributed : public MotionLoaderUV {
  public:
    MotionLoaderUVdistributed(std::shared_ptr<MotionLoadableUV> mloadable) : MotionLoaderUV(mloadable){};
    virtual ~MotionLoaderUVdistributed() {}

    virtual int GetIntegrationPointsU() = 0;
    virtual int GetIntegrationPointsV() = 0;

    /// Computes Q = integral (N'*F*detJ dudvdz)
    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) override {
        Q.setZero(loadable->LoadableGet_ndof_w());
        MotionVectorDynamic<> mF(loadable->Get_field_ncoords());
        mF.setZero();

        if (!loadable->IsTriangleIntegrationNeeded()) {
            // Case of normal quadrilateral isoparametric coords
            assert(GetIntegrationPointsU() <= MotionQuadrature::GetStaticTables()->Weight.size());
            assert(GetIntegrationPointsV() <= MotionQuadrature::GetStaticTables()->Weight.size());
            const std::vector<double>& Ulroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsU() - 1];
            const std::vector<double>& Uweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsU() - 1];
            const std::vector<double>& Vlroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsV() - 1];
            const std::vector<double>& Vweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsV() - 1];

            MotionVectorDynamic<> mNF(Q.size());  // temporary value for loop

            // Gauss quadrature :  Q = sum (N'*F*detJ * wi*wj)
            for (unsigned int iu = 0; iu < Ulroots.size(); iu++) {
                for (unsigned int iv = 0; iv < Vlroots.size(); iv++) {
                    double detJ;
                    // Compute F= F(u,v)
                    this->ComputeF(Ulroots[iu], Vlroots[iv], mF, state_x, state_w);
                    // Compute mNF= N(u,v)'*F
                    loadable->ComputeNF(Ulroots[iu], Vlroots[iv], mNF, detJ, mF, state_x, state_w);
                    // Compute Q+= mNF detJ * wi*wj
                    mNF *= (detJ * Uweight[iu] * Vweight[iv]);
                    Q += mNF;
                }
            }
        } else {
            // case of triangle: use special 3d quadrature tables (given U,V,W orders, use the U only)
            assert(GetIntegrationPointsU() <= MotionQuadrature::GetStaticTablesTriangle()->Weight.size());
            const std::vector<double>& Ulroots = MotionQuadrature::GetStaticTablesTriangle()->LrootsU[GetIntegrationPointsU() - 1];
            const std::vector<double>& Vlroots = MotionQuadrature::GetStaticTablesTriangle()->LrootsV[GetIntegrationPointsU() - 1];
            const std::vector<double>& weight = MotionQuadrature::GetStaticTablesTriangle()->Weight[GetIntegrationPointsU() - 1];

            MotionVectorDynamic<> mNF(Q.size());  // temporary value for loop

            // Gauss quadrature :  Q = sum (N'*F*detJ * wi *1/2)   often detJ= 2 * triangle area
            for (unsigned int i = 0; i < Ulroots.size(); i++) {
                double detJ;
                // Compute F= F(u,v)
                this->ComputeF(Ulroots[i], Vlroots[i], mF, state_x, state_w);
                // Compute mNF= N(u,v)'*F
                loadable->ComputeNF(Ulroots[i], Vlroots[i], mNF, detJ, mF, state_x, state_w);
                // Compute Q+= mNF detJ * wi *1/2
                mNF *= (detJ * weight[i] * (1. / 2.));  // (the 1/2 coefficient is not in the table);
                Q += mNF;
            }
        }
    }
};

/// Class of loaders for MotionLoadableUV objects (which support surface loads) of atomic type,
/// that is, with a concentrated load in a point Pu,Pv.

class MotionLoaderUVatomic : public MotionLoaderUV {
  public:
    double Pu;
    double Pv;

    MotionLoaderUVatomic(std::shared_ptr<MotionLoadableUV> mloadable) : MotionLoaderUV(mloadable), Pu(0), Pv(0) {}
    virtual ~MotionLoaderUVatomic() {}

    /// Computes Q = N'*F
    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) override {
        Q.setZero(loadable->LoadableGet_ndof_w());
        MotionVectorDynamic<> mF(loadable->Get_field_ncoords());
        mF.setZero();

        // Compute F=F(u,v)
        this->ComputeF(Pu, Pv, mF, state_x, state_w);

        // Compute N(u,v)'*F
        double detJ;
        loadable->ComputeNF(Pu, Pv, Q, detJ, mF, state_x, state_w);
    }

    /// 设置 position, on the surface where the atomic load is applied
    void SetApplication(double mu, double mv) {
        Pu = mu;
        Pv = mv;
    }
};

//--------------------------------------------------------------------------------
// BASIC UV LOADERS
//
// Some ready-to use basic loaders

/// A very simple surface loader: a constant force vector, applied to a point on a u,v surface

class MotionLoaderForceOnSurface : public MotionLoaderUVatomic {
  private:
    MotionVector<> force;

  public:
    MotionLoaderForceOnSurface(std::shared_ptr<MotionLoadableUV> mloadable) : MotionLoaderUVatomic(mloadable) {}

    virtual void ComputeF(const double U,        ///< parametric coordinate in surface
                          const double V,        ///< parametric coordinate in surface
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) override {
        F.segment(0, 3) = force.eigen();
    }
    // Set constant force (assumed in absolute coordinates)
    void SetForce(MotionVector<> mforce) { force = mforce; }
    // Get constant force (assumed in absolute coordinates)
    MotionVector<> GetForce() { return force; }

    virtual bool IsStiff() override { return false; }
};

/// A very usual type of surface loader: the constant pressure load, a 3D per-area force that is aligned to the surface normal.

class MotionLoaderPressure : public MotionLoaderUVdistributed {
  private:
    double pressure;
    bool is_stiff;
    int num_integration_points;

  public:
    MotionLoaderPressure(std::shared_ptr<MotionLoadableUV> mloadable)
        : MotionLoaderUVdistributed(mloadable), is_stiff(false), num_integration_points(1) {}

    virtual void ComputeF(const double U,        ///< parametric coordinate in surface
                          const double V,        ///< parametric coordinate in surface
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) override {
        MotionVector<> mnorm = this->loadable->ComputeNormal(U, V);
        F.segment(0, 3) = -pressure * mnorm.eigen();
    }

    void SetPressure(double mpressure) { pressure = mpressure; }
    double GetPressure() { return pressure; }

    void SetIntegrationPoints(int val) { num_integration_points = val; }
    virtual int GetIntegrationPointsU() override { return num_integration_points; }
    virtual int GetIntegrationPointsV() override { return num_integration_points; }

    void SetStiff(bool val) { is_stiff = val; }
    virtual bool IsStiff() override { return is_stiff; }
};

}  // end namespace motion

#endif
