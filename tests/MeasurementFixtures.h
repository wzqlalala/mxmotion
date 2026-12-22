#pragma once
// Native assembly exercises need persistent OCCT topology and mate references in the project archive.
#include "GeoKernel/MxAssemblyDocument.h"
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <cmath>

namespace MxTests {
struct MeasurementFixture {
    MxGeo::MxAssemblyDocument& doc;
    QVector<int> fixed;
    QColor navy{"#425C76"},steel{"#A9B9C8"},dark{"#455360"},metal{"#899EB1"},bronze{"#C69656"},base{"#687E91"};

    static TopoDS_Shape cyl(double x,double y,double z,double r,double h) {
        return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x,y,z),gp_Dir(0,0,1)),r,h).Shape();
    }
    static TopoDS_Shape hex(double x,double y,double z,double r,double h) {
        BRepBuilderAPI_MakePolygon wire;
        for(int i=0;i<6;++i) {
            const double t=i*std::acos(-1.)/3.;
            wire.Add({x+r*std::cos(t),y+r*std::sin(t),z});
        }
        wire.Close();
        return BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(wire.Wire()).Face(),gp_Vec(0,0,h)).Shape();
    }
    static TopoDS_Shape plate(double x,double y,double z,double dx,double dy,double dz,double r=0.) {
        auto part=BRepPrimAPI_MakeBox(gp_Pnt(x-dx*.5,y-dy*.5,z),dx,dy,dz).Shape();
        if(r>0.) {
            BRepFilletAPI_MakeFillet fillet(part);
            for(TopExp_Explorer it(part,TopAbs_EDGE);it.More();it.Next()) {
                const auto edge=TopoDS::Edge(it.Current());
                BRepAdaptor_Curve c(edge);
                if(c.GetType()==GeomAbs_Line && std::abs(c.Line().Direction().Z())>.99) fillet.Add(r,edge);
            }
            fillet.Build();
            if(fillet.IsDone()) part=fillet.Shape();
        }
        return part;
    }
    void add(const QString& name,const TopoDS_Shape& s,const QColor& c) {
        fixed.append(int(doc.addCustomShapePart(0,name,s,QMatrix4x4(),c)));
    }
    void screw(double x,double y,double z,double size=1.) {
        add("平垫圈",BRepAlgoAPI_Cut(cyl(x,y,z,3.3*size,.6*size),cyl(x,y,z-.1,1.7*size,.6*size+.2)).Shape(),steel);
        const auto head=cyl(x,y,z+.6*size,2.65*size,2.6*size);
        add("内六角螺钉",BRepAlgoAPI_Cut(head,hex(x,y,z+1.5*size,1.4*size,2.*size)).Shape(),dark);
    }
    void guide() {
        auto block=plate(100,0,-17,53,38,7,3.);
        for(auto x:{79.,121.}) for(auto y:{-13.,13.})
            block=BRepAlgoAPI_Cut(block,cyl(x,y,-18,2.2,10.)).Shape();
        add("定位底座",BRepAlgoAPI_Cut(block,cyl(100,0,-18,3.05,10.)).Shape(),base);
        add("下销座",BRepAlgoAPI_Cut(cyl(100,0,-10,8.,6.),cyl(100,0,-11,3.05,8.)).Shape(),navy);
        add("定位衬圈",BRepAlgoAPI_Cut(cyl(100,0,-4,5.6,1.2),cyl(100,0,-5,3.05,3.)).Shape(),bronze);
        auto bridge=plate(100,0,17,42,18,5.5,2.);
        for(double x:{84.,116.}) {
            add("支柱",cyl(x,0,-7.5,4.2,24.5),steel);
            add("支柱轴肩",cyl(x,0,-10,6.,2.5),metal);
            screw(x,0,22.5,1.2);
        }
        add("上横梁",BRepAlgoAPI_Cut(bridge,cyl(100,0,16,5.1,9.)).Shape(),navy);
        const auto sleeve=BRepAlgoAPI_Fuse(cyl(100,0,16,5.,6.5),cyl(100,0,22.5,7.,1.6)).Shape();
        add("上销导向衬套",BRepAlgoAPI_Cut(sleeve,cyl(100,0,15,3.06,12.)).Shape(),bronze);
        for(double x:{79.,121.}) for(double y:{-13.,13.}) screw(x,y,-10.);
    }
    static TopoDS_Shape guidePin() {
        auto pin=BRepAlgoAPI_Fuse(cyl(0,0,0,3.,24.),cyl(0,0,24.,5.6,4.)).Shape();
        return BRepAlgoAPI_Cut(pin,hex(0,0,25.,2.6,4.)).Shape();
    }
    void balance() {
        auto foot=plate(0,0,-46,54,56,8.,4.);
        for(double x:{-21.,21.}) for(double y:{-21.,21.}) {
            foot=BRepAlgoAPI_Cut(foot,cyl(x,y,-47,2.8,10.)).Shape();
            screw(x,y,-38,1.45);
        }
        add("测力座底板",foot,base);
        add("测力座法兰",cyl(0,0,-38,18.,5.),navy);
        for(int i=0;i<6;++i) {
            const double t=i*std::acos(-1.)/3.;
            screw(14.6*std::cos(t),14.6*std::sin(t),-33.,.83);
        }
        add("弯矩测量柱",cyl(0,0,-33.,10.5,22.),steel);
        add("测量区",BRepAlgoAPI_Cut(cyl(0,0,-27,11.2,9.),cyl(0,0,-28,10.55,11.)).Shape(),bronze);
        auto arm=plate(44,0,-11,116,22,8.,5.);
        for(double x:{24.,40.,56.,72.})
            arm=BRepAlgoAPI_Cut(arm,cyl(x,0,-12,5.8,12.)).Shape();
        add("偏心加载臂",arm,navy);
        for(double y:{-5.,5.}) screw(0,y,-3.,1.1);
        add("承压托盘",plate(100,0,-3.,50,40,3.,2.),metal);
    }
};
} // namespace MxTests
