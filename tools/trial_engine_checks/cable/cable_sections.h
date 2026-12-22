#pragma once
#include "flexible_regression.h"
#include "NativeMotionCables.h"
#include "NativeCableBend.h"
#include "NativeCableDefaults.h"

namespace section_tests {
using flexible_regression::fixture;
using flexible_regression::point;
using V=motion::MotionVector<>;

inline V lastVector(const R& r, const QString& key) {
    const auto& c=channel(r,"flexibleCables",1,key);
    require(c.size()==3*r.frames.size(), key+" 维数");
    return V(c[c.size()-3],c[c.size()-2],c.back());
}

inline void fixedEnds(bool beam, int axis) {
    auto doc=fixture(axis==1?point(0.,1.):point(0.,0.,1.));
    auto row=doc.entity("flexibleCables",1);
    row["formulation"]=beam?"CorotationalBeam":"ANCFCable";
    row["endConditionI"]="Clamped";
    row["endConditionJ"]="Clamped";
    put(doc,"flexibleCables",row);
    const auto r=solve(doc);
    const auto fi=lastVector(r,"ClampForceI"), fj=lastVector(r,"ClampForceJ");
    const auto mi=lastVector(r,"ClampTorqueI"), mj=lastVector(r,"ClampTorqueJ");
    const auto lever=axis==1?V(100.,.1,0.):V(100.,0.,.1);
    const auto err=mi+mj+Vcross(lever,fj);
    const auto label=QString(beam?"共旋梁":"索单元")+(axis==1?" 横移 Y ":" 横移 Z ");
    // 等截面两端约束转角，横移 Δ=0.1 mm。剪力 12EIΔ/L³，端弯矩 6EIΔ/L²。
    const double peak=last(r,"flexibleCables",1,"MaxBendingMoment");
    test(label+"两端力和力矩平衡",(fi+fj).Length()<2.e-5 && err.Length()<.001 &&
        fi[axis]>0. && fj[axis]<0. && (axis==1?mi.z():-mi.y())>0.,
        QString("残余力 %1 N 残余矩 %2 N·mm").arg((fi+fj).Length()).arg(err.Length()));
    test(label+"约束端弯矩峰值", std::abs(fi[axis]-.012)<.00005 && std::abs(mi.Length()-.6)<.003 &&
        std::abs(peak-.6)<.004,QString("横向力 %1 N 首端矩 %2 N·mm 最大弯矩 %3 N·mm").arg(fi[axis]).arg(mi.Length()).arg(peak));
}

inline void preload(bool beam) {
    for(double force:{1.,100.,500.,1000.}) {
        auto doc=fixture(point(1.));
        auto row=doc.entity("flexibleCables",1);
        row["formulation"]=beam?"CorotationalBeam":"ANCFCable";
        row["endConditionI"]="Clamped";row["endConditionJ"]="Clamped";
        row["preloadForce"]=force;
        auto drive=doc.entity("drives",0);drive["expression"]="0[mm]";put(doc,"drives",drive);
        auto sc=doc.entity("scenarios",0);sc["endTime"]=.01;sc["stepSize"]=.0001;put(doc,"scenarios",sc);
        put(doc,"flexibleCables",row);
        const auto r=solve(doc);
        const auto& fi=channel(r,"flexibleCables",1,"ClampForceI");
        const auto& fj=channel(r,"flexibleCables",1,"ClampForceJ");
        const auto& ti=channel(r,"flexibleCables",1,"EndTensionI");
        const auto& tj=channel(r,"flexibleCables",1,"EndTensionJ");
        double error=0.;
        for(size_t i=0;i<r.frames.size();++i)
            for(auto v: {fi.at(3*i),-fj.at(3*i),ti.at(i),tj.at(i)})
                error=std::isfinite(v)?std::max(error,std::abs(v-force)):1.e30;
        test(QString(beam?"共旋梁":"索单元")+QString(" 预张力 %1 N").arg(force),r.frames.size()==101 && error<.0001,
            QString("全程两端最大差 %1 N").arg(error));
    }
}

inline void arch() {
    const double pi=std::acos(-1.);
    const double exact=10000./(5.*pi*pi);
    for(bool adaptive:{false,true}) {
        bool pass=true;
        double err=1.e6;
        for(int n:{4,8,16,32,64}) {
            auto row=fixture(point(1.),true).entity("flexibleCables",1);
            row["elementCount"]=n;
            row["discretizationMode"]=adaptive?"CurvatureAdaptive":"Uniform";
            const auto r=initialCableBend(row);
            const double diff=std::abs(1./r.maxCurvature-exact);
            pass &= diff<err && std::abs(r.point.x()-50.)<.1 && std::abs(r.point.z()-5.)<.001;
            err=diff;
        }
        test(adaptive?"曲率自适应拱线收敛":"等弧长拱线收敛",pass && err<.06,
             QString("解析 R %1 mm，64 单元误差 %2 mm").arg(exact).arg(err));
    }
}

inline QJsonObject ribbon() {
    auto row=fixture(point(1.)).entity("flexibleCables",1);
    row["formulation"]="CorotationalBeam";row["sectionMode"]="Rectangular";
    row["widthY"]=10.;row["thicknessZ"]=2.;
    row["sectionYDirection"]=point(0.,1.,0.);
    row["youngModulus"]=1000.;row["poissonRatio"]=.25;row["density"]=1500.;
    row["endConditionI"]="Clamped";row["endConditionJ"]="Clamped";
    return row;
}

inline void twist() {
    auto doc=fixture(point(1.));
    const auto row=ribbon();
    auto joint=doc.entity("joints",0);joint["jointType"]="Revolute";put(doc,"joints",joint);
    auto drive=doc.entity("drives",0);drive["motionType"]="Rotation";
    drive["expression"]="step(t,0[s],0[deg],0.1[s],1[deg])";put(doc,"drives",drive);
    put(doc,"flexibleCables",row);
    const auto r=solve(doc);
    const auto mi=lastVector(r,"ClampTorqueI"), mj=lastVector(r,"ClampTorqueJ");
    const double torque=last(r,"flexibleCables",1,"MaxTorsionalMoment");
    const double stress=last(r,"flexibleCables",1,"MaxEquivalentStress");
    // 宽厚比 5，矩形截面 Saint-Venant 抗扭系数及抗扭截面系数按三位近似值交叉核对。
    const double angle=std::acos(-1.)/180.;
    const double expected=.291*10.*8.*400.*angle/100.;
    const double vm=std::sqrt(3.)*expected/(.291*10.*4.);
    test("带材扭矩和两端平衡", std::abs(mi.x()-expected)<.004*expected && (mi+mj).Length()<.0001 &&
        std::abs(torque-expected)<.004*expected,QString("参照 %1 N·mm 首端 %2 尾端 %3 截面 %4")
        .arg(expected).arg(mi.x()).arg(mj.x()).arg(torque));
    test("带材扭转等效应力",std::abs(stress-vm)<.004*vm,QString("参照 %1 输出 %2 MPa").arg(vm).arg(stress));
    NativeCablePolylineSample preview;
    require(buildCableSectionPreview(row,preview),"矩形截面预览异常");
    const auto f=std::find_if(r.flexBodies.begin(),r.flexBodies.end(),[](const auto& m){return m.flexId==10001;});
    require(f!=r.flexBodies.end() && f->nodePositions.size()==r.frames.size(),"矩形截面变形网格缺失");
    const auto xyz=[](const auto& values,int i) {return V(values.at(3*i),values.at(3*i+1),values.at(3*i+2));};
    const V width0=xyz(f->referenceNodes,0)-xyz(f->referenceNodes,1);
    const V height0=xyz(f->referenceNodes,1)-xyz(f->referenceNodes,2);
    const V width=xyz(f->nodePositions.back(),24)-xyz(f->nodePositions.back(),25);
    test("带材真实截面与回放姿态",preview.vertexPositions==f->referenceNodes && preview.surfaceTriangles==f->surfaceTriangles &&
        f->referenceNodes.size()==90 && (width0-V(0.,10.,0.)).Length()<1.e-8 && (height0-V(0.,0.,2.)).Length()<1.e-8 &&
        (width-V(0.,10.*std::cos(angle),10.*std::sin(angle))).Length()<.0001,
        QString("宽 %1 mm 厚 %2 mm，末端宽边旋转 %3°").arg(width0.Length()).arg(height0.Length()).arg(std::atan2(width.z(),width.y())/angle));
}

inline void initialOrientation() {
    auto row=ribbon();
    row.remove("sectionYDirection");
    const auto tip=[](double z) {return point(120.*std::sqrt(1.-z*z),0.,120.*z);};
    row["localJ"]=tip(.8499999);
    const auto before=initialCableSectionY(row);
    const auto copy=row;
    // 保留旧工程自动选轴的解释。确定安装初态后，改线只将该方向投影到新法平面。
    row["localJ"]=tip(.8500001);
    const auto automatic=initialCableSectionY(row);
    test("兼容未指定方向的各向异性截面",automaticCableSection(row) &&
         std::abs(before["y"].toDouble())>.999999 && std::abs(automatic["y"].toDouble())<1.e-10 &&
         !copy.contains("sectionYDirection"));
    row["sectionYDirection"]=before;
    const auto after=initialCableSectionY(row);
    test("首端切线跨过参考轴选择边界，保留截面抗弯方向",!automaticCableSection(row) &&
         std::abs(after["y"].toDouble()-before["y"].toDouble())<1.e-12 &&
         cableAnalysisIssue(row).isEmpty() && row["sectionYDirection"]==before);
    row["localJ"]=point(10.,20.,30.);
    const auto projected=initialCableSectionY(row);
    const V v(projected["x"].toDouble(),projected["y"].toDouble(),projected["z"].toDouble());
    test("原方向在新法平面的正交投影",std::abs(v.Dot(V(10.,20.,30.)))<1.e-10 &&
         std::abs(v.Length()-1.)<1.e-10 && v.y()*before["y"].toDouble()>0.);
    row["localJ"]=point(0.,120.);
    test("改线后截面方向与首端相切时拒绝求解",cableAnalysisIssue(row).contains("平行"));
    row["localJ"]=row["localI"];
    test("端点重合时不推断截面方向",initialCableSectionY(row).isEmpty());
}

inline void validate() {
    auto row=ribbon();
    row["formulation"]="ANCFCable";
    test("索单元不承接带材有向截面",cableAnalysisIssue(row).contains("共旋梁"));
    row["sectionMode"]="DirectRigidity";
    row["bendingRigidityEIy"]=10000.;row["bendingRigidityEIz"]=1000.;
    test("各向异性抗弯提示改用梁",cableAnalysisIssue(row).contains("两个抗弯"));
    row["formulation"]="CorotationalBeam";row["sectionYDirection"]=point(1.);
    test("宽边方向与切线平行",cableAnalysisIssue(row).contains("平行"));
    row["sectionYDirection"]=point(0.,1.);row["preloadForce"]=12.;row["restLengthScale"]=.99;
    test("预张力与原长倍率不叠加",cableAnalysisIssue(row).contains("同时指定"));
    row["preloadForce"]=0.;row["routeMode"]="Arch";row["archDirection"]=point(1.);
    test("拱起方向与连线平行",cableAnalysisIssue(row).contains("拱起方向"));
    const auto tube=computeCableSectionProps({{"sectionMode","Circular"},{"outerDiameter",.12},{"innerDiameter",.1199}});
    const auto area=std::acos(-1.)*.25*(.12*.12-.1199*.1199);
    test("细径薄壁截面不私自加厚",std::abs(tube.areaMm2-area)<1.e-12 && std::abs(tube.outerRadiusMm-.06)<1.e-12,
         QString("薄壁面积 %1 mm²").arg(tube.areaMm2));
}
} // namespace section_tests

inline void checkCableSections() {
    using namespace section_tests;
    for(bool beam:{false,true}) {
        fixedEnds(beam,1);
        fixedEnds(beam,2);
        preload(beam);
    }
    arch();
    twist();
    initialOrientation();
    validate();
}
