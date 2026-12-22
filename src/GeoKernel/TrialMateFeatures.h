#pragma once

#include <QMatrix4x4>
#include <QVector3D>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Trsf.hxx>
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

// 两端共用的几何筛选。长度单位 mm，索引沿用传入的面表，锚点和方向保留在原型坐标中。
namespace MxMateFeatures {
struct Surface {
    int slot=0,index=0;
    QVector3D point,axis;
    double radius=0.;
    bool hole=false;
};
struct Pair {
    Surface first,second;
    bool coaxial=false;
    double value=0.,clearance=0.,overlap=0.;
    QVector3D worldPoint; // 轴向重叠区中点，或第二个平面上相交区域的形心
};

class Scanner {
    static constexpr double linearTol=1.e-5, angularTol=1.e-7;
    struct Patch {
        Surface local;
        TopoDS_Face face;
        gp_Trsf world;
        gp_Ax3 frame;
        gp_Dir direction;
        double u0=0.,u1=0.,v0=0.,v1=0.;
        Bnd_Box box;
        bool cylinder() const {return local.radius>0.;}
    };
    std::vector<Patch> patches;
    template<class T> static QVector3D vec(const T& v) {
        return {float(v.X()),float(v.Y()),float(v.Z())};
    }
    static bool parallel(const gp_Dir& a,const gp_Dir& b) {
        return gp_Vec(a).Crossed(gp_Vec(b)).SquareMagnitude()<=angularTol*angularTol;
    }
    static void bounds(Patch& s) {
        const auto& f=s.frame;
        if(s.cylinder()){
            for(const double v:{s.v0,s.v1})s.box.Add(f.Location().Translated(gp_Vec(f.Direction())*v));
            s.box.Enlarge(s.local.radius);
        }else{
            for(const double u:{s.u0,s.u1})for(const double v:{s.v0,s.v1})
                s.box.Add(f.Location().Translated(gp_Vec(f.XDirection())*u+gp_Vec(f.YDirection())*v));
        }
    }
    // 不以整根无限轴线推断柱面配合。落在两侧实际裁剪域内才算有材料重叠。
    static bool insideCylinder(const Patch& s,const gp_Vec& ray,double v) {
        constexpr double turn=6.283185307179586;
        double u=std::atan2(ray.Dot(gp_Vec(s.frame.YDirection())),ray.Dot(gp_Vec(s.frame.XDirection())));
        u+=turn*std::round((.5*(s.u0+s.u1)-u)/turn);
        if(u<s.u0 || u>s.u1)return false;
        return BRepClass_FaceClassifier(s.face,gp_Pnt2d(u,v),1.e-7).State()==TopAbs_IN;
    }
    static bool shaftInBore(const Patch& shaft,const Patch& bore,Pair& pair) {
        if(shaft.local.hole || !bore.local.hole)return false;
        const double dr=bore.local.radius-shaft.local.radius;
        if(dr< -linearTol || dr>std::min(2.,shaft.local.radius*.15)+linearTol)return false;
        const gp_Vec offset(shaft.frame.Location(),bore.frame.Location());
        const gp_Vec axis(shaft.direction);
        if(offset.Crossed(axis).Magnitude()>linearTol)return false;
        const double sign=shaft.direction.Dot(bore.direction)<0.?-1.:1.;
        const double start=offset.Dot(axis);
        const double lo=std::max(shaft.v0,start+std::min(sign*bore.v0,sign*bore.v1));
        const double hi=std::min(shaft.v1,start+std::max(sign*bore.v0,sign*bore.v1));
        if(hi-lo<=linearTol)return false;
        for(double fraction:{.5,.2,.8}){
            const double v=lo+(hi-lo)*fraction;
            for(int i=0;i<12;++i){
                const double u=shaft.u0+(i+.5)*(shaft.u1-shaft.u0)/12.;
                const auto ray=gp_Vec(shaft.frame.XDirection())*std::cos(u)+gp_Vec(shaft.frame.YDirection())*std::sin(u);
                if(!insideCylinder(shaft,ray,v) || !insideCylinder(bore,ray,sign*(v-start)))continue;
                pair={shaft.local,bore.local,true,0.,std::max(0.,dr),hi-lo,
                      vec(shaft.frame.Location().Translated(axis*((lo+hi)*.5)))};
                return true;
            }
        }
        return false;
    }
    // 先将相对平面沿法向投影到同一平面，再求有界公共面。边缘相触、孔内和外包框重叠均不算。
    static bool opposedFaces(const Patch& a,const Patch& b,double limit,Pair& pair) {
        if(a.direction.Dot(b.direction)>=0.)return false;
        const double d=gp_Vec(b.frame.Location(),a.frame.Location()).Dot(gp_Vec(b.direction));
        if(d< -linearTol || d>limit+linearTol)return false;
        gp_Trsf projection;
        projection.SetTranslation(gp_Vec(b.direction)*(-d));
        auto footprint=a.box.Transformed(projection);
        footprint.Enlarge(linearTol);
        if(footprint.IsOut(b.box))return false;
        const auto shifted=projection.Multiplied(a.world);
        TopTools_ListOfShape first,second;
        first.Append(a.face.Moved(TopLoc_Location(shifted)));
        second.Append(b.face.Moved(TopLoc_Location(b.world)));
        BRepAlgoAPI_Common section;
        section.SetNonDestructive(true);
        section.SetArguments(first);
        section.SetTools(second);
        section.Build();
        if(!section.IsDone() || section.HasErrors() || section.Shape().IsNull())return false;
        GProp_GProps props;
        BRepGProp::SurfaceProperties(section.Shape(),props);
        // 过滤变换舍入造成的擦边细条，面积单位为 mm²。
        if(!(props.Mass()>1.e-5))return false;
        pair={a.local,b.local,false,d<=linearTol?0.:d,0.,props.Mass(),vec(props.CentreOfMass())};
        return true;
    }
    // 分裂的圆柱面或同向的多个台阶只保留一个独立的约束方向。
    struct Match { Pair pair; gp_Dir direction; gp_Pnt origin; };
    static void retain(std::vector<Match>& found,const Patch& a,const Pair& pair) {
        for(auto& old:found){
            auto& prev=old.pair;
            if(prev.coaxial!=pair.coaxial || !parallel(old.direction,a.direction))continue;
            if(pair.coaxial && gp_Vec(old.origin,a.frame.Location()).Crossed(gp_Vec(a.direction)).Magnitude()>linearTol)
                continue;
            if(pair.value<prev.value || (pair.value==prev.value &&
                (pair.overlap>prev.overlap || (pair.overlap==prev.overlap && pair.clearance<prev.clearance))))
                old={pair,a.direction,a.frame.Location()};
            return;
        }
        found.push_back({pair,a.direction,a.frame.Location()});
    }
public:
    void appendShapes(int slot,const TopTools_IndexedMapOfShape& faces,const QMatrix4x4& world,
                      const TopoDS_Shape& part=TopoDS_Shape()) {
        if(slot<=0 || !world.isAffine() || std::abs(world.determinant()-1.f)>2.e-4f)return;
        TopTools_IndexedMapOfShape solidFaces;
        if(!part.IsNull()){
            for(TopExp_Explorer it(part,TopAbs_SOLID);it.More();it.Next())
                TopExp::MapShapes(it.Current(),TopAbs_FACE,solidFaces);
            if(!solidFaces.Extent())return;
        }
        gp_Trsf pose;
        pose.SetValues(world(0,0),world(0,1),world(0,2),world(0,3),
                       world(1,0),world(1,1),world(1,2),world(1,3),
                       world(2,0),world(2,1),world(2,2),world(2,3));
        pose.SetScaleFactor(1.); // 单精度旋转矩阵的舍入误差不构成零件缩放。
        for(int index=1;index<=faces.Extent();++index)try {
            if(!part.IsNull() && !solidFaces.Contains(faces(index)))continue;
            Patch s;
            s.world=pose;
            s.face=TopoDS::Face(faces(index));
            if(s.face.Orientation()!=TopAbs_FORWARD && s.face.Orientation()!=TopAbs_REVERSED)continue;
            BRepAdaptor_Surface surface(s.face);
            const auto kind=surface.GetType();
            if(kind!=GeomAbs_Cylinder && kind!=GeomAbs_Plane)continue;
            s.u0=surface.FirstUParameter();s.u1=surface.LastUParameter();
            s.v0=surface.FirstVParameter();s.v1=surface.LastVParameter();
            if(!(s.u0<s.u1 && s.v0<s.v1) || std::abs(s.u0)+std::abs(s.u1)+std::abs(s.v0)+std::abs(s.v1)>1.e12)continue;
            s.local.slot=slot;s.local.index=index;
            const bool reversed=s.face.Orientation()==TopAbs_REVERSED;
            if(kind==GeomAbs_Cylinder){
                // 过滤倒圆角，保留常见的 STEP 半圆分片。
                if(s.u1-s.u0<2.6)continue;
                const auto cylinder=surface.Cylinder();
                s.frame=cylinder.Position();
                s.local.radius=cylinder.Radius();
                s.local.hole=(reversed==s.frame.Direct());
                s.direction=s.frame.Direction();
                s.local.point=vec(s.frame.Location().Translated(gp_Vec(s.direction)*((s.v0+s.v1)*.5)));
            }else{
                s.frame=surface.Plane().Position();
                s.direction=s.frame.Direction();
                if(reversed)s.direction.Reverse();
                const double u=(s.u0+s.u1)*.5,v=(s.v0+s.v1)*.5;
                s.local.point=vec(surface.Value(u,v));
            }
            s.local.axis=vec(s.direction);
            s.frame.Transform(pose);
            s.direction.Transform(pose);
            bounds(s);
            patches.push_back(std::move(s));
        }catch(const Standard_Failure&){continue;}
    }
    std::vector<Pair> pairs(double maxGap=1.,int onlySlot=0,int otherSlot=0) const {
        if(!std::isfinite(maxGap) || maxGap<0. || (onlySlot && onlySlot==otherSlot))return {};
        std::vector<const Patch*> order;
        for(const auto& s:patches){
            if(onlySlot && otherSlot && s.local.slot!=onlySlot && s.local.slot!=otherSlot)continue;
            order.push_back(&s);
        }
        std::stable_sort(order.begin(),order.end(),[](const Patch* a,const Patch* b){
            return a->box.CornerMin().X()<b->box.CornerMin().X();
        });
        std::map<std::pair<int,int>,std::vector<Match>> groups;
        for(size_t i=0;i<order.size();++i){
            const auto& a=*order[i];
            auto broad=a.box;
            broad.SetGap(broad.GetGap()+(a.cylinder()?0.:maxGap)+linearTol);
            const double right=broad.CornerMax().X();
            for(size_t j=i+1;j<order.size();++j){
                const auto& b=*order[j];
                if(b.box.CornerMin().X()>right)break;
                const int x=a.local.slot,y=b.local.slot;
                if(x==y || (onlySlot && onlySlot!=x && onlySlot!=y) || (otherSlot && otherSlot!=x && otherSlot!=y) ||
                   a.cylinder()!=b.cylinder() || broad.IsOut(b.box) || !parallel(a.direction,b.direction))continue;
                try {
                    Pair pair;
                    if(a.cylinder()){
                        if(!(a.local.hole?shaftInBore(b,a,pair):shaftInBore(a,b,pair)))continue;
                    }else if(!(x>y?opposedFaces(a,b,maxGap,pair):opposedFaces(b,a,maxGap,pair)))continue;
                    retain(groups[std::minmax(x,y)],a,pair);
                }catch(const Standard_Failure&){continue;}
            }
        }
        std::vector<Pair> result;
        for(const auto& group:groups)for(const auto& m:group.second)result.push_back(m.pair);
        std::stable_sort(result.begin(),result.end(),[](const Pair& a,const Pair& b){
            if(a.coaxial!=b.coaxial)return a.coaxial;
            if(a.value!=b.value)return a.value<b.value;
            return a.overlap>b.overlap;
        });
        return result;
    }
};
}
