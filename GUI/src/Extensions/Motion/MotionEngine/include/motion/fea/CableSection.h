#pragma once

#include "motion/core/Vector.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace motion {
namespace fea {

enum class CableSectionKind { Circular, Rectangular, DirectRigidity };

// 截面力学量用 N、mm，质量用 kg。直接刚度截面的等效面积只用于单元参数化，不能反推应力。
struct CableSection {
    CableSectionKind kind = CableSectionKind::Circular;
    double poisson = .32;
    double outerRadiusMm = 4.0;
    double visualRadiusMm = 4.0;
    double areaMm2 = 50.265;
    double iyyMm4 = 201.06;
    double izzMm4 = 201.06;
    double jMm4 = 402.12;
    double widthYMm = 8.0;
    double thicknessZMm = 4.0;
    double youngModulusMPa = 2000.0;
    double shearModulusMPa = 769.23;
    double densityKgM3 = 1800.0;
    double EA_N = 100531.0;
    double EIy_Nmm2 = 402124.0;
    double EIz_Nmm2 = 402124.0;
    double GJ_Nmm2 = 309326.0;
    double massPerLengthKgM = 0.090477;
};

struct CableSectionInput {
    CableSectionKind kind = CableSectionKind::Circular;
    double poisson = .32;
    double outerDiameterMm = 6.;
    double innerDiameterMm = 0.;
    double widthYMm = 10.;
    double thicknessZMm = 3.;
    double youngModulusMPa = 2500.;
    double densityKgM3 = 1800.;
    double visualDiameterMm = 6.;
    double EA_N = 50000.;
    double EIy_Nmm2 = 180000.;
    double EIz_Nmm2 = 180000.;
    double GJ_Nmm2 = 120000.;
    double massPerLengthKgM = .08;
};

namespace CableSectionDetail {
constexpr double kPi = 3.14159265358979323846;
// 实心矩形 Saint-Venant 扭转。J 为扭转常数，Wt 按长边中点的最大剪应力定义。
struct RectangularTorsion {
    double j;
    double wt;
};

inline RectangularTorsion rectangularTorsion(double width, double thickness)
{
    const auto a = std::max(width, thickness);
    const auto b = std::min(width, thickness);
    const double x = kPi * a / (2.0*b);
    double correction = 0.0;
    double shear = 0.0;
    for (int n = 1; n <= 101; n += 2) {
        const double inv = 1.0 / n;
        const double e = std::exp(-n*x);
        const double q = inv*inv;
        correction += q*q*inv*std::tanh(n*x);
        shear += q*2.0*e/(1.0+e*e);
    }
    const double j = a*b*b*b / 3.0 * (1.0 - 192.0*b*correction / (a*std::pow(kPi,5)));
    return {j, j / (b*(1.0 - 8.0*shear/(kPi*kPi)))};
}

} // namespace CableSectionDetail

inline CableSection makeCableSection(const CableSectionInput& data) {
    using namespace CableSectionDetail;
    CableSection p;
    p.kind=data.kind;
    const double nu=std::max(0.,std::min(data.poisson,std::nextafter(.5,0.)));
    p.poisson=nu;
    if (p.kind == CableSectionKind::DirectRigidity) {
        p.visualRadiusMm = .5 * data.visualDiameterMm;
        p.outerRadiusMm = p.visualRadiusMm;
        p.EA_N=data.EA_N;
        p.EIy_Nmm2=data.EIy_Nmm2;
        p.EIz_Nmm2=data.EIz_Nmm2;
        p.GJ_Nmm2=data.GJ_Nmm2;
        p.massPerLengthKgM=data.massPerLengthKgM;
        p.areaMm2 = kPi * p.visualRadiusMm * p.visualRadiusMm;
        p.youngModulusMPa = p.EA_N / p.areaMm2;
        p.iyyMm4 = p.EIy_Nmm2 / p.youngModulusMPa;
        p.izzMm4 = p.EIz_Nmm2 / p.youngModulusMPa;
        p.shearModulusMPa = std::max(1e-3, p.youngModulusMPa / 2.6);
        p.jMm4 = p.GJ_Nmm2 / p.shearModulusMPa;
        p.densityKgM3 = (p.massPerLengthKgM * 1e6) / p.areaMm2;
        return p;
    }
    p.youngModulusMPa = data.youngModulusMPa;
    p.shearModulusMPa = p.youngModulusMPa / (2.0 * (1.0 + nu));
    p.densityKgM3 = data.densityKgM3;
    if (p.kind == CableSectionKind::Rectangular) {
        p.widthYMm = data.widthYMm;
        p.thicknessZMm = data.thicknessZMm;
        p.areaMm2 = p.widthYMm * p.thicknessZMm;
        p.izzMm4 = (1.0 / 12.0) * p.thicknessZMm * std::pow(p.widthYMm, 3);
        p.iyyMm4 = (1.0 / 12.0) * p.widthYMm * std::pow(p.thicknessZMm, 3);
        p.jMm4 = rectangularTorsion(p.widthYMm, p.thicknessZMm).j;
        p.outerRadiusMm = 0.5 * std::max(p.widthYMm, p.thicknessZMm);
        p.visualRadiusMm = .5*std::hypot(p.widthYMm,p.thicknessZMm);
    } else {
        const double ro = .5 * data.outerDiameterMm;
        const double ri = .5 * data.innerDiameterMm;
        p.outerRadiusMm = ro;
        p.visualRadiusMm = ro;
        p.areaMm2 = kPi * (ro-ri)*(ro+ri);
        p.iyyMm4 = .25*p.areaMm2*(ro*ro + ri*ri);
        p.izzMm4 = p.iyyMm4;
        p.jMm4 = p.iyyMm4 + p.izzMm4;
    }
    p.EA_N = p.areaMm2 * p.youngModulusMPa;
    p.EIy_Nmm2 = p.iyyMm4 * p.youngModulusMPa;
    p.EIz_Nmm2 = p.izzMm4 * p.youngModulusMPa;
    p.GJ_Nmm2 = p.jMm4 * p.shearModulusMPa;
    p.massPerLengthKgM = p.areaMm2 * p.densityKgM3 * 1e-6;
    return p;
}

// 给定直线状态下的轴向合力。梁按工程应变，索按 Green 应变的能量对伸长量求导。
// 弯曲安装及自由端会重新分配载荷，应以求解后的夹具反力为准。
inline double cableReferenceScale(double ea, double tension, bool ancf)
{
    if (tension == 0.) return 1.;
    const double ratio = tension / ea;
    if (!ancf) return 1./(1.+ratio);
    // lambda*(lambda^2-1)/2 = T/EA 在 [1,+∞) 上单调，区间右端按 5% 最短原长设定。
    double lo = 1., hi = 20.;
    for (int i=0; i<60; ++i) {
        const double mid = .5*(lo+hi);
        if (.5*mid*(mid-1.)*(mid+1.) < ratio) lo = mid;
        else hi = mid;
    }
    return 1./hi;
}

inline double cableTensionN(double axialRigidityN,double scale,bool ancf) {
    const double lambda=1./scale;
    return axialRigidityN*((1.-scale)/scale)*(ancf ? .5*lambda*(lambda+1.) : 1.);
}

// 夹具索引以传入顺序编号。材料位置从首端起算，无指定值的夹具按跨内安装弦长插值。
struct CableMaterialClamp {
    int nodeIndex;
    bool assigned;
    double stationMm;
};

struct CableMaterialLayout {
    enum class Issue { None, BadSpan, ShortSpan, BadElement, BadStation };
    Issue issue = Issue::None;
    int firstClamp=0, lastClamp=0, element=0;
    double chordMm=0.;
    std::vector<double> materialStationsMm;
    std::vector<double> elementScale;
};

inline CableMaterialLayout cableMaterialLayout(const std::vector<motion::MotionVector<>>& nodesMm,
                                               const std::vector<CableMaterialClamp>& clamps,
                                               double restMm) {
    using Issue = CableMaterialLayout::Issue;
    CableMaterialLayout result;
    if (nodesMm.size()<2 || !(restMm>0.) || !std::isfinite(restMm)) {
        result.issue=Issue::BadSpan;
        return result;
    }
    const bool specified=std::any_of(clamps.begin(),clamps.end(),[](const CableMaterialClamp& c){return c.assigned;});
    if (specified) result.elementScale.resize(nodesMm.size()-1);
    int first=0;
    double start=0.;
    const int count=int(clamps.size());
    for (int j=0;j<=count;++j) {
        result.lastClamp=j;
        const bool end=j==count;
        const int last=end ? int(nodesMm.size())-1 : clamps[j].nodeIndex;
        if (last<=(j==0?0:clamps[j-1].nodeIndex) || last>=int(nodesMm.size())-int(!end)) {
            result.issue=Issue::BadSpan;
            return result;
        }
        if (!end && !clamps[j].assigned) continue;
        const double stop=end ? restMm : clamps[j].stationMm;
        double chord=0.;
        for (int k=first+1;k<=last;++k) chord+=(nodesMm[k]-nodesMm[k-1]).Length();
        if (!(chord>0.) || !std::isfinite(chord)) {
            result.issue=Issue::BadSpan;
            return result;
        }
        result.chordMm=chord;
        const double length=stop-start;
        const double scale=length/chord;
        if (specified && (!(length>.05*chord) || !(scale>.05) || !std::isfinite(scale))) {
            result.issue=Issue::ShortSpan;
            return result;
        }
        double offset=0.;
        int next=result.firstClamp;
        for (int k=first+1;k<=last;++k) {
            const double segment=(nodesMm[k]-nodesMm[k-1]).Length();
            if (specified) {
                if (!(segment*scale>1.e-6) || !std::isfinite(segment*scale)) {
                    result.issue=Issue::BadElement;
                    result.element=k;
                    return result;
                }
                result.elementScale[k-1]=scale;
            }
            offset+=segment;
            if (next<count && clamps[next].nodeIndex==k) {
                const double s=k==last ? stop : start+length*(offset/chord);
                if (!std::isfinite(s) || !(s>start) || (k<last && !(s<stop))) {
                    result.issue=Issue::BadStation;
                    result.lastClamp=next;
                    return result;
                }
                result.materialStationsMm.push_back(s);
                ++next;
            }
        }
        start=stop;
        first=last;
        result.firstClamp=j+1;
    }
    return result;
}

} // namespace fea
} // namespace motion
