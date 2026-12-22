#include "MotionCore/MxFlexStressRecovery.h"
#include "Engine/NativeCableDynamics.h"

#include <QSaveFile>
#include <QTextStream>
#include <QLocale>
#include <Eigen/Eigenvalues>
#include <Eigen/SVD>

#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionCore
{
    namespace
    {
        Eigen::Matrix<double, 6, 6> isotropicHookeMatrix(double E, double nu)
        {
            const double safeNu = nu;
            const double c = E / ((1.0 + safeNu) * (1.0 - 2.0 * safeNu));
            const double d11 = c * (1.0 - safeNu);
            const double d12 = c * safeNu;
            const double d44 = c * 0.5 * (1.0 - 2.0 * safeNu);

            Eigen::Matrix<double, 6, 6> D = Eigen::Matrix<double, 6, 6>::Zero();
            D(0, 0) = D(1, 1) = D(2, 2) = d11;
            D(0, 1) = D(1, 0) = D(0, 2) = D(2, 0) = D(1, 2) = D(2, 1) = d12;
            D(3, 3) = D(4, 4) = D(5, 5) = d44;
            return D;
        }

        // 计算线性四面体单元 (x0,x1,x2,x3) 的 6x12 Voigt 应变-位移矩阵 B 及正体积
        bool computeTet4StrainMatrixB(const Eigen::Vector3d& p0,
                                      const Eigen::Vector3d& p1,
                                      const Eigen::Vector3d& p2,
                                      const Eigen::Vector3d& p3,
                                      Eigen::Matrix<double, 6, 12>& outB,
                                      double& outVolume)
        {
            Eigen::Matrix3d J;
            J.col(0) = p1 - p0;
            J.col(1) = p2 - p0;
            J.col(2) = p3 - p0;
            const double detJ = J.determinant();
            outVolume = std::abs(detJ) / 6.0;
            if (outVolume <= 1.0e-12)
                return false;

            const Eigen::Matrix3d invJT = J.inverse().transpose();
            const Eigen::Vector3d g1 = invJT.col(0);
            const Eigen::Vector3d g2 = invJT.col(1);
            const Eigen::Vector3d g3 = invJT.col(2);
            const Eigen::Vector3d g0 = -(g1 + g2 + g3);
            const Eigen::Vector3d grads[4] = {g0, g1, g2, g3};

            outB.setZero();
            for (int a = 0; a < 4; ++a)
            {
                const int c = 3 * a;
                const double gx = grads[a].x();
                const double gy = grads[a].y();
                const double gz = grads[a].z();
                // Voigt 顺序: [eps_xx, eps_yy, eps_zz, gamma_xy, gamma_yz, gamma_xz]
                outB(0, c + 0) = gx;
                outB(1, c + 1) = gy;
                outB(2, c + 2) = gz;

                outB(3, c + 0) = gy;
                outB(3, c + 1) = gx;

                outB(4, c + 1) = gz;
                outB(4, c + 2) = gy;

                outB(5, c + 0) = gz;
                outB(5, c + 2) = gx;
            }
            return true;
        }

        void principalStresses(const Eigen::Matrix<double, 6, 1>& sig, double& s1, double& s2, double& s3)
        {
            Eigen::Matrix3d S;
            S(0, 0) = sig(0); S(0, 1) = sig(3); S(0, 2) = sig(5);
            S(1, 0) = sig(3); S(1, 1) = sig(1); S(1, 2) = sig(4);
            S(2, 0) = sig(5); S(2, 1) = sig(4); S(2, 2) = sig(2);
            Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eig(S, Eigen::EigenvaluesOnly);
            const Eigen::Vector3d ev = eig.eigenvalues(); // 升序: ev(0) <= ev(1) <= ev(2)
            s3 = ev(0);
            s2 = ev(1);
            s1 = ev(2);
        }
    }

    const std::vector<FlexQuantityMeta>& allFlexQuantities()
    {
        static const std::vector<FlexQuantityMeta> kMeta = {
            {FlexDynamicQuantity::CableBendUse,QStringLiteral("弯曲利用率"), QStringLiteral("%"), false},
            {FlexDynamicQuantity::CableCurvature,QStringLiteral("曲率"), QStringLiteral("1/mm"), false},
            {FlexDynamicQuantity::CableBending,QStringLiteral("弯矩"), QStringLiteral("N·mm"), false},
            {FlexDynamicQuantity::CableTorsion,QStringLiteral("扭矩"), QStringLiteral("N·mm"), false},
            {FlexDynamicQuantity::CableNormalStrain,QStringLiteral("|正应变|"), QStringLiteral("%"), false},
            {FlexDynamicQuantity::CableNormalStress,QStringLiteral("|正应力|"), QStringLiteral("MPa"), false},
            {FlexDynamicQuantity::NominalTensileStress,QStringLiteral("名义拉应力"), QStringLiteral("MPa"), false},
            {FlexDynamicQuantity::VonMisesStress,      QStringLiteral("Von Mises 等效应力"), QStringLiteral("MPa"), false},
            {FlexDynamicQuantity::DisplacementElastic, QStringLiteral("弹性变形幅值 |U_el|"), QStringLiteral("mm"),  false},
            {FlexDynamicQuantity::DisplacementTotal,   QStringLiteral("整体合位移 |U|"),     QStringLiteral("mm"),  false},
            {FlexDynamicQuantity::DisplacementLocal,   QStringLiteral("局部相对变形"),       QStringLiteral("mm"),  false},
            {FlexDynamicQuantity::MaxShearStress,      QStringLiteral("最大切应力 Tresca"),  QStringLiteral("MPa"), false},
            {FlexDynamicQuantity::MaxPrincipalStress,  QStringLiteral("第一主应力 σ1"),     QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::MinPrincipalStress,  QStringLiteral("第三主应力 σ3"),     QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::StressXX,            QStringLiteral("正应力 σ_xx"),       QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::StressYY,            QStringLiteral("正应力 σ_yy"),       QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::StressZZ,            QStringLiteral("正应力 σ_zz"),       QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::StressXY,            QStringLiteral("切应力 τ_xy"),       QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::StressYZ,            QStringLiteral("切应力 τ_yz"),       QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::StressXZ,            QStringLiteral("切应力 τ_xz"),       QStringLiteral("MPa"), true},
            {FlexDynamicQuantity::EquivalentStrain,    QStringLiteral("等效弹性应变"),       QStringLiteral("-"),   false},
            {FlexDynamicQuantity::StrainXX,            QStringLiteral("正应变 ε_xx"),       QStringLiteral("-"),   true},
            {FlexDynamicQuantity::StrainYY,            QStringLiteral("正应变 ε_yy"),       QStringLiteral("-"),   true},
            {FlexDynamicQuantity::StrainZZ,            QStringLiteral("正应变 ε_zz"),       QStringLiteral("-"),   true},
            {FlexDynamicQuantity::StrainXY,            QStringLiteral("切应变 γ_xy"),       QStringLiteral("-"),   true},
            {FlexDynamicQuantity::StrainYZ,            QStringLiteral("切应变 γ_yz"),       QStringLiteral("-"),   true},
            {FlexDynamicQuantity::StrainXZ,            QStringLiteral("切应变 γ_xz"),       QStringLiteral("-"),   true}
        };
        return kMeta;
    }

    QString flexQuantityDisplayName(FlexDynamicQuantity q)
    {
        for (const auto& m : allFlexQuantities())
        {
            if (m.quantity == q)
                return m.displayName;
        }
        return QStringLiteral("Von Mises 等效应力");
    }

    QString flexQuantityUnit(FlexDynamicQuantity q)
    {
        for (const auto& m : allFlexQuantities())
        {
            if (m.quantity == q)
                return m.unit;
        }
        return QStringLiteral("MPa");
    }

    bool isSignedFlexQuantity(FlexDynamicQuantity q)
    {
        for (const auto& m : allFlexQuantities())
        {
            if (m.quantity == q)
                return m.isSigned;
        }
        return false;
    }

    double MxFlexStressEvaluator::extractScalarFromVoigtStress(
        const Eigen::Matrix<double, 6, 1>& sig, FlexDynamicQuantity q)
    {
        switch (q)
        {
        case FlexDynamicQuantity::VonMisesStress:
        {
            const double dxy = sig(0) - sig(1);
            const double dyz = sig(1) - sig(2);
            const double dzx = sig(2) - sig(0);
            const double shear = sig(3) * sig(3) + sig(4) * sig(4) + sig(5) * sig(5);
            return std::sqrt(std::max(0.0, 0.5 * (dxy * dxy + dyz * dyz + dzx * dzx) + 3.0 * shear));
        }
        case FlexDynamicQuantity::MaxShearStress:
        {
            double s1 = 0.0, s2 = 0.0, s3 = 0.0;
            principalStresses(sig, s1, s2, s3);
            return 0.5 * std::abs(s1 - s3);
        }
        case FlexDynamicQuantity::MaxPrincipalStress:
        {
            double s1 = 0.0, s2 = 0.0, s3 = 0.0;
            principalStresses(sig, s1, s2, s3);
            return s1;
        }
        case FlexDynamicQuantity::MinPrincipalStress:
        {
            double s1 = 0.0, s2 = 0.0, s3 = 0.0;
            principalStresses(sig, s1, s2, s3);
            return s3;
        }
        case FlexDynamicQuantity::StressXX: return sig(0);
        case FlexDynamicQuantity::StressYY: return sig(1);
        case FlexDynamicQuantity::StressZZ: return sig(2);
        case FlexDynamicQuantity::StressXY: return sig(3);
        case FlexDynamicQuantity::StressYZ: return sig(4);
        case FlexDynamicQuantity::StressXZ: return sig(5);
        default: return 0.0;
        }
    }

    double MxFlexStressEvaluator::extractScalarFromVoigtStrain(
        const Eigen::Matrix<double, 6, 1>& eps, FlexDynamicQuantity q)
    {
        switch (q)
        {
        case FlexDynamicQuantity::EquivalentStrain:
        {
            const double dxy = eps(0) - eps(1);
            const double dyz = eps(1) - eps(2);
            const double dzx = eps(2) - eps(0);
            const double g2 = eps(3) * eps(3) + eps(4) * eps(4) + eps(5) * eps(5);
            return (std::sqrt(2.0) / 3.0) * std::sqrt(std::max(0.0, dxy * dxy + dyz * dyz + dzx * dzx + 1.5 * g2));
        }
        case FlexDynamicQuantity::StrainXX: return eps(0);
        case FlexDynamicQuantity::StrainYY: return eps(1);
        case FlexDynamicQuantity::StrainZZ: return eps(2);
        case FlexDynamicQuantity::StrainXY: return eps(3);
        case FlexDynamicQuantity::StrainYZ: return eps(4);
        case FlexDynamicQuantity::StrainXZ: return eps(5);
        default: return 0.0;
        }
    }

    void MxFlexStressEvaluator::bindCableField(const MotionOcc::RigidResult& r,const MotionOcc::RigidFlexResult& body)
    {
        m_cableField=MotionOcc::CableField::buildContour(r,body.bodyId,m_nodeCount,int(body.nodePositions.size()));
    }

    bool MxFlexStressEvaluator::build(const MotionOcc::RigidFlexResult& flexResult,
                                      double youngModulusMPa,
                                      double poissonRatio,bool verifiedCableStress)
    {
        m_isRope=false;
        m_hasCableStress=false;
        m_hasTetStressBasis = false;
        m_isCableTube = false;
        m_cableField={};
        m_modeCount = m_nodeCount = 0;
        m_modalStressBasis.resize(0,0);
        m_modalStrainBasis.resize(0,0);
        if (flexResult.referenceNodes.size()%3 != 0 ||
            !std::all_of(flexResult.referenceNodes.begin(),flexResult.referenceNodes.end(),[](double x){return std::isfinite(x);}))
            return false;
        m_nodeCount = static_cast<int>(flexResult.referenceNodes.size() / 3);
        if (m_nodeCount < 4) { m_nodeCount=0; return false; }

        if (!(youngModulusMPa>0 && std::isfinite(youngModulusMPa) && poissonRatio>-1 && poissonRatio<.5)) {
            m_nodeCount=0;
            return false;
        }
        m_youngMPa = youngModulusMPa;
        m_poisson = poissonRatio;
        m_D = isotropicHookeMatrix(m_youngMPa, m_poisson);

        m_refNodes.resize(static_cast<std::size_t>(m_nodeCount));
        for (int i = 0; i < m_nodeCount; ++i)
        {
            m_refNodes[static_cast<std::size_t>(i)] = Eigen::Vector3d(
                flexResult.referenceNodes[3 * static_cast<std::size_t>(i) + 0],
                flexResult.referenceNodes[3 * static_cast<std::size_t>(i) + 1],
                flexResult.referenceNodes[3 * static_cast<std::size_t>(i) + 2]);
        }

        m_tets.clear();
        m_isCableTube = (flexResult.bodyId <= -10000
                         && flexResult.tetrahedra.empty()
                         && !flexResult.surfaceTriangles.empty());
        const std::size_t tetCount = flexResult.tetrahedra.size() / 4;
        m_tets.reserve(tetCount);
        for (std::size_t t = 0; t < tetCount; ++t)
        {
            const int a = flexResult.tetrahedra[4 * t + 0];
            const int b = flexResult.tetrahedra[4 * t + 1];
            const int c = flexResult.tetrahedra[4 * t + 2];
            const int d = flexResult.tetrahedra[4 * t + 3];
            if (a >= 0 && b >= 0 && c >= 0 && d >= 0 &&
                a < m_nodeCount && b < m_nodeCount && c < m_nodeCount && d < m_nodeCount)
            {
                m_tets.push_back({a, b, c, d});
            }
        }

        m_nodeVolumes.assign(static_cast<std::size_t>(m_nodeCount), 0.0);
        m_modeCount = static_cast<int>(flexResult.modalBasis.frequenciesHz.size());
        const bool shapesMatch = (m_modeCount > 0 &&
            flexResult.modalBasis.shapes.size() == static_cast<std::size_t>(3 * m_nodeCount * m_modeCount));

        m_hasTetStressBasis = !m_tets.empty() && !m_isCableTube;
        if (m_isCableTube)
        {
            m_isRope=flexResult.bodyId<=-20000;
            m_hasCableStress=verifiedCableStress && std::any_of(flexResult.modalCoordinates.begin(),
                flexResult.modalCoordinates.end(),[this](const auto& values) {
                    return values.size()==std::size_t(m_nodeCount) &&
                        std::all_of(values.begin(),values.end(),[](double v){return std::isfinite(v) && v>=0.;});
                });
            return true;
        }
        if (m_hasTetStressBasis && shapesMatch)
        {
            m_modalStrainBasis = Eigen::MatrixXd::Zero(6 * m_nodeCount, m_modeCount);
            m_modalStressBasis = Eigen::MatrixXd::Zero(6 * m_nodeCount, m_modeCount);

            Eigen::Matrix<double, 6, 12> B;
            for (const auto& tet : m_tets)
            {
                double vol = 0.0;
                if (!computeTet4StrainMatrixB(
                        m_refNodes[static_cast<std::size_t>(tet[0])],
                        m_refNodes[static_cast<std::size_t>(tet[1])],
                        m_refNodes[static_cast<std::size_t>(tet[2])],
                        m_refNodes[static_cast<std::size_t>(tet[3])], B, vol))
                {
                    continue;
                }
                const double w = 0.25 * vol;
                for (int k = 0; k < 4; ++k)
                    m_nodeVolumes[static_cast<std::size_t>(tet[k])] += w;

                for (int m = 0; m < m_modeCount; ++m)
                {
                    Eigen::Matrix<double, 12, 1> phiTet;
                    for (int k = 0; k < 4; ++k)
                    {
                        const std::size_t nid = static_cast<std::size_t>(tet[k]);
                        for (int d = 0; d < 3; ++d)
                        {
                            phiTet(3 * k + d) = flexResult.modalBasis.shapes[
                                (3 * nid + static_cast<std::size_t>(d)) * static_cast<std::size_t>(m_modeCount)
                                + static_cast<std::size_t>(m)];
                        }
                    }
                    const Eigen::Matrix<double, 6, 1> epsMode = B * phiTet;
                    const Eigen::Matrix<double, 6, 1> sigMode = m_D * epsMode;
                    for (int k = 0; k < 4; ++k)
                    {
                        const int row6 = 6 * tet[k];
                        m_modalStrainBasis.block<6, 1>(row6, m) += w * epsMode;
                        m_modalStressBasis.block<6, 1>(row6, m) += w * sigMode;
                    }
                }
            }

            for (int i = 0; i < m_nodeCount; ++i)
            {
                const double v = m_nodeVolumes[static_cast<std::size_t>(i)];
                if (v > 1.0e-15)
                {
                    m_modalStrainBasis.middleRows<6>(6 * i) /= v;
                    m_modalStressBasis.middleRows<6>(6 * i) /= v;
                }
            }
        }
        else if (m_hasTetStressBasis)
        {
            Eigen::Matrix<double, 6, 12> B;
            for (const auto& tet : m_tets)
            {
                double vol = 0.0;
                if (computeTet4StrainMatrixB(
                        m_refNodes[static_cast<std::size_t>(tet[0])],
                        m_refNodes[static_cast<std::size_t>(tet[1])],
                        m_refNodes[static_cast<std::size_t>(tet[2])],
                        m_refNodes[static_cast<std::size_t>(tet[3])], B, vol))
                {
                    for (int k = 0; k < 4; ++k)
                        m_nodeVolumes[static_cast<std::size_t>(tet[k])] += 0.25 * vol;
                }
            }
        }

        // 无有效体积的节点不能被当作零应力点参与峰值或量程计算。
        if (m_hasTetStressBasis && (flexResult.tetrahedra.size()!=4*m_tets.size() ||
            !std::all_of(m_nodeVolumes.begin(),m_nodeVolumes.end(),[](double v){return std::isfinite(v) && v>1.e-15;})))
            m_hasTetStressBasis = false;
        return true;
    }

    void MxFlexStressEvaluator::computeRigidSeparatedDeformation(
        const MotionOcc::RigidFlexResult& flexResult,
        std::size_t frameIdx,
        Eigen::Matrix3d& outRot,
        Eigen::Vector3d& outRefCentroid,
        Eigen::Vector3d& outCurCentroid,
        std::vector<Eigen::Vector3d>& outLocalElasticMm) const
    {
        outRot = Eigen::Matrix3d::Identity();
        outRefCentroid = Eigen::Vector3d::Zero();
        outCurCentroid = Eigen::Vector3d::Zero();
        outLocalElasticMm.assign(static_cast<std::size_t>(m_nodeCount), Eigen::Vector3d::Zero());

        if (m_nodeCount <= 0 || frameIdx >= flexResult.nodePositions.size())
            return;

        const auto& curFlat = flexResult.nodePositions[frameIdx];
        if (curFlat.size() < static_cast<std::size_t>(3 * m_nodeCount))
            return;

        for (int i = 0; i < m_nodeCount; ++i)
        {
            outRefCentroid += m_refNodes[static_cast<std::size_t>(i)];
            outCurCentroid += Eigen::Vector3d(
                curFlat[3 * static_cast<std::size_t>(i) + 0],
                curFlat[3 * static_cast<std::size_t>(i) + 1],
                curFlat[3 * static_cast<std::size_t>(i) + 2]);
        }
        const double invN = 1.0 / static_cast<double>(m_nodeCount);
        outRefCentroid *= invN;
        outCurCentroid *= invN;

        // Kabsch 协方差极分解提取最优纯刚体旋转矩阵 R (det(R) = +1)
        Eigen::Matrix3d H = Eigen::Matrix3d::Zero();
        const int stride = std::max(1, m_nodeCount / 512);
        for (int i = 0; i < m_nodeCount; i += stride)
        {
            const Eigen::Vector3d r0 = m_refNodes[static_cast<std::size_t>(i)] - outRefCentroid;
            const Eigen::Vector3d r1(
                curFlat[3 * static_cast<std::size_t>(i) + 0] - outCurCentroid.x(),
                curFlat[3 * static_cast<std::size_t>(i) + 1] - outCurCentroid.y(),
                curFlat[3 * static_cast<std::size_t>(i) + 2] - outCurCentroid.z());
            H.noalias() += r0 * r1.transpose();
        }
        Eigen::JacobiSVD<Eigen::Matrix3d> svd(H, Eigen::ComputeFullU | Eigen::ComputeFullV);
        Eigen::Matrix3d U = svd.matrixU();
        Eigen::Matrix3d V = svd.matrixV();
        Eigen::Matrix3d S = Eigen::Matrix3d::Identity();
        if ((V * U.transpose()).determinant() < 0.0)
            S(2, 2) = -1.0;
        outRot = V * S * U.transpose();

        const Eigen::Matrix3d rotT = outRot.transpose();
        for (int i = 0; i < m_nodeCount; ++i)
        {
            const Eigen::Vector3d r0 = m_refNodes[static_cast<std::size_t>(i)] - outRefCentroid;
            const Eigen::Vector3d curPos(
                curFlat[3 * static_cast<std::size_t>(i) + 0],
                curFlat[3 * static_cast<std::size_t>(i) + 1],
                curFlat[3 * static_cast<std::size_t>(i) + 2]);
            // 参考构型下的纯共旋弹性位移 u_el = R^T (x - c_cur) - (X_0 - c_ref)
            outLocalElasticMm[static_cast<std::size_t>(i)] = rotT * (curPos - outCurCentroid) - r0;
        }
    }

    bool MxFlexStressEvaluator::evaluateFrame(
        const MotionOcc::RigidFlexResult& flexResult,
        std::size_t leftFrame,
        std::size_t rightFrame,
        double alpha,
        double deformScale,
        FlexDynamicQuantity quantity,
        std::vector<float>& outDeformedWorldXyz,
        std::vector<float>& outScalars,
        float& outMinVal,
        float& outMaxVal,
        QVector3D& outHotspotWorldPos) const
    {
        if (!supports(quantity) || flexResult.nodePositions.empty())
            return false;

        const std::size_t nFrames = flexResult.nodePositions.size();
        if (leftFrame >= nFrames || rightFrame >= nFrames) return false;
        const auto frameReady = [&](std::size_t frame) {
            const auto& xyz = flexResult.nodePositions[frame];
            return xyz.size()==3*std::size_t(m_nodeCount) &&
                   std::all_of(xyz.begin(),xyz.end(),[](double x){return std::isfinite(x);});
        };
        if (!frameReady(leftFrame) || (rightFrame!=leftFrame && !frameReady(rightFrame))) return false;
        const double t = std::clamp(alpha, 0.0, 1.0);
        const double scale = m_isCableTube ? 1.0 : std::max(0.0, deformScale);

        outDeformedWorldXyz.resize(static_cast<std::size_t>(3 * m_nodeCount));
        outScalars.resize(static_cast<std::size_t>(m_nodeCount), 0.0f);

        Eigen::Matrix3d rotInterp = Eigen::Matrix3d::Identity();
        Eigen::Vector3d refC = Eigen::Vector3d::Zero();
        Eigen::Vector3d curCInterp = Eigen::Vector3d::Zero();
        std::vector<Eigen::Vector3d> uElInterp(static_cast<std::size_t>(m_nodeCount), Eigen::Vector3d::Zero());

        if (m_isCableTube)
        {
            // 一维抗弯线缆与滑轮拉索本身经历几何大转动与大位移，节点坐标已为真实变形世界坐标，禁止按结构小应变倍率 20× 二次放大
            const auto& posL = flexResult.nodePositions[leftFrame];
            const auto& posR = flexResult.nodePositions[rightFrame];
            for (int i = 0; i < m_nodeCount; ++i)
            {
                const std::size_t idx = static_cast<std::size_t>(i);
                const Eigen::Vector3d pL = (3 * idx + 2 < posL.size())
                    ? Eigen::Vector3d(posL[3 * idx + 0], posL[3 * idx + 1], posL[3 * idx + 2])
                    : m_refNodes[idx];
                const Eigen::Vector3d pR = (3 * idx + 2 < posR.size())
                    ? Eigen::Vector3d(posR[3 * idx + 0], posR[3 * idx + 1], posR[3 * idx + 2])
                    : pL;
                const Eigen::Vector3d pCur = (1.0 - t) * pL + t * pR;
                outDeformedWorldXyz[3 * idx + 0] = static_cast<float>(pCur.x());
                outDeformedWorldXyz[3 * idx + 1] = static_cast<float>(pCur.y());
                outDeformedWorldXyz[3 * idx + 2] = static_cast<float>(pCur.z());
                uElInterp[idx] = pCur - m_refNodes[idx];
            }
        }
        else
        {
            Eigen::Matrix3d rotL, rotR;
            Eigen::Vector3d curCL, curCR;
            std::vector<Eigen::Vector3d> uElL, uElR;
            computeRigidSeparatedDeformation(flexResult, leftFrame, rotL, refC, curCL, uElL);
            if (rightFrame != leftFrame && t > 1.0e-6)
                computeRigidSeparatedDeformation(flexResult, rightFrame, rotR, refC, curCR, uElR);
            else
            {
                rotR = rotL;
                curCR = curCL;
                uElR = uElL;
            }

            const Eigen::Quaterniond qL(rotL);
            const Eigen::Quaterniond qR(rotR);
            rotInterp = qL.slerp(t, qR).toRotationMatrix();
            curCInterp = (1.0 - t) * curCL + t * curCR;

            for (int i = 0; i < m_nodeCount; ++i)
            {
                const std::size_t idx = static_cast<std::size_t>(i);
                uElInterp[idx] = (1.0 - t) * uElL[idx] + t * uElR[idx];
                const Eigen::Vector3d rigidWorld = curCInterp + rotInterp * (m_refNodes[idx] - refC);
                const Eigen::Vector3d dispWorld  = rigidWorld + scale * (rotInterp * uElInterp[idx]);

                outDeformedWorldXyz[3 * idx + 0] = static_cast<float>(dispWorld.x());
                outDeformedWorldXyz[3 * idx + 1] = static_cast<float>(dispWorld.y());
                outDeformedWorldXyz[3 * idx + 2] = static_cast<float>(dispWorld.z());
            }
        }

        const int qCode = static_cast<int>(quantity);
        if (qCode < 10)
        {
            for (int i = 0; i < m_nodeCount; ++i)
            {
                const std::size_t idx = static_cast<std::size_t>(i);
                if (quantity == FlexDynamicQuantity::DisplacementTotal)
                {
                    const Eigen::Vector3d pCur =
                        curCInterp + rotInterp * ((m_refNodes[idx] - refC) + uElInterp[idx]);
                    outScalars[idx] = static_cast<float>((pCur - m_refNodes[idx]).norm());
                }
                else
                {
                    outScalars[idx] = static_cast<float>(uElInterp[idx].norm());
                }
            }
        }
        else if (m_isCableTube && MotionOcc::CableField::Contour::field(qCode))
        {
            if (!m_cableField.project(qCode,int(leftFrame),int(rightFrame),t,outScalars)) return false;
        }
        else if (m_isCableTube)
        {
            const bool hasStressL = leftFrame < flexResult.modalCoordinates.size()
                && flexResult.modalCoordinates[leftFrame].size() == static_cast<std::size_t>(m_nodeCount);
            const bool hasStressR = rightFrame < flexResult.modalCoordinates.size()
                && flexResult.modalCoordinates[rightFrame].size() == static_cast<std::size_t>(m_nodeCount);
            if (!hasStressL || !hasStressR) return false;
            for (std::size_t idx=0;idx<std::size_t(m_nodeCount);++idx)
            {
                const double v0=flexResult.modalCoordinates[leftFrame][idx], v1=flexResult.modalCoordinates[rightFrame][idx];
                if (!std::isfinite(v0) || !std::isfinite(v1) || v0<0. || v1<0.) return false;
                outScalars[idx]=static_cast<float>((1.-t)*v0+t*v1);
            }
        }
        else
        {
            // 优先使用预计算模态基高速合成；若为多接口独立位移或全阶共旋网格，直接由共旋弹性位移场精确恢复
            const bool canUseModalBasis =
                m_modalStressBasis.cols() == m_modeCount && m_modeCount > 0 &&
                leftFrame < flexResult.modalCoordinates.size() &&
                rightFrame < flexResult.modalCoordinates.size() &&
                flexResult.modalCoordinates[leftFrame].size() == static_cast<std::size_t>(m_modeCount) &&
                flexResult.modalCoordinates[rightFrame].size() == static_cast<std::size_t>(m_modeCount) &&
                flexResult.interfaceCount <= 1;

            if (canUseModalBasis)
            {
                Eigen::VectorXd qVec(m_modeCount);
                for (int m = 0; m < m_modeCount; ++m)
                {
                    const double ql = flexResult.modalCoordinates[leftFrame][static_cast<std::size_t>(m)];
                    const double qr = flexResult.modalCoordinates[rightFrame][static_cast<std::size_t>(m)];
                    qVec(m) = (1.0 - t) * ql + t * qr;
                }
                if (qCode < 20)
                {
                    const Eigen::VectorXd sigAll = m_modalStressBasis * qVec;
                    for (int i = 0; i < m_nodeCount; ++i)
                    {
                        const Eigen::Matrix<double, 6, 1> sig = sigAll.segment<6>(6 * i);
                        outScalars[static_cast<std::size_t>(i)] =
                            static_cast<float>(extractScalarFromVoigtStress(sig, quantity));
                    }
                }
                else
                {
                    const Eigen::VectorXd epsAll = m_modalStrainBasis * qVec;
                    for (int i = 0; i < m_nodeCount; ++i)
                    {
                        const Eigen::Matrix<double, 6, 1> eps = epsAll.segment<6>(6 * i);
                        outScalars[static_cast<std::size_t>(i)] =
                            static_cast<float>(extractScalarFromVoigtStrain(eps, quantity));
                    }
                }
            }
            else if (m_hasTetStressBasis)
            {
                // 直接由共旋局部弹性位移场 uElInterp 在四面体单元上体积加权恢复应力/应变
                std::vector<Eigen::Matrix<double, 6, 1>> nodeVoigt(
                    static_cast<std::size_t>(m_nodeCount), Eigen::Matrix<double, 6, 1>::Zero());
                Eigen::Matrix<double, 6, 12> B;
                for (const auto& tet : m_tets)
                {
                    double vol = 0.0;
                    if (!computeTet4StrainMatrixB(
                            m_refNodes[static_cast<std::size_t>(tet[0])],
                            m_refNodes[static_cast<std::size_t>(tet[1])],
                            m_refNodes[static_cast<std::size_t>(tet[2])],
                            m_refNodes[static_cast<std::size_t>(tet[3])], B, vol))
                    {
                        continue;
                    }
                    Eigen::Matrix<double, 12, 1> uTet;
                    for (int k = 0; k < 4; ++k)
                        uTet.segment<3>(3 * k) = uElInterp[static_cast<std::size_t>(tet[k])];
                    const Eigen::Matrix<double, 6, 1> eps = B * uTet;
                    const Eigen::Matrix<double, 6, 1> val = (qCode < 20) ? (m_D * eps) : eps;
                    const double w = 0.25 * vol;
                    for (int k = 0; k < 4; ++k)
                        nodeVoigt[static_cast<std::size_t>(tet[k])] += w * val;
                }
                for (int i = 0; i < m_nodeCount; ++i)
                {
                    const std::size_t idx = static_cast<std::size_t>(i);
                    const double v = m_nodeVolumes[idx];
                    const Eigen::Matrix<double, 6, 1> voigt = (v > 1.0e-15)
                        ? (nodeVoigt[idx] / v).eval()
                        : Eigen::Matrix<double, 6, 1>::Zero();
                    outScalars[idx] = static_cast<float>(
                        (qCode < 20) ? extractScalarFromVoigtStress(voigt, quantity)
                                     : extractScalarFromVoigtStrain(voigt, quantity));
                }
            }
        }

        outMinVal = std::numeric_limits<float>::max();
        outMaxVal = std::numeric_limits<float>::lowest();
        int hotIdx = 0;
        float hotAbs = -1.0f;
        for (int i = 0; i < m_nodeCount; ++i)
        {
            const float v = outScalars[static_cast<std::size_t>(i)];
            if (!std::isfinite(v)) return false;
            outMinVal = std::min(outMinVal, v);
            outMaxVal = std::max(outMaxVal, v);
            if (std::abs(v) > hotAbs)
            {
                hotAbs = std::abs(v);
                hotIdx = i;
            }
        }
        if (outMinVal > outMaxVal)
        {
            outMinVal = 0.0f;
            outMaxVal = 0.0f;
        }
        const std::size_t h3 = 3 * static_cast<std::size_t>(hotIdx);
        outHotspotWorldPos = QVector3D(
            outDeformedWorldXyz[h3 + 0],
            outDeformedWorldXyz[h3 + 1],
            outDeformedWorldXyz[h3 + 2]);
        return true;
    }

    ModalParticipationSummary MxFlexStressEvaluator::computeModalParticipation(
        const MotionOcc::RigidFlexResult& flexResult) const
    {
        ModalParticipationSummary report;
        if (m_modeCount <= 0)
            return report;

        report.modes.resize(static_cast<std::size_t>(m_modeCount));
        double sumStress = 0.0;
        double sumEnergy = 0.0;

        for (int m = 0; m < m_modeCount; ++m)
        {
            auto& item = report.modes[static_cast<std::size_t>(m)];
            item.modeNumber = m + 1;
            if (static_cast<std::size_t>(m) < flexResult.modalBasis.frequenciesHz.size())
                item.frequencyHz = flexResult.modalBasis.frequenciesHz[static_cast<std::size_t>(m)];

            double maxAbsQ = 0.0;
            for (const auto& qFrame : flexResult.modalCoordinates)
            {
                if (static_cast<std::size_t>(m) < qFrame.size())
                    maxAbsQ = std::max(maxAbsQ, std::abs(qFrame[static_cast<std::size_t>(m)]));
            }
            item.maxAbsModalCoord = maxAbsQ;

            double unitPeakVm = 0.0;
            if (m_modalStressBasis.cols() == m_modeCount)
            {
                for (int i = 0; i < m_nodeCount; ++i)
                {
                    const Eigen::Matrix<double, 6, 1> sig = m_modalStressBasis.block<6, 1>(6 * i, m);
                    unitPeakVm = std::max(unitPeakVm,
                        extractScalarFromVoigtStress(sig, FlexDynamicQuantity::VonMisesStress));
                }
            }
            item.unitPeakVonMisesMPa = unitPeakVm;
            item.peakStressContributionMPa = unitPeakVm * maxAbsQ;

            const double omega = 2.0 * 3.14159265358979323846 * item.frequencyHz;
            const double modalEnergy = 0.5 * omega * omega * maxAbsQ * maxAbsQ;
            sumStress += item.peakStressContributionMPa;
            sumEnergy += modalEnergy;
            item.energyParticipationPct = modalEnergy;
        }

        double bestPct = -1.0;
        for (auto& item : report.modes)
        {
            item.stressParticipationPct = (sumStress > 1.0e-15)
                ? (100.0 * item.peakStressContributionMPa / sumStress) : 0.0;
            item.energyParticipationPct = (sumEnergy > 1.0e-15)
                ? (100.0 * item.energyParticipationPct / sumEnergy) : 0.0;
            if (item.stressParticipationPct > bestPct)
            {
                bestPct = item.stressParticipationPct;
                report.dominantModeNumber = item.modeNumber;
                report.dominantFrequencyHz = item.frequencyHz;
                report.dominantStressPct = item.stressParticipationPct;
            }
        }
        return report;
    }

    VirtualStrainGaugeReport MxFlexStressEvaluator::evaluateVirtualGauge(
        const MotionOcc::RigidFlexResult& flexResult,
        const std::vector<MotionOcc::RigidFrame>& frames,
        FlexDynamicQuantity quantity,
        int requestedNodeIndex) const
    {
        VirtualStrainGaugeReport out;
        out.quantity = quantity;
        out.unit = flexQuantityUnit(quantity);
        const std::size_t nFrames = std::min(flexResult.nodePositions.size(), frames.size());
        if (m_nodeCount <= 0 || nFrames == 0)
            return out;

        std::vector<float> dummyPos, scalars;
        float fMin = 0.0f, fMax = 0.0f;
        QVector3D dummyHot;

        int targetNode = (requestedNodeIndex >= 0 && requestedNodeIndex < m_nodeCount)
            ? requestedNodeIndex : -1;
        int bestFrame = 0;
        double globalBestAbs = -1.0;

        if (targetNode < 0)
        {
            // 自动扫描全场全时程峰值热点节点
            for (std::size_t f = 0; f < nFrames; ++f)
            {
                if (!evaluateFrame(flexResult, f, f, 0.0, 1.0, quantity, dummyPos, scalars, fMin, fMax, dummyHot))
                    continue;
                for (int i = 0; i < m_nodeCount; ++i)
                {
                    const double a = std::abs(static_cast<double>(scalars[static_cast<std::size_t>(i)]));
                    if (a > globalBestAbs)
                    {
                        globalBestAbs = a;
                        targetNode = i;
                        bestFrame = static_cast<int>(f);
                    }
                }
            }
        }
        if (targetNode < 0 || requestedNodeIndex>=m_nodeCount) return out;
        out.bodyId = flexResult.bodyId;
        out.nodeNumber = FlexFieldEnvelope::nodeNumber(flexResult,targetNode);
        out.resolvedNodeIndex = targetNode;
        const auto& rn = m_refNodes[static_cast<std::size_t>(targetNode)];
        out.restPositionMm = QVector3D(static_cast<float>(rn.x()), static_cast<float>(rn.y()), static_cast<float>(rn.z()));
        out.minValue = std::numeric_limits<double>::max();
        out.maxValue = std::numeric_limits<double>::lowest();
        globalBestAbs = -1.0;

        out.timeSeriesSec.reserve(static_cast<int>(nFrames));
        out.valueSeries.reserve(static_cast<int>(nFrames));
        for (std::size_t f = 0; f < nFrames; ++f)
        {
            if (!evaluateFrame(flexResult, f, f, 0.0, 1.0, quantity, dummyPos, scalars, fMin, fMax, dummyHot))
                continue;
            const double v = static_cast<double>(scalars[static_cast<std::size_t>(targetNode)]);
            const double tSec = frames[f].seconds;
            out.timeSeriesSec.push_back(tSec);
            out.valueSeries.push_back(v);
            out.minValue = std::min(out.minValue, v);
            out.maxValue = std::max(out.maxValue, v);
            if (std::abs(v) > globalBestAbs)
            {
                globalBestAbs = std::abs(v);
                out.peakAbsSignedValue = v;
                out.peakTimeSec = tSec;
                out.peakFrameIndex = static_cast<int>(f);
            }
        }
        out.validFrames = int(out.timeSeriesSec.size());
        out.valid = out.validFrames>0;
        out.incompleteCoverage = out.validFrames!=int(frames.size());
        (void)bestFrame;
        return out;
    }
}

namespace MxMotionCore
{
    bool FlexFieldEnvelope::available(const MotionOcc::RigidResult& result,
            const std::vector<MxFlexStressEvaluator>& evaluators,int scope,FlexDynamicQuantity quantity)
    {
        const auto count=std::min(result.flexBodies.size(),evaluators.size());
        for (size_t i=0;i<count;++i)
            if (includes(scope,int(i),result.flexBodies[i].bodyId) && evaluators[i].supports(quantity)) return true;
        return false;
    }

    FlexDynamicQuantity FlexFieldEnvelope::preferred(const MotionOcc::RigidResult& result,
            const std::vector<MxFlexStressEvaluator>& evaluators,int scope,FlexDynamicQuantity requested)
    {
        using Q=FlexDynamicQuantity;
        for (auto q:{requested,Q::VonMisesStress,Q::NominalTensileStress,Q::DisplacementTotal})
            if (available(result,evaluators,scope,q)) return q;
        return requested;
    }

    bool FlexFieldEnvelope::includes(int scope,int index,int bodyId)
    {
        if (scope>=0) return index==scope;
        if (scope==-1) return true;
        if (scope==-3) return bodyId>-10000;
        if (scope==-4) return bodyId<=-10000;
        return scope==-2;
    }

    int FlexFieldEnvelope::nodeNumber(const MotionOcc::RigidFlexResult& body,int node)
    {
        return node>=0 && std::size_t(node)<body.sourceNodeIds.size() && body.sourceNodeIds[node]>0
            ? body.sourceNodeIds[node] : node+1;
    }

    void FlexFieldEnvelope::scan(const MotionOcc::RigidResult& result,
                                 const std::vector<MxFlexStressEvaluator>& evaluators,
                                 FlexDynamicQuantity field)
    {
        quantity=field;
        bodies.assign(result.flexBodies.size(),{});
        std::vector<float> xyz,values;
        float lo=0,hi=0;
        QVector3D hotspot;
        for (std::size_t i=0;i<bodies.size() && i<evaluators.size();++i) {
            const auto& ev=evaluators[i];
            const auto& body=result.flexBodies[i];
            if (!ev.isValid()) continue;
            auto& out=bodies[i];
            out.values.resize(ev.nodeCount());
            out.frames.assign(ev.nodeCount(),-1);
            for (std::size_t f=0;f<result.frames.size();++f) {
                if (!std::isfinite(result.frames[f].seconds) ||
                    !ev.evaluateFrame(body,f,f,0.,1.,field,xyz,values,lo,hi,hotspot)) continue;
                out.allMin=out.validFrames?std::min(out.allMin,lo):lo;
                out.allMax=out.validFrames?std::max(out.allMax,hi):hi;
                ++out.validFrames;
                for (int n=0;n<ev.nodeCount();++n) {
                    if (out.frames[n]<0 || std::abs(values[n])>std::abs(out.values[n])) {
                        out.values[n]=values[n];
                        out.frames[n]=int(f);
                        if (out.peakNode<0 || std::abs(values[n])>std::abs(out.values[out.peakNode])) out.peakNode=n;
                    }
                }
            }
        }
    }

    VirtualStrainGaugeReport FlexFieldEnvelope::peak(const MotionOcc::RigidResult& result,
        const std::vector<MxFlexStressEvaluator>& evaluators,int scope) const
    {
        VirtualStrainGaugeReport report;
        if (result.flexBodies.size()!=bodies.size()) return report;
        int best=-1,selected=0,valid=0,bestFrame=-1;
        float maxAbs=-1;
        bool partial=false;
        for (int i=0;i<int(bodies.size());++i) {
            if (!includes(scope,i,result.flexBodies[i].bodyId)) continue;
            ++selected;
            const auto& b=bodies[i];
            if (!b.hasData() || i>=int(evaluators.size())) continue;
            ++valid;
            if (b.validFrames!=int(result.frames.size())) partial=true;
            const float v=std::abs(b.values[b.peakNode]);
            const int frame=b.frames[b.peakNode];
            if (v>maxAbs || (v==maxAbs && frame<bestFrame)) {
                best=i; bestFrame=frame; maxAbs=v;
            }
        }
        if (best>=0) {
            report=evaluators[best].evaluateVirtualGauge(result.flexBodies[best],result.frames,quantity,bodies[best].peakNode);
            report.flexIndex=best;
        }
        report.quantity=quantity;
        report.selectedBodies=selected;
        report.includedBodies=valid;
        report.incompleteCoverage=partial || selected!=valid;
        return report;
    }

    bool FlexFieldEnvelope::exportCsv(const MotionOcc::RigidResult& result,int scope,const QString& path,QString& error) const
    {
        error.clear();
        if (result.flexBodies.size()!=bodies.size()) {error="包络与结果不一致，请重新选择云图。";return false;}
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {error=file.errorString();return false;}
        QTextStream stream(&file);
        stream.setLocale(QLocale::c());
        stream.setRealNumberPrecision(16);
        stream.setCodec("UTF-8");
        stream.setGenerateByteOrderMark(true);
        stream<<QStringLiteral("运动体编号,柔性体编号,节点编号,局部序号,初始X(mm),初始Y(mm),初始Z(mm),")
              <<flexQuantityDisplayName(quantity)<<QStringLiteral("绝对峰值保留符号(")<<flexQuantityUnit(quantity)
              <<QStringLiteral("),时刻(s),帧号,有效帧数,总帧数,覆盖情况\r\n");
        int count=0;
        for (int i=0;i<int(bodies.size());++i) {
            const auto& fb=result.flexBodies[i];
            if (!includes(scope,i,fb.bodyId)) continue;
            const auto& b=bodies[i];
            if (!b.hasData()) {
                stream<<fb.bodyId<<','<<fb.flexId<<",,,,,,,,,0,"<<int(result.frames.size())<<QStringLiteral(",缺少有效数据\r\n");
                continue;
            }
            for (int n=0;n<int(b.frames.size());++n) {
                const int frame=b.frames[n];
                if (frame<0 || frame>=int(result.frames.size()) || 3*n+2>=int(fb.referenceNodes.size())) {
                    error=QStringLiteral("包络节点或帧号与结果不一致。");return false;
                }
                stream<<fb.bodyId<<','<<fb.flexId<<','<<nodeNumber(fb,n)<<','<<(n+1);
                for (int j=0;j<3;++j) stream<<','<<fb.referenceNodes[3*n+j];
                stream<<','<<b.values[n]<<','<<result.frames[frame].seconds<<','<<(frame+1)<<','
                      <<b.validFrames<<','<<int(result.frames.size())<<','
                      <<(b.validFrames==int(result.frames.size())?QStringLiteral("全部帧"):QStringLiteral("部分帧"))<<"\r\n";
                ++count;
            }
        }
        if (!count) {error=QStringLiteral("所选范围没有可导出的包络。");return false;}
        stream.flush();
        if (stream.status()!=QTextStream::Ok || !file.commit()) {error=file.errorString();return false;}
        return true;
    }
}
