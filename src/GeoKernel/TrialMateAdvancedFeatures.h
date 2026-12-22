#pragma once

#include "TrialMateFeatures.h"
#include <BRepBndLib.hxx>
#include <IntCurvesFace_Intersector.hxx>
#include <gp_Lin.hxx>
#include <gp_Sphere.hxx>

// 双端共享。几何比较使用世界坐标和 mm，返回原型坐标，保留原始面表索引。
namespace MxMateAdvanced {
enum class Kind {Width,Symmetry,Tangent};
enum class Shape {Plane,Cylinder,Sphere};
struct Feature {
    int slot=0,index=0;
    QVector3D point,axis;
    double radius=0.;
    Shape shape=Shape::Plane;
};
struct Match {
    Kind kind=Kind::Width;
    Feature moving,reference,movingSecond,referenceSecond,third;
    double movingWidth=0.,referenceWidth=0.;
    bool flip=false,internal=false;
};

class Scanner {
    static constexpr double tol=1.e-5,angleTol=1.e-7,pi=3.14159265358979323846;
    using Vec=gp_Vec;
    using Point=gp_Pnt;
    template<class T> static QVector3D vec(const T& p){return {float(p.X()),float(p.Y()),float(p.Z())};}
    static bool parallel(const Vec& a,const Vec& b){return a.Crossed(b).SquareMagnitude()<=angleTol*angleTol;}
    static bool close(double a,double b){return std::abs(a-b)<=tol;}
    struct Face {
        Feature f;
        TopoDS_Face face;
        gp_Trsf pose;
        Point origin,center;
        Vec n,x,y;
        Bnd_Box box;
        double u0=0.,u1=0.,v0=0.,v1=0.,area=0.;
        bool hole=false;
        bool plane()const{return f.shape==Shape::Plane;}
        bool cylinder()const{return f.shape==Shape::Cylinder;}
        bool inside(double u,double v,bool seam=false)const{
            if(u<u0-tol || u>u1+tol || v<v0-tol || v>v1+tol)return false;
            const auto state=BRepClass_FaceClassifier(face,gp_Pnt2d(u,v),1.e-7).State();
            return state==TopAbs_IN || (seam && state==TopAbs_ON);
        }
        bool covers(const Point& p)const{
            const Vec d(origin,p);
            return inside(d.Dot(x),d.Dot(y));
        }
        bool onRound(const Point& p)const{
            const Vec d(origin,p);
            double u=std::atan2(d.Dot(y),d.Dot(x));
            u+=2*pi*std::round(((u0+u1)*.5-u)/(2*pi));
            if(cylinder())return inside(u,d.Dot(n),true);
            const double z=std::clamp(d.Dot(n)/f.radius,-1.,1.);
            // 整球的极点是退化边。极点处经度不唯一，改用原曲面参数区间中心。
            if(std::abs(z)>1.-1.e-12)u=(u0+u1)*.5;
            return inside(u,std::asin(z),true);
        }
        Feature at(const Point& p)const{
            auto result=f;
            result.point=vec(p.Transformed(pose.Inverted()));
            return result;
        }
    };
    struct Body {
        int id=0;
        Point center;
        double volume=0.;
        gp_Trsf inverse;
        Bnd_Box bounds;
        struct Barrier {TopoDS_Face surface;Bnd_Box box;};
        std::vector<Barrier> barriers;
        std::vector<Face> faces;
    };
    std::vector<Body> bodies;
    std::vector<Feature> datums;

    // 有限直线和裁剪面参数包围矩形求交，随后还须在裁剪域内找到实点。
    static bool clip(double start,double speed,double low,double high,double& a,double& b){
        if(std::abs(speed)<1.e-12)return start>=low-tol && start<=high+tol;
        const double lo=(low-start)/speed,hi=(high-start)/speed;
        a=std::max(a,std::min(lo,hi));b=std::min(b,std::max(lo,hi));
        return b-a>tol;
    }
    static bool clipPlane(const Face& plane,const Point& p,const Vec& direction,double& lo,double& hi){
        const Vec d(plane.origin,p);
        return clip(d.Dot(plane.x),direction.Dot(plane.x),plane.u0,plane.u1,lo,hi) &&
               clip(d.Dot(plane.y),direction.Dot(plane.y),plane.v0,plane.v1,lo,hi);
    }
    static bool tangentPlane(const Face& round,const Face& plane,Match& m){
        if(round.hole || round.plane() || !plane.plane())return false;
        if(round.cylinder() && std::abs(round.n.Dot(plane.n))>angleTol)return false;
        const double r=round.f.radius;
        const double d=Vec(plane.origin,round.origin).Dot(plane.n);
        if(!close(d,r))return false; // 凸面中心必须位于实体外侧
        const auto base=round.origin.Translated(plane.n*(-d));
        if(round.cylinder()){
            double lo=round.v0,hi=round.v1;
            if(!clipPlane(plane,base,round.n,lo,hi))return false;
            bool hit=false;
            for(const double t:{.5,.25,.75,.1,.9}){
                const auto p=base.Translated(round.n*(lo+(hi-lo)*t));
                if(plane.covers(p) && round.onRound(p)){hit=true;break;}
            }
            if(!hit)return false;
        }else if(!plane.covers(base) || !round.onRound(base))return false;
        m.kind=Kind::Tangent;m.moving=round.f;m.reference=plane.f;
        return true;
    }
    static bool tangentRollers(const Face& a,const Face& b,Match& m){
        if(!a.cylinder() || !b.cylinder() || a.hole || !parallel(a.n,b.n))return false;
        const Vec d(b.origin,a.origin);
        const Vec radial=d-a.n*d.Dot(a.n);
        const double spacing=radial.Magnitude();
        const double expected=b.hole?b.f.radius-a.f.radius:a.f.radius+b.f.radius;
        if(expected<=tol || !close(spacing,expected) || spacing<=tol)return false;
        const auto base=a.origin.Translated(radial*((b.hole?1.:-1.)*a.f.radius/spacing));
        double lo=a.v0,hi=a.v1;
        if(!clip(Vec(b.origin,base).Dot(b.n),a.n.Dot(b.n),b.v0,b.v1,lo,hi))return false;
        for(const double t:{.5,.25,.75,.1,.9}){
            const auto p=base.Translated(a.n*(lo+(hi-lo)*t));
            if(!a.onRound(p) || !b.onRound(p))continue;
            m.kind=Kind::Tangent;m.moving=a.f;m.reference=b.f;m.internal=b.hole;
            return true;
        }
        return false;
    }
    // 确认两端几何处在同一有限投影范围。拒绝仅棱边相遇的“槽”和错开高度的插入件。
    struct Band {
        const Face *a,*b;
        double width;
        Point mid;
        Bnd_Box box;
    };
    struct Window {
        const Face& base;
        double x0,x1,y0,y1;
        explicit Window(const Face& a):base(a),x0(a.u0),x1(a.u1),y0(a.v0),y1(a.v1){}
        bool intersect(const Face& f){
            const Vec d(base.origin,f.origin.Translated(f.x*((f.u0+f.u1)*.5)+f.y*((f.v0+f.v1)*.5)));
            const auto extent=[&](const Vec& axis){
                return .5*(std::abs(f.x.Dot(axis))*(f.u1-f.u0)+std::abs(f.y.Dot(axis))*(f.v1-f.v0));
            };
            const double x=d.Dot(base.x),y=d.Dot(base.y),rx=extent(base.x),ry=extent(base.y);
            x0=std::max(x0,x-rx);x1=std::min(x1,x+rx);y0=std::max(y0,y-ry);y1=std::min(y1,y+ry);
            return x1-x0>tol && y1-y0>tol;
        }
        Point point(double s,double t)const{
            return base.origin.Translated(base.x*(x0+(x1-x0)*s)+base.y*(y0+(y1-y0)*t));
        }
    };
    static void bands(const Body& body,std::vector<Band>& slotsIn,std::vector<Band>& widths){
        for(size_t i=0;i<body.faces.size();++i){
            const auto& a=body.faces[i];
            if(!a.plane())continue;
            for(size_t j=i+1;j<body.faces.size();++j){
                const auto& b=body.faces[j];
                if(!b.plane() || a.n.Dot(b.n)>=0. || !parallel(a.n,b.n))continue;
                const double w=Vec(a.origin,b.origin).Dot(a.n);
                if(std::abs(w)<=tol)continue;
                Window range(a);
                if(!range.intersect(b))continue;
                Band band{&a,&b,std::abs(w),range.point(.5,.5).Translated(a.n*(w*.5)),{}};
                for(double x:{0.,1.})for(double y:{0.,1.}){
                    const auto p=range.point(x,y);band.box.Add(p);band.box.Add(p.Translated(a.n*w));
                }
                band.box.Enlarge(tol);
                (w>0.?slotsIn:widths).push_back(std::move(band));
            }
        }
    }
    // 仅同中心不足以证明两处直接配对。沿两侧间隙检查有界线段，排除中间的挡板、垫片和台阶。
    bool clearGaps(const Band& slot,const Point& mid,double half,int insert)const{
        const double limit=slot.width*.5;
        if(limit-half<=tol)return true;
        const gp_Lin line(mid,gp_Dir(slot.a->n));
        Bnd_Box segment;
        segment.Add(mid.Translated(slot.a->n*limit));segment.Add(mid.Translated(slot.a->n*(-limit)));
        for(const auto& body:bodies){
            if(body.bounds.IsOut(segment) || body.bounds.IsOut(line))continue;
            const auto local=line.Transformed(body.inverse);
            const auto range=segment.Transformed(body.inverse);
            for(const auto& f:body.barriers){
                if(f.box.IsOut(range) || f.box.IsOut(local))continue;
                IntCurvesFace_Intersector hit(f.surface,1.e-7);
                hit.Perform(local,-limit-tol,limit+tol);
                if(!hit.IsDone())return false;
                for(int i=1;i<=hit.NbPnt();++i){
                    const double d=std::abs(hit.WParameter(i));
                    if(d<half-tol || d>limit+tol)continue;
                    if(body.id==slot.a->f.slot && d>=limit-tol)continue;
                    if(body.id==insert && d<=half+tol)continue;
                    return false;
                }
            }
        }
        return true;
    }
    bool centeredFaces(const Band& slot,const Band& insert,Match& m)const{
        const auto& a=*slot.a;
        const auto& c=*insert.a;
        if(insert.width>slot.width+1.e-7 || !parallel(a.n,c.n) ||
           std::abs(Vec(slot.mid,insert.mid).Dot(a.n))>tol)return false;
        Window overlap(a);
        if(!overlap.intersect(*slot.b) || !overlap.intersect(c) || !overlap.intersect(*insert.b))return false;
        for(double u:{.5,.25,.75,.1,.9})for(double v:{.5,.25,.75,.1,.9}){
            const auto p=overlap.point(u,v);
            if(!a.covers(p) || !slot.b->covers(p) || !c.covers(p) || !insert.b->covers(p))continue;
            const auto mid=p.Translated(a.n*(slot.width*.5));
            if(!clearGaps(slot,mid,insert.width*.5,c.f.slot))continue;
            m.moving=c.at(mid);m.movingSecond=insert.b->f;
            // 插入件第一面的外法向与第一面指向第二面的宽度方向相反。
            m.moving.axis=-m.moving.axis;
            m.reference=a.at(mid);m.referenceSecond=slot.b->f;
            m.movingWidth=insert.width;m.referenceWidth=slot.width;m.flip=c.n.Dot(a.n)>0.;
            return true;
        }
        return false;
    }
    bool centeredRound(const Band& slot,const Face& insert,Match& m)const{
        const auto& a=*slot.a;
        if(insert.hole || insert.plane() || insert.f.radius*2>slot.width+1.e-7 ||
           std::abs(Vec(slot.mid,insert.center).Dot(a.n))>tol)return false;
        Point p=insert.center;
        if(insert.cylinder()){
            if(std::abs(a.n.Dot(insert.n))>angleTol)return false;
            double lo=insert.v0,hi=insert.v1;
            if(!clipPlane(a,insert.origin,insert.n,lo,hi) || !clipPlane(*slot.b,insert.origin,insert.n,lo,hi))return false;
            bool hit=false;
            for(double t:{.5,.25,.75,.1,.9}){
                p=insert.origin.Translated(insert.n*(lo+(hi-lo)*t));
                if(!a.covers(p) || !slot.b->covers(p))continue;
                if((insert.onRound(p.Translated(a.n*insert.f.radius)) ||
                   insert.onRound(p.Translated(a.n*(-insert.f.radius)))) &&
                   clearGaps(slot,p,insert.f.radius,insert.f.slot)){hit=true;break;}
            }
            if(!hit)return false;
        }else if(!a.covers(p) || !slot.b->covers(p) || !clearGaps(slot,p,insert.f.radius,insert.f.slot))return false;
        m.moving=insert.at(p);
        m.reference=a.at(p);m.referenceSecond=slot.b->f;
        m.movingWidth=insert.cylinder()?2.*insert.f.radius:0.;m.referenceWidth=slot.width;
        return true;
    }
    // 第三平面必须真实存在。用实体体积、质心和镜像后的同类特征交叉确认，不凭两点自造基准。
    static bool mirror(const Body& a,const Body& b,const Feature& plane,const Point& origin,const Vec& n,Match& m){
        const Vec ab(a.center,b.center);
        const double d=Vec(origin,a.center).Dot(n);
        if(std::abs(d)<=tol || (ab+n*(2*d)).Magnitude()>tol)return false;
        for(const auto& x:a.faces){
            const auto reflected=x.center.Translated(n*(-2.*Vec(origin,x.center).Dot(n)));
            if(reflected.Distance(x.center)<tol)continue;
            for(const auto& y:b.faces){
                if(x.f.shape!=y.f.shape || x.hole!=y.hole || !close(x.f.radius,y.f.radius) ||
                   std::abs(x.area-y.area)>1.e-5*std::max(x.area,y.area) || y.center.Distance(reflected)>tol)continue;
                const auto dir=x.n-n*(2.*n.Dot(x.n));
                if(x.plane() && (dir-y.n).Magnitude()>angleTol)continue;
                if(x.cylinder() && !parallel(dir,y.n))continue;
                m.kind=Kind::Symmetry;m.moving=x.f;m.reference=y.f;m.third=plane;
                return true;
            }
        }
        return false;
    }
public:
    void appendDatum(int id,QVector3D point,QVector3D normal){
        if(id<=0 || normal.isNull() || !std::isfinite(point.lengthSquared()+normal.lengthSquared()))return;
        datums.push_back({0,id,point,normal.normalized()});
    }
    void appendShapes(int slot,const TopTools_IndexedMapOfShape& faces,const QMatrix4x4& world,const TopoDS_Shape& part){
        if(slot<=0 || part.IsNull() || !world.isAffine() || std::abs(world.determinant()-1.f)>2.e-4f)return;
        TopTools_IndexedMapOfShape solidFaces;
        for(TopExp_Explorer it(part,TopAbs_SOLID);it.More();it.Next())TopExp::MapShapes(it.Current(),TopAbs_FACE,solidFaces);
        if(!solidFaces.Extent())return;
        gp_Trsf pose;
        pose.SetValues(world(0,0),world(0,1),world(0,2),world(0,3),world(1,0),world(1,1),world(1,2),world(1,3),
                       world(2,0),world(2,1),world(2,2),world(2,3));
        pose.SetScaleFactor(1.);
        Body body;body.id=slot;body.inverse=pose.Inverted();
        try {
            GProp_GProps mass;BRepGProp::VolumeProperties(part,mass,true);
            body.volume=std::abs(mass.Mass());body.center=mass.CentreOfMass().Transformed(pose);
        }catch(const Standard_Failure&){body.volume=0.;}
        for(int i=1;i<=faces.Extent();++i)try{
            if(!solidFaces.Contains(faces(i)))continue;
            Face f;
            f.face=TopoDS::Face(faces(i));
            if(f.face.Orientation()!=TopAbs_FORWARD && f.face.Orientation()!=TopAbs_REVERSED)continue;
            BRepBndLib::Add(f.face,f.box,false);
            if(f.box.IsVoid() || f.box.IsOpen())continue;
            body.barriers.push_back({f.face,f.box});
            f.box=f.box.Transformed(pose);f.box.Enlarge(tol);
            body.bounds.Add(f.box);
            BRepAdaptor_Surface surface(f.face);
            const auto type=surface.GetType();
            if(type!=GeomAbs_Plane && type!=GeomAbs_Cylinder && type!=GeomAbs_Sphere)continue;
            f.u0=surface.FirstUParameter();f.u1=surface.LastUParameter();
            f.v0=surface.FirstVParameter();f.v1=surface.LastVParameter();
            if(!(f.u0<f.u1 && f.v0<f.v1) || std::abs(f.u0)+std::abs(f.u1)+std::abs(f.v0)+std::abs(f.v1)>1.e12)continue;
            if(type!=GeomAbs_Plane && f.u1-f.u0<2.6)continue;
            f.pose=pose;f.f.slot=slot;f.f.index=i;
            const bool reversed=f.face.Orientation()==TopAbs_REVERSED;
            GProp_GProps props;BRepGProp::SurfaceProperties(f.face,props);
            if(!(props.Mass()>1.e-5))continue;
            f.area=props.Mass();
            gp_Ax3 frame;
            Point p=props.CentreOfMass();
            if(type==GeomAbs_Plane)frame=surface.Plane().Position();
            else if(type==GeomAbs_Cylinder){
                f.f.shape=Shape::Cylinder;frame=surface.Cylinder().Position();f.f.radius=surface.Cylinder().Radius();
                const Vec axis(frame.Direction());
                p=frame.Location().Translated(axis*Vec(frame.Location(),p).Dot(axis));
            }else{
                f.f.shape=Shape::Sphere;frame=surface.Sphere().Position();f.f.radius=surface.Sphere().Radius();
                p=frame.Location();
            }
            f.hole=!f.plane() && (reversed==frame.Direct());
            f.f.point=vec(p);
            const double sign=f.plane() && reversed?-1.:1.;
            if(type!=GeomAbs_Sphere)f.f.axis=vec(Vec(frame.Direction())*sign);
            frame.Transform(pose);
            f.x=Vec(frame.XDirection());f.y=Vec(frame.YDirection());f.n=Vec(frame.Direction())*sign;
            f.origin=frame.Location();f.center=p.Transformed(pose);
            body.faces.push_back(std::move(f));
        }catch(const Standard_Failure&){continue;}
        std::stable_sort(body.faces.begin(),body.faces.end(),[](const Face& a,const Face& b){return a.area>b.area;});
        if(!body.barriers.empty())bodies.push_back(std::move(body));
    }
    std::vector<Match> matches(int onlySlot=0,int otherSlot=0)const{
        std::vector<Match> result;
        if(onlySlot && otherSlot==onlySlot)return result;
        const auto allowed=[&](int a,int b){
            return a!=b && (!onlySlot || onlySlot==a || onlySlot==b) && (!otherSlot || otherSlot==a || otherSlot==b);
        };
        std::vector<Band> channels,widths;
        std::vector<const Face*> order,planes;
        for(const auto& body:bodies){
            for(const auto& f:body.faces)if(f.plane())planes.push_back(&f);
            if(onlySlot && otherSlot && body.id!=onlySlot && body.id!=otherSlot)continue;
            bands(body,channels,widths);
            for(const auto& f:body.faces)order.push_back(&f);
        }
        std::map<std::pair<int,int>,std::vector<std::pair<Vec,Match>>> centered;
        const auto keep=[&](const Vec& n,const Match& m){
            auto& list=centered[{m.moving.slot,m.reference.slot}];
            for(auto& entry:list)if(parallel(n,entry.first)){
                auto& old=entry.second;
                const auto score=[](const Match& x){return std::make_pair(int(x.moving.shape),x.referenceWidth-x.movingWidth);};
                if(score(m)<score(old))old=m;
                return;
            }
            list.emplace_back(n,m);
        };
        for(const auto& slot:channels){
            for(const auto& insert:widths){
                if(!allowed(insert.a->f.slot,slot.a->f.slot) || slot.box.IsOut(insert.box))continue;
                Match m;
                try{if(centeredFaces(slot,insert,m))keep(slot.a->n,m);}catch(const Standard_Failure&){}
            }
            for(const auto* f:order){
                if(f->plane() || !allowed(f->f.slot,slot.a->f.slot) || slot.box.IsOut(f->box))continue;
                Match m;
                try{if(centeredRound(slot,*f,m))keep(slot.a->n,m);}catch(const Standard_Failure&){}
            }
        }
        for(const auto& group:centered)for(const auto& item:group.second)result.push_back(item.second);
        // 按 X 区间扫描，只有包围盒相交的邻近曲面才做相切判定。
        std::stable_sort(order.begin(),order.end(),[](const Face* a,const Face* b){
            return a->box.CornerMin().X()<b->box.CornerMin().X();
        });
        std::map<std::pair<int,int>,std::vector<std::pair<const Face*,const Face*>>> touches;
        for(size_t i=0;i<order.size();++i){
            const auto& a=*order[i];
            const double right=a.box.CornerMax().X();
            for(size_t j=i+1;j<order.size();++j)try{
                const auto& b=*order[j];
                if(b.box.CornerMin().X()>right)break;
                if(!allowed(a.f.slot,b.f.slot) || (a.plane() && b.plane()) || a.box.IsOut(b.box))continue;
                const bool swap=a.plane() || (!b.plane() && a.hole);
                const auto& x=swap?b:a;const auto& y=swap?a:b;
                Match m;
                if(!(y.plane()?tangentPlane(x,y,m):tangentRollers(x,y,m)))continue;
                m.flip=y.cylinder() && x.n.Dot(y.n)<0.;
                auto& seen=touches[{x.f.slot,y.f.slot}];
                const auto same=[](const Face& f,const Face& g){
                    if(f.f.shape!=g.f.shape || !close(f.f.radius,g.f.radius))return false;
                    if(f.plane())return parallel(f.n,g.n) && std::abs(Vec(f.center,g.center).Dot(f.n))<tol;
                    if(f.cylinder())return parallel(f.n,g.n) && Vec(f.center,g.center).Crossed(f.n).Magnitude()<tol;
                    return f.center.Distance(g.center)<tol;
                };
                if(std::any_of(seen.begin(),seen.end(),[&](const auto& prev){
                    return same(x,*prev.first) && same(y,*prev.second);
                }))continue;
                seen.emplace_back(&x,&y);result.push_back(m);
            }catch(const Standard_Failure&){continue;}
        }
        for(size_t i=0;i<bodies.size();++i)for(size_t j=0;j<i;++j)try{
            const auto& a=bodies[i];const auto& b=bodies[j];
            if(!allowed(a.id,b.id) || a.volume<=tol || a.faces.size()!=b.faces.size() ||
               std::abs(a.volume-b.volume)>1.e-5*std::max(a.volume,b.volume))continue;
            Match m;
            for(const auto& plane:datums){
                const Point p(plane.point.x(),plane.point.y(),plane.point.z());
                Vec n(plane.axis.x(),plane.axis.y(),plane.axis.z());n.Normalize();
                if(mirror(a,b,plane,p,n,m))break;
            }
            if(m.kind!=Kind::Symmetry)for(const auto* plane:planes){
                if(plane->f.slot==a.id || plane->f.slot==b.id)continue;
                const Vec ab(a.center,b.center);
                if(ab.Crossed(plane->n).Magnitude()>tol)continue;
                if(std::abs(Vec(plane->origin,a.center).Dot(plane->n)*2+ab.Dot(plane->n))>tol)continue;
                if(!plane->covers(a.center))continue;
                if(mirror(a,b,plane->f,plane->origin,plane->n,m))break;
            }
            if(m.kind==Kind::Symmetry)result.push_back(m);
        }catch(const Standard_Failure&){continue;}
        return result;
    }
};
}
