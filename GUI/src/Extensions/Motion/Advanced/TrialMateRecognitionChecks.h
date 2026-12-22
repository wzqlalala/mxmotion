#pragma once
#pragma execution_character_set("utf-8")

#include "TrialMateRecognition.h"
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <QJsonDocument>

namespace MxMotionExt::Trial {
// 在内存中创建实体，独立核对实际面表、拾取角色、写入后的再识别和位置保持。
inline bool verifyAdvancedRecognition(QString& issue) {
    using namespace MxGeo;
    using Doc=MotionOcc::NativeMotionDocument;
    issue.clear();
    auto fail=[&](const QString& why){issue=why+" "+issue;return false;};
    auto box=[](double x,double y,double z,double w,double d,double h){
        return BRepPrimAPI_MakeBox(gp_Pnt(x,y,z),w,d,h).Shape();
    };
    auto cylinder=[](double x,double y,double z,double r,double height){
        return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x,y,z),gp_Dir(0,0,1)),r,height).Shape();
    };
    auto sphere=[](double x,double y,double z,double r){
        return BRepPrimAPI_MakeSphere(gp_Pnt(x,y,z),r).Shape();
    };
    auto add=[](PlacementSource& src,int slot,const TopoDS_Shape& solid){
        auto& node=src.assembly.instances[slot];
        node.shape=solid;
        node.faceMap.Clear();
        TopExp::MapShapes(solid,TopAbs_FACE,node.faceMap);
    };
    const auto scan=[](const PlacementSource& src,const Doc& doc,int type){
        QVector<RecognizedMate> result;
        for(const auto& m:recognizeMates(src,doc,0.,1,2))if(m.type==type)result.append(m);
        return result;
    };
    auto check=[&](const PlacementSource& src,const Doc& doc,const RecognizedMate& m){
        const auto before=doc.root;
        auto rows=doc.root["assemblyOffsets"].toArray();
        const auto row=recognizedMateRow(m,rows);
        rows.append(QJsonDocument::fromJson(QJsonDocument(row).toJson()).object());
        Doc saved=doc;saved.root["assemblyOffsets"]=rows;
        if(!scan(src,saved,m.type).isEmpty() || doc.root!=before)return fail("已确认的配合重复出现或源文档改变");
        PlacementDraft draft;
        if(!matePreview(src,doc,rows,draft,issue) || !draft.deltas.isEmpty())return fail("识别确认改变了初始位置");
        if(!checkMateIndependence(saved,int(src.assembly.instances.size()),row["id"].toInt(),issue))
            return fail("新增配合未消除独立自由度");
        return true;
    };
    try {
        PlacementSource src;
        Doc doc;
        // 30 mm 净槽、20 mm 插入件，槽底与插入件有间隙，避免由接触关系推断居中。
        add(src,1,BRepAlgoAPI_Cut(box(-20,-12,-10,40,24,30),box(-15,-14,-5,30,28,28)).Shape());
        add(src,2,box(-10,-8,0,20,16,15));
        auto list=scan(src,doc,Width);
        if(list.size()!=1 || list.first().extra.size()!=2 || list.first().moving.slot!=2 ||
           std::abs(list.first().clearance-5.)>1.e-6)return fail("宽度配合的四面或等隙不正确");
        const auto width=recognizedMateRow(list.first(),{});
        if(width["movingSecond"].toInt()!=2 || width["referenceSecond"].toInt()!=1 ||
           width["widthTarget"]!="faces" || !check(src,doc,list.first()))return fail("宽度四面回读");
        add(src,3,box(11,-10,0,1,20,16));
        if(!scan(src,doc,Width).isEmpty())return fail("隔着另一零件生成了居中配合");
        src.assembly.instances[3].worldTransform.translate(25,0,0);
        if(scan(src,doc,Width).size()!=1)return fail("遮挡物移开后仍无法识别居中");
        src.assembly.instances.erase(3);
        add(src,2,box(-9,-8,0,20,16,15));
        if(!scan(src,doc,Width).isEmpty())return fail("非等隙的零件被误判居中");
        add(src,2,box(-10,19,0,20,16,15));
        if(!scan(src,doc,Width).isEmpty())return fail("错开投影的零件被误判居中");
        add(src,2,box(-16,-8,0,32,16,15));
        if(!scan(src,doc,Width).isEmpty())return fail("超宽的插入件被误判居中");
        add(src,2,cylinder(0,0,0,8,15));
        list=scan(src,doc,Width);
        if(list.size()!=1 || list.first().extra.size()!=1 || list.first().fields["widthTarget"]!="axis" ||
           std::abs(list.first().clearance-7.)>1.e-6 || !check(src,doc,list.first()))return fail("圆柱轴线居中");
        add(src,3,box(-13,-10,-1,1,20,17));
        if(!scan(src,doc,Width).isEmpty())return fail("圆柱与基准壁之间有隔板");
        src.assembly.instances.erase(3);
        add(src,2,sphere(0,0,6,6));
        list=scan(src,doc,Width);
        if(list.size()!=1 || list.first().fields["widthTarget"]!="point" ||
           !check(src,doc,list.first()))return fail("球心居中");
        add(src,1,box(-20,-20,-5,40,40,5));
        list=scan(src,doc,Tangent);
        if(list.size()!=1 || list.first().fields["tangentKind"]!="spherePlane" ||
           !list.first().fields["reverseRoles"].toBool() || !check(src,doc,list.first()))return fail("球面与平面相切");
        add(src,2,sphere(0,0,6.01,6));
        if(!scan(src,doc,Tangent).isEmpty())return fail("球面有间隙却判断为相切");
        add(src,2,sphere(40,0,6,6));
        if(!scan(src,doc,Tangent).isEmpty())return fail("仅与延长面相切");
        add(src,1,box(-20,-20,0,20,40,20));
        add(src,2,cylinder(5,0,1,5,12));
        list=scan(src,doc,Tangent);
        if(list.size()!=1 || list.first().fields["tangentKind"]!="cylinderPlane" ||
           !check(src,doc,list.first()))return fail("圆柱与平面相切");
        doc.root["assemblyOffsets"]=QJsonArray{QJsonObject{{"id",1},{"moving",1},{"type",int(Fixed)},
                                                          {"fixedPose",matrixArray(QMatrix4x4())}}};
        list=scan(src,doc,Tangent);
        if(list.size()!=1 || list.first().fields["reverseRoles"].toBool() || list.first().moving.slot!=2 ||
           !check(src,doc,list.first()))return fail("固定件不应成为相切的移动件");
        doc.root={};
        add(src,1,cylinder(-4,0,0,4,12));
        list=scan(src,doc,Tangent);
        if(list.size()!=1 || list.first().fields["tangentKind"]!="cylinderCylinder" ||
           list.first().fields["internal"].toBool() || !check(src,doc,list.first()))return fail("两圆柱外切");
        add(src,1,BRepAlgoAPI_Cut(cylinder(0,0,0,15,16),cylinder(0,0,-1,10,18)).Shape());
        list=scan(src,doc,Tangent);
        if(list.size()!=1 || !list.first().fields["internal"].toBool() ||
           !check(src,doc,list.first()))return fail("两圆柱内切");
        add(src,1,box(-12,-3,-3,4,6,6));
        add(src,2,box(8,-3,-3,4,6,6));
        if(!scan(src,doc,Symmetry).isEmpty())return fail("缺少对称面时生成候选");
        doc.root["assemblyDatums"]=QJsonArray{QJsonObject{{"id",7},{"type",0},{"origin",pointArray({})},
                                                         {"z",pointArray({1,0,0})}}};
        list=scan(src,doc,Symmetry);
        if(list.size()!=1 || list.first().extra.size()!=1 || list.first().extra.first().slot!=-7 ||
           recognizedMateRow(list.first(),{})["thirdDatum"].toInt()!=7 || !check(src,doc,list.first()))
            return fail("装配基准对称");
        doc.root={};
        add(src,3,box(-1,-6,-6,1,12,12));
        list=scan(src,doc,Symmetry);
        if(list.size()!=1 || list.first().extra.size()!=1 || list.first().extra.first().slot!=3 ||
           !check(src,doc,list.first()))return fail("第三零件平面对称");
        add(src,2,box(8.5,-3,-3,4,6,6));
        if(!scan(src,doc,Symmetry).isEmpty())return fail("非镜像的零件被误判对称");
        return true;
    }catch(const Standard_Failure&){return fail("解析实体几何检查异常");}
}
}
