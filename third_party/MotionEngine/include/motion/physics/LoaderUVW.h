#ifndef MOTION_LOADERUVW_H
#define MOTION_LOADERUVW_H

#include "motion/physics/Loader.h"

namespace motion {

/// Class of loaders for MotionLoadableUVW objects (which support volume loads).

class MotionLoaderUVW : public MotionLoader {
  public:
    typedef MotionLoadableUVW type_loadable;

    std::shared_ptr<MotionLoadableUVW> loadable;

    MotionLoaderUVW(std::shared_ptr<MotionLoadableUVW> mloadable) : loadable(mloadable) {}
    virtual ~MotionLoaderUVW() {}

    /// Children classes must provide this function that evaluates F = F(u,v,w)
    /// This will be evaluated during ComputeQ() to perform integration over the domain.
    virtual void ComputeF(const double U,        ///< parametric coordinate in volume
                          const double V,        ///< parametric coordinate in volume
                          const double W,        ///< parametric coordinate in volume
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) = 0;

    void SetLoadable(std::shared_ptr<MotionLoadableUVW> mloadable) { loadable = mloadable; }
    virtual std::shared_ptr<MotionLoadable> GetLoadable() override { return loadable; }
    std::shared_ptr<MotionLoadableUVW> GetLoadableUVW() { return loadable; }
};

/// Class of loaders for MotionLoadableUVW objects (which support volume loads), for loads of distributed type,
/// so these loads will undergo Gauss quadrature to integrate them in the volume.

class MotionLoaderUVWdistributed : public MotionLoaderUVW {
  public:
    MotionLoaderUVWdistributed(std::shared_ptr<MotionLoadableUVW> mloadable) : MotionLoaderUVW(mloadable) {}
    virtual ~MotionLoaderUVWdistributed() {}

    virtual int GetIntegrationPointsU() = 0;
    virtual int GetIntegrationPointsV() = 0;
    virtual int GetIntegrationPointsW() = 0;

    /// Computes Q = integral (N'*F*detJ dudvdz)
    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) override {
        Q.setZero(loadable->LoadableGet_ndof_w());
        MotionVectorDynamic<> mF(loadable->Get_field_ncoords());
        mF.setZero();

        if (loadable->IsTetrahedronIntegrationNeeded()) {
            // case of tetrahedron: use special 3d quadrature tables (given U,V,W orders, use the U only)
            assert(GetIntegrationPointsU() <= MotionQuadrature::GetStaticTablesTetrahedron()->Weight.size());
            const std::vector<double>& Ulroots = MotionQuadrature::GetStaticTablesTetrahedron()->LrootsU[GetIntegrationPointsU() - 1];
            const std::vector<double>& Vlroots = MotionQuadrature::GetStaticTablesTetrahedron()->LrootsV[GetIntegrationPointsU() - 1];
            const std::vector<double>& Wlroots = MotionQuadrature::GetStaticTablesTetrahedron()->LrootsW[GetIntegrationPointsU() - 1];
            const std::vector<double>& weight =  MotionQuadrature::GetStaticTablesTetrahedron()->Weight[GetIntegrationPointsU() - 1];

            MotionVectorDynamic<> mNF(Q.size());  // temporary value for loop

            // Gauss quadrature :  Q = sum (N'*F*detJ * wi * 1/6)   often detJ=6*tetrahedron volume
            for (unsigned int i = 0; i < Ulroots.size(); i++) {
                double detJ;
                // Compute F= F(u,v,w)
                this->ComputeF(Ulroots[i], Vlroots[i], Wlroots[i], mF, state_x, state_w);
                // Compute mNF= N(u,v,w)'*F
                loadable->ComputeNF(Ulroots[i], Vlroots[i], Wlroots[i], mNF, detJ, mF, state_x, state_w);
                // Compute Q+= mNF * detJ * wi * 1/6
                mNF *= (detJ * weight[i] * (1. / 6.));  // (the 1/6 coefficient is not in the table);
                Q += mNF;
            }
		}
		else if (loadable->IsTrianglePrismIntegrationNeeded()) {
			// Case of triangle prism: quadrature on u,v in [0..1] for the triangle, on w in [-1...+1] for thickness.
			assert(GetIntegrationPointsU() <= MotionQuadrature::GetStaticTablesTriangle()->Weight.size());
            const std::vector<double>& Ulroots = MotionQuadrature::GetStaticTablesTriangle()->LrootsU[GetIntegrationPointsU() - 1];
            const std::vector<double>& Vlroots = MotionQuadrature::GetStaticTablesTriangle()->LrootsV[GetIntegrationPointsU() - 1];
            const std::vector<double>& weight = MotionQuadrature::GetStaticTablesTriangle()->Weight[GetIntegrationPointsU() - 1];
			assert(GetIntegrationPointsW() <= MotionQuadrature::GetStaticTables()->Lroots.size());
			const std::vector<double>& Wlroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsW() - 1];
            const std::vector<double>& Wweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsW() - 1];

			MotionVectorDynamic<> mNF(Q.size());  // temporary value for loop

			// Gauss quadrature :  Q = sum (N'*F*detJ * wi * wj *1/2)   often detJ= 2 * triangle area
			// This requires a single outer for loop over all triangle points, already queued in arrays Ulroots Vlroots, 
			// and an inner loop over thickness points Wlroots.
            for (unsigned int i = 0; i < Ulroots.size(); i++) {
				for (unsigned int iw = 0; iw < Wlroots.size(); iw++) {
					double detJ;
					// Compute F= F(u,v)
					this->ComputeF(Ulroots[i], Vlroots[i], Vlroots[iw], mF, state_x, state_w);
					// Compute mNF= N(u,v)'*F
					loadable->ComputeNF(Ulroots[i], Vlroots[i], Vlroots[iw], mNF, detJ, mF, state_x, state_w);
					// Compute Q+= mNF * detJ * wi *1/2
					mNF *= (detJ * weight[i] * Wweight[iw] * (1. / 2.));  // (the 1/2 coefficient is not in the triangle table);
					Q += mNF;
				}
            }
		}
		else {
            // Case of normal box isoparametric coords (default)
            assert(GetIntegrationPointsU() <= MotionQuadrature::GetStaticTables()->Lroots.size());
            assert(GetIntegrationPointsV() <= MotionQuadrature::GetStaticTables()->Lroots.size());
            assert(GetIntegrationPointsW() <= MotionQuadrature::GetStaticTables()->Lroots.size());
            const std::vector<double>& Ulroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsU() - 1];
            const std::vector<double>& Uweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsU() - 1];
            const std::vector<double>& Vlroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsV() - 1];
            const std::vector<double>& Vweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsV() - 1];
            const std::vector<double>& Wlroots = MotionQuadrature::GetStaticTables()->Lroots[GetIntegrationPointsW() - 1];
            const std::vector<double>& Wweight = MotionQuadrature::GetStaticTables()->Weight[GetIntegrationPointsW() - 1];

            MotionVectorDynamic<> mNF(Q.size());  // temporary value for loop

            // Gauss quadrature :  Q = sum (N'*F*detJ * wi*wj*wk)
            for (unsigned int iu = 0; iu < Ulroots.size(); iu++) {
                for (unsigned int iv = 0; iv < Vlroots.size(); iv++) {
                    for (unsigned int iw = 0; iw < Wlroots.size(); iw++) {
                        double detJ;
                        // Compute F= F(u,v,w)
                        this->ComputeF(Ulroots[iu], Vlroots[iv], Wlroots[iw], mF, state_x, state_w);
                        // Compute mNF= N(u,v,w)'*F
                        loadable->ComputeNF(Ulroots[iu], Vlroots[iv], Wlroots[iw], mNF, detJ, mF, state_x,
                                            state_w);
                        // Compute Q+= mNF * detJ * wi*wj*wk
                        mNF *= (detJ * Uweight[iu] * Vweight[iv] * Wweight[iw]);
                        Q += mNF;
                    }
                }
            }
        }  
    }
};

/// Class of loaders for MotionLoadableUVW objects (which support volume loads) of atomic type,
/// that is, with a concentrated load in a point Pu,Pv,Pz.

class MotionLoaderUVWatomic : public MotionLoaderUVW {
  public:
    double Pu;
    double Pv;
    double Pw;

    MotionLoaderUVWatomic(std::shared_ptr<MotionLoadableUVW> mloadable, double mU, double mV, double mW)
        : MotionLoaderUVW(mloadable), Pu(mU), Pv(mV), Pw(mW) {}
    virtual ~MotionLoaderUVWatomic() {}

    /// Computes Q = N'*F
    virtual void ComputeQ(MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                          ) override {
        Q.setZero(loadable->LoadableGet_ndof_w());
        MotionVectorDynamic<> mF(loadable->Get_field_ncoords());
        mF.setZero();

        // Compute F=F(u,v,w)
        this->ComputeF(Pu, Pv, Pw, mF, state_x, state_w);

        // Compute N(u,v,w)'*F
        double detJ;
        loadable->ComputeNF(Pu, Pv, Pw, Q, detJ, mF, state_x, state_w);
    }

    /// 设置 position, in the volume, where the atomic load is applied
    void SetApplication(double mu, double mv, double mw) {
        Pu = mu;
        Pv = mv;
        Pw = mw;
    }
};

//--------------------------------------------------------------------------------
// BASIC UVW LOADERS
//
// Some ready-to use basic loaders

/// A very usual type of volume loader: the constant gravitational load on Y

class MotionLoaderGravity : public MotionLoaderUVWdistributed {
  private:
    MotionVector<> G_acc;
    int num_int_points;

  public:
    MotionLoaderGravity(std::shared_ptr<MotionLoadableUVW> mloadable)
        : MotionLoaderUVWdistributed(mloadable), G_acc(0, -9.8, 0), num_int_points(1){};

    virtual void ComputeF(const double U,        ///< parametric coordinate in volume
                          const double V,        ///< parametric coordinate in volume
                          const double W,        ///< parametric coordinate in volume
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) override {
        if ((F.size() == 3) || (F.size() == 6) || (F.size() == 9)) {
            // only for force or wrench fields
            F(0) = G_acc.x() * loadable->GetDensity();
            F(1) = G_acc.y() * loadable->GetDensity();
            F(2) = G_acc.z() * loadable->GetDensity();
        }
    }
    /// 设置 number of integration points for gravity (assumed, for now, same number per direction)
    void SetNumIntPoints(int val) { num_int_points = val; }
    /// 获取 number of integration points for gravity
    int GetNumIntPoints() const { return num_int_points; }
    /// 设置 G (gravity) acceleration vector affecting the loadable object
    void Set_G_acc(MotionVector<> m_acc) { G_acc = m_acc; }
    /// 获取 G (gravity) acceleration vector affecting the loadable object
    MotionVector<> Get_G_acc() { return G_acc; }

    virtual int GetIntegrationPointsU() override { return num_int_points; }
    virtual int GetIntegrationPointsV() override { return num_int_points; }
    virtual int GetIntegrationPointsW() override { return num_int_points; }
};

}  // end namespace motion

#endif
