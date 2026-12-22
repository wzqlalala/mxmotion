#pragma once
#include "flexible_regression.h"
#include "NativeCableSectionUse.h"
#include "NativeCableStudy.h"
#include <limits>

namespace cable_section_tests {
namespace File=MotionOcc::CableSectionFile;
namespace Use=MotionOcc::CableSectionUse;
namespace Study=MotionOcc::CableStudy;
inline void run()
{
    auto doc=flexible_regression::fixture(flexible_regression::point(1.));
    auto row=doc.entity("flexibleCables",1);
    row["inspectionDiameter"]=7.;
    row["preloadForce"]=0.;
    row["restLengthScale"]=.98;
    row["stretchMode"]="Scale";
    row["torsionRigidityGJ"]=7800.;
    put(doc,"flexibleCables",row);
    const auto solved=solve(doc);
    Study::Path trace;
    QString why;
    const auto path=[&](const RigidResult& r,bool required=true) {
        return Study::readPath(r,doc,1,trace,why,required);
    };
    const bool validPath=path(solved);
    test("检查外径与显示直径分离",validPath && trace.visualMm==4. && trace.diameter()==7. &&
        trace.specified() && !supportsCableStress(solved,-10001,doc),why);
    auto edited=row;
    edited["inspectionDiameter"]=11.;edited["visualDiameter"]=10.;
    put(doc,"flexibleCables",edited);
    const bool archived=path(solved);
    test("读取归档使用原尺寸",archived && trace.diameter()==7. && trace.visualMm==4.,why);
    for (int k=0;k<9;++k) {
        auto bad=solved;
        auto& all=bad.channels;
        for (auto& c:all) if(c.sourceType=="flexibleCables" && c.sourceId==1) {
            if(c.variable=="InspectionDiameter") {
                if(k==0) c.unit="m";
                if(k==1) c.values.pop_back();
                if(k==2) c.values.back()=6.9;
                if(k==3) c.values.front()=std::numeric_limits<double>::quiet_NaN();
                if(k==4) c.components=2;
                if(k==5) c.variable="OuterDiameter";
            }
            if(c.variable=="VisualDiameter") {
                if(k==6) c.values.back()=8.;
                if(k==7) c.values.assign(bad.frames.size(),7.);
                if(k==8) c.variable="Discarded";
            }
        }
        const bool corrupt=path(bad);
        test("拒绝错误尺寸快照 "+QString::number(k+1),!corrupt,why);
    }
    auto old=solved;
    auto& list=old.channels;
    list.erase(std::remove_if(list.begin(),list.end(),[](const auto& c) {
        return c.variable=="InspectionDiameter" || c.variable=="VisualDiameter";
    }),list.end());
    const bool allowed=!path(old) && path(old,false);
    test("兼容旧结果的中心线且不猜外径",allowed && trace.diameter()==0. &&
        !trace.frames.empty() && !trace.specified(),why);
    old.channels.push_back({"flexibleCables",1,"InspectionDiameter","mm",1,std::vector<double>(old.frames.size(),7.)});
    old.channels.push_back({"flexibleCables",1,"VisualDiameter","mm",1,std::vector<double>(old.frames.size(),4.)});
    auto duplicate=old.channels.back();
    old.channels.push_back(duplicate);
    const bool duplicateValid=path(old,false);
    test("拒绝重复的尺寸通道",!duplicateValid,why);
    auto invalid=QJsonArray{-1.,true,"7",QJsonValue::Null,QJsonObject{},QJsonArray{},
                            std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()};
    int k=0;
    for (const auto& x:invalid) {
        auto trial=row;trial["inspectionDiameter"]=x;
        put(doc,"flexibleCables",trial);
        const bool valid=validateNativeMotionDocument(doc,why);
        test("外径错误输入 "+QString::number(++k),!valid &&
            !cableAnalysisIssue(trial).isEmpty(),why);
    }
    const auto mat=Use::material(42,"护套",900.,.499,1.2e-6);
    test("材料密度明确按 kg/mm³ 转 kg/m³",std::abs(mat["density"].toDouble()-1200.)<1.e-8 &&
        Use::material(1,"无效",900.,.5,1.2e-6).isEmpty() && Use::material(1,"无效",900.,.3,-1.).isEmpty());
    QJsonObject fields;
    QByteArray bytes;
    require(File::fromRow(row,fields).isEmpty() && File::encode(fields,bytes).isEmpty(),"截面字节");
    test("只导出有效截面字段",fields.size()==8 && fields["inspectionDiameter"].toDouble()==7. &&
        !bytes.contains("bodyIId") && !bytes.contains("restLengthScale") && !bytes.contains("waypoints"));
    QJsonObject decoded;
    test("截面文件原精度读回",File::decode(bytes,decoded).isEmpty() && decoded==fields);
    auto stale=decoded;
    auto badUnit=bytes;badUnit.replace("kg/m\"","kg/mm\"");
    auto dupKey=bytes;dupKey.insert(1,"\"schema\\u0056ersion\":1,");
    const auto truncated=bytes.left(bytes.size()/2);
    for (const auto& bad:{badUnit,dupKey,truncated,QByteArray(File::MaxFileBytes+1,' ')})
        test("拒绝无效截面文件且不改输出 "+QString::number(bad.size()),!File::decode(bad,decoded).isEmpty() && decoded==stale);
    Use::Plan plan;
    const auto before=row;
    test("成品刚度不按单一材料覆盖",!Use::prepare(row,mat,true,plan).isEmpty() && plan.target.isEmpty() && row==before);
    QJsonObject flat{{"sectionMode","Rectangular"},{"widthY",16.},{"thicknessZ",1.6},{"density",1500.},
                     {"youngModulus",1200.},{"poissonRatio",.32}};
    why=Use::prepare(row,flat,false,plan);
    test("定向截面一次切换梁并保留原长和端点",why.isEmpty() && plan.needsBeam &&
        plan.target.value("formulation")=="CorotationalBeam" && plan.target.contains("sectionYDirection") &&
        plan.target.value("localJ")==row.value("localJ") && plan.target.value("restLengthScale")==row.value("restLengthScale") &&
        plan.target.value("preloadForce")==row.value("preloadForce") && plan.target.value("stretchMode")==row.value("stretchMode"),why);
    const auto target=plan.target;
    why=Use::prepare(target,mat,true,plan);
    test("工程材料只换三项",why.isEmpty() && !plan.needsBeam && plan.target["sectionYDirection"]==target["sectionYDirection"] &&
        plan.target.value("widthY").toDouble()==16. && plan.target.value("density").toDouble()==1200. &&
        plan.target.value("youngModulus").toDouble()==900. && plan.target.value("poissonRatio").toDouble()==.499,why);
    auto legacy=row;legacy["contactEnabled"]=true;
    test("旧工程隐含接触球半径需先明确",!Use::prepare(legacy,flat,false,plan).isEmpty() && plan.target.isEmpty());
    legacy["contactRadius"]=2.;
    test("明确接触球后允许取用并保留半径",Use::prepare(legacy,flat,false,plan).isEmpty() &&
        plan.target.value("contactRadius").toDouble()==2.);
    fields.remove("inspectionDiameter");
    test("文件缺省检查尺寸清除目标旧值",Use::prepare(row,fields,false,plan).isEmpty() &&
        plan.target.value("inspectionDiameter").toDouble(-1.)==0.);
    auto invalidFlat=flat;
    invalidFlat["widthY"]=-1.;
    test("非法宽度不产生可应用对象",!Use::prepare(target,invalidFlat,false,plan).isEmpty() && plan.target.isEmpty());
    invalidFlat=flat;invalidFlat["waypoints"]=QJsonArray{};
    test("阻止截面文件夹带装配属性",!Use::prepare(row,invalidFlat,false,plan).isEmpty() && plan.target.isEmpty());
}
} // namespace cable_section_tests
