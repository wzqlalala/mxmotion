#ifndef MOTION_PARALLEL_PRISM_CONTACT_H
#define MOTION_PARALLEL_PRISM_CONTACT_H

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include "motion/core/Coordsys.h"

namespace motion {
namespace collision {

/// Double-precision separating-axis reconstruction for two convex Z prisms
/// whose extrusion axes are parallel in world space. The input vertices retain
/// the original lower-CCW/upper-matching ordering from the exact decomposition.
/// Bullet still discovers candidate pairs. This reconstruction is exact for
/// supported parallel prisms. Witnesses are clipped to their support features;
/// only computed double roundoff is used for feature equality/containment.
/// The legacy point_tolerance argument never expands material or changes depth.
struct ParallelPrismContact {
    bool supported = false;
    bool valid = false;
    bool separated = false;
    MotionVector<> normal, pointA, pointB;
    double distance = 0;
};

inline ParallelPrismContact ReconstructParallelPrismContact(
    const std::vector<MotionVector<>>& verticesA, const MotionCoordsys<>& frameA,
    const std::vector<MotionVector<>>& verticesB, const MotionCoordsys<>& frameB,
    const MotionVector<>& reference_world, double point_tolerance) {
    ParallelPrismContact result;
    if(verticesA.size()<6||verticesB.size()<6||verticesA.size()%2||verticesB.size()%2||
       !std::isfinite(point_tolerance)||point_tolerance<0)return result;
    const auto axisA=frameA.rot.Rotate(MotionVector<>(0,0,1));
    const auto axisB=frameB.rot.Rotate(MotionVector<>(0,0,1));
    // Allow only arithmetic noise in parallel/antiparallel extrusion axes;
    // a genuinely tilted prism requires the full 3D SAT axes and is untouched.
    if(Vcross(axisA,axisB).Length()>64*std::numeric_limits<double>::epsilon())return result;
    result.supported=true;
    std::vector<MotionVector<>> b;
    b.reserve(verticesB.size());
    for(const auto& p:verticesB)b.push_back(frameA.TransformParentToLocal(frameB.TransformLocalToParent(p)));
    double best=-std::numeric_limits<double>::infinity(),supportA=0,supportB=0;
    MotionVector<> direction;
    auto evaluate=[&](MotionVector<> n) {
        const double length=n.Length();if(length<=1e-14)return;
        n/=length;
        double amin=1e300,amax=-1e300,bmin=1e300,bmax=-1e300;
        for(const auto& p:verticesA){const double x=Vdot(p,n);amin=std::min(amin,x);amax=std::max(amax,x);}
        for(const auto& p:b){const double x=Vdot(p,n);bmin=std::min(bmin,x);bmax=std::max(bmax,x);}
        const double positive=bmin-amax,negative=amin-bmax;
        // Interval endpoints, rather than cell centroids, also orient axes
        // correctly for containment and the long thin decomposition cells.
        if(positive>best){best=positive;direction=n;supportA=amax;supportB=bmin;}
        if(negative>best){best=negative;direction=-n;supportA=-amin;supportB=-bmax;}
    };
    const std::vector<MotionVector<>>* polygons[] = {&verticesA, &b};
    for(const auto* polygon : polygons) {
        const std::size_t n=polygon->size()/2;
        for(std::size_t i=0;i<n;++i) {
            const auto edge=(*polygon)[(i+1)%n]-(*polygon)[i];
            evaluate(MotionVector<>(edge.y(),-edge.x(),0));
        }
    }
    evaluate(MotionVector<>(0,0,1));
    if(!std::isfinite(best))return result;
    result.separated=best>0;
    if(result.separated){result.valid=true;result.distance=best;return result;}
    const auto reference=frameA.TransformParentToLocal(reference_world);
    double scale=std::numeric_limits<double>::min();
    for(const auto* polygon:polygons)for(const auto& p:*polygon)
        scale=std::max({scale,std::abs(p.x()),std::abs(p.y()),std::abs(p.z())});
    // Feature equality and final containment checks need only the arithmetic
    // error of double support projections. The caller's float localization
    // tolerance never widens a feature, changes a depth, or creates material.
    const double roundoff=64*std::numeric_limits<double>::epsilon()*scale;
    MotionVector<> a_point,b_point;
    auto closest=[](double value,double lo,double hi){return std::max(lo,std::min(hi,value));};
    if(std::abs(direction.z())<.5) {
        const MotionVector<> tangent(-direction.y(),direction.x(),0);
        auto feature=[&](const std::vector<MotionVector<>>& vertices,double support) {
            double lo=1e300,hi=-1e300;
            for(const auto& p:vertices)if(std::abs(Vdot(p,direction)-support)<=roundoff) {
                const double t=Vdot(p,tangent);lo=std::min(lo,t);hi=std::max(hi,t);
            }
            return std::make_pair(lo,hi);
        };
        const auto ta=feature(verticesA,supportA),tb=feature(b,supportB);
        double tlo=std::max(ta.first,tb.first),thi=std::min(ta.second,tb.second);
        double alo=1e300,ahi=-1e300,blo=1e300,bhi=-1e300;
        for(const auto& p:verticesA){alo=std::min(alo,p.z());ahi=std::max(ahi,p.z());}
        for(const auto& p:b){blo=std::min(blo,p.z());bhi=std::max(bhi,p.z());}
        double zlo=std::max(alo,blo),zhi=std::min(ahi,bhi);
        if(tlo>thi+roundoff||zlo>zhi+roundoff)return result;
        if(tlo>thi)tlo=thi=.5*tlo+.5*thi;
        if(zlo>zhi)zlo=zhi=.5*zlo+.5*zhi;
        const double t=closest(Vdot(reference,tangent),tlo,thi),z=closest(reference.z(),zlo,zhi);
        a_point=supportA*direction+t*tangent+MotionVector<>(0,0,z);
        b_point=supportB*direction+t*tangent+MotionVector<>(0,0,z);
    } else {
        auto polygon=[](const std::vector<MotionVector<>>& vertices) {
            std::vector<MotionVector<>> p(vertices.begin(),vertices.begin()+vertices.size()/2);
            double area=0;const auto origin=p.front();
            for(std::size_t i=0;i<p.size();++i){auto a=p[i]-origin,b=p[(i+1)%p.size()]-origin;area+=a.x()*b.y()-a.y()*b.x();}
            if(area<0)std::reverse(p.begin(),p.end());
            return p;
        };
        auto intersection=polygon(verticesA);const auto clip=polygon(b);
        for(std::size_t i=0;i<clip.size()&&!intersection.empty();++i) {
            const auto edge=clip[(i+1)%clip.size()]-clip[i];
            auto side=[&](const MotionVector<>& p){const auto q=p-clip[i];return edge.x()*q.y()-edge.y()*q.x();};
            std::vector<MotionVector<>> output;
            auto previous=intersection.back();double previous_side=side(previous);
            for(const auto& current:intersection) {
                const double current_side=side(current);
                if((current_side>=0)!=(previous_side>=0)) {
                    const double fraction=previous_side/(previous_side-current_side);
                    output.push_back(previous+fraction*(current-previous));
                }
                if(current_side>=0)output.push_back(current);
                previous=current;previous_side=current_side;
            }
            intersection=std::move(output);
        }
        if(intersection.empty())return result;
        MotionVector<> witness(reference.x(),reference.y(),0);
        double intersection_area=0;
        for(std::size_t i=0;i<intersection.size();++i) {
            const auto a=intersection[i]-intersection.front(),c=intersection[(i+1)%intersection.size()]-intersection.front();
            intersection_area+=a.x()*c.y()-a.y()*c.x();
        }
        bool inside=intersection.size()>=3&&intersection_area>roundoff*roundoff;
        for(std::size_t i=0;i<intersection.size();++i) {
            const auto edge=intersection[(i+1)%intersection.size()]-intersection[i],q=witness-intersection[i];
            if(edge.x()*q.y()-edge.y()*q.x()<0)inside=false;
        }
        if(!inside) {
            double distance=1e300;
            for(std::size_t i=0;i<intersection.size();++i) {
                MotionVector<> a=intersection[i],e=intersection[(i+1)%intersection.size()]-a;
                a.z()=0;e.z()=0;
                const double length2=e.Length2();
                const double fraction=length2>0?closest(Vdot(MotionVector<>(reference.x(),reference.y(),0)-a,e)/length2,0,1):0;
                const auto point=a+fraction*e;
                const double d=(point-MotionVector<>(reference.x(),reference.y(),0)).Length2();
                if(d<distance){distance=d;witness=point;}
            }
        }
        a_point=MotionVector<>(witness.x(),witness.y(),supportA*direction.z());
        b_point=MotionVector<>(witness.x(),witness.y(),supportB*direction.z());
    }
    auto finite_face=[&](const std::vector<MotionVector<>>& vertices,const MotionVector<>& p) {
        const std::size_t n=vertices.size()/2;
        double lo=1e300,hi=-1e300,area=0;
        for(const auto& v:vertices){lo=std::min(lo,v.z());hi=std::max(hi,v.z());}
        if(p.z()<lo-8*roundoff||p.z()>hi+8*roundoff)return false;
        const auto& origin=vertices.front();
        for(std::size_t i=0;i<n;++i) {
            const auto u=vertices[i]-origin,v=vertices[(i+1)%n]-origin;
            area+=u.x()*v.y()-u.y()*v.x();
        }
        const double orientation=area>=0?1:-1;
        for(std::size_t i=0;i<n;++i) {
            const auto e=vertices[(i+1)%n]-vertices[i],q=p-vertices[i];
            if(orientation*(e.x()*q.y()-e.y()*q.x()) < -8*roundoff*std::hypot(e.x(),e.y()))return false;
        }
        return true;
    };
    if(!finite_face(verticesA,a_point)||!finite_face(b,b_point))return result;
    result.normal=frameA.rot.Rotate(direction);
    result.pointA=frameA.TransformLocalToParent(a_point);
    result.pointB=frameA.TransformLocalToParent(b_point);
    result.distance=Vdot(result.pointB-result.pointA,result.normal);
    result.valid=true;
    return result;
}

}  // namespace collision
}  // namespace motion
#endif
