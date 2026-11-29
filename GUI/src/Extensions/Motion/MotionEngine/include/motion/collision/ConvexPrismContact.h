#ifndef MOTION_CONVEX_PRISM_CONTACT_H
#define MOTION_CONVEX_PRISM_CONTACT_H

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
#include "motion/collision/ParallelPrismContact.h"

namespace motion {
namespace collision {

using ConvexPrismContact = ParallelPrismContact;

namespace convex_prism_detail {

struct Point2 {
    double x, y;
    Point2 operator+(const Point2& b) const { return {x+b.x,y+b.y}; }
    Point2 operator-(const Point2& b) const { return {x-b.x,y-b.y}; }
    Point2 operator*(double s) const { return {x*s,y*s}; }
};
using Feature = std::vector<Point2>;

inline long double Cross(const Point2& a,const Point2& b) {
    return static_cast<long double>(a.x)*b.y-static_cast<long double>(a.y)*b.x;
}
inline long double Side(const Point2& a,const Point2& b,const Point2& p) { return Cross(b-a,p-a); }
inline double Dot(const Point2& a,const Point2& b) { return a.x*b.x+a.y*b.y; }
inline double Length(const Point2& a) { return std::hypot(a.x,a.y); }
inline double Length(const MotionVector<>& a) { return std::hypot(std::hypot(a.x(),a.y()),a.z()); }
inline double Clamp(double v,double lo,double hi) { return std::max(lo,std::min(hi,v)); }
inline double Projection(const MotionVector<>& p,const MotionVector<>& n) {
    return static_cast<double>(static_cast<long double>(p.x())*n.x()+
        static_cast<long double>(p.y())*n.y()+static_cast<long double>(p.z())*n.z());
}
inline bool Finite(const MotionVector<>& p) {
    return std::isfinite(p.x())&&std::isfinite(p.y())&&std::isfinite(p.z());
}

// Build the actual projected convex hull before classifying its dimension.
// A tolerance in the monotone-chain turn test can discard a genuine extreme
// corner when nearly equal coordinates change lexicographic order. Collapse
// an entirely collinear feature separately, using its longest coordinate span.
inline Feature Hull(Feature points,double tolerance) {
    std::sort(points.begin(),points.end(),[](const Point2& a,const Point2& b) {
        return a.x<b.x||(a.x==b.x&&a.y<b.y);
    });
    Feature unique;unique.reserve(std::min<std::size_t>(points.size(),64));
    for(const auto& p:points)
        if(unique.empty()||Length(p-unique.back())>tolerance)unique.push_back(p);
    if(unique.size()<3)return unique;
    auto extrema_x=std::minmax_element(unique.begin(),unique.end(),[](const Point2& a,const Point2& b){return a.x<b.x;});
    auto extrema_y=std::minmax_element(unique.begin(),unique.end(),[](const Point2& a,const Point2& b){return a.y<b.y;});
    const bool use_x=extrema_x.second->x-extrema_x.first->x>=extrema_y.second->y-extrema_y.first->y;
    const auto start=*(use_x?extrema_x.first:extrema_y.first),finish=*(use_x?extrema_x.second:extrema_y.second);
    const double span=Length(finish-start);
    bool collinear=true;
    for(const auto& p:unique)if(std::abs(Side(start,finish,p))>tolerance*span){collinear=false;break;}
    if(collinear)return {start,finish};
    auto append=[&](Feature& chain,const Point2& p) {
        while(chain.size()>1) {
            const auto a=chain[chain.size()-2],b=chain.back();
            if(Side(a,b,p)>0)break;
            chain.pop_back();
        }
        chain.push_back(p);
    };
    Feature lower,upper;lower.reserve(std::min<std::size_t>(unique.size(),64));upper.reserve(std::min<std::size_t>(unique.size(),64));
    for(const auto& p:unique)append(lower,p);
    for(auto i=unique.rbegin();i!=unique.rend();++i)append(upper,*i);
    lower.pop_back();upper.pop_back();lower.insert(lower.end(),upper.begin(),upper.end());
    return lower;
}

inline Point2 ClosestSegment(const Point2& p,const Point2& a,const Point2& b) {
    const auto edge=b-a;
    const double length2=Dot(edge,edge);
    return a+edge*(length2>0?Clamp(Dot(p-a,edge)/length2,0,1):0);
}
inline bool Inside(const Point2& p,const Feature& polygon,double tolerance) {
    for(std::size_t i=0;i<polygon.size();++i)
        if(Side(polygon[i],polygon[(i+1)%polygon.size()],p)<
           -tolerance*Length(polygon[(i+1)%polygon.size()]-polygon[i]))return false;
    return true;
}
inline Point2 Closest(const Point2& p,const Feature& feature) {
    if(feature.size()==1)return feature.front();
    if(feature.size()==2)return ClosestSegment(p,feature[0],feature[1]);
    if(Inside(p,feature,0))return p;
    double distance=std::numeric_limits<double>::infinity();Point2 result=feature.front();
    for(std::size_t i=0;i<feature.size();++i) {
        const auto q=ClosestSegment(p,feature[i],feature[(i+1)%feature.size()]);
        const double d=Dot(q-p,q-p);
        if(d<distance){distance=d;result=q;}
    }
    return result;
}

inline Feature PointIntersection(const Point2& p,const Feature& feature,double tolerance) {
    const auto q=Closest(p,feature);
    if(Length(p-q)>tolerance)return {};
    return {(p+q)*.5};
}

inline Feature SegmentIntersection(const Feature& a,const Feature& b,double tolerance) {
    const auto r=a[1]-a[0],s=b[1]-b[0],q=b[0]-a[0];
    const double lr=Length(r),ls=Length(s);
    const long double denominator=Cross(r,s);
    if(std::abs(denominator)>tolerance*(lr+ls)) {
        const double t=static_cast<double>(Cross(q,s)/denominator);
        const double u=static_cast<double>(Cross(q,r)/denominator);
        if(t< -tolerance/lr||t>1+tolerance/lr||u< -tolerance/ls||u>1+tolerance/ls)return {};
        return {(a[0]+r*Clamp(t,0,1)+b[0]+s*Clamp(u,0,1))*.5};
    }
    if(std::abs(Cross(q,r))>tolerance*lr)return {};
    const auto unit=r*(1/lr);
    const double b0=Dot(b[0]-a[0],unit),b1=Dot(b[1]-a[0],unit);
    double lo=std::max(0.0,std::min(b0,b1)),hi=std::min(lr,std::max(b0,b1));
    if(lo>hi+tolerance)return {};
    if(lo>hi)lo=hi=.5*lo+.5*hi;
    return Hull({a[0]+unit*lo,a[0]+unit*hi},tolerance);
}

inline Feature ClipSegment(const Feature& segment,const Feature& polygon,double tolerance) {
    double lo=0,hi=1;const auto start=segment[0],direction=segment[1]-segment[0];
    const double segment_length=Length(direction);
    for(std::size_t i=0;i<polygon.size();++i) {
        const auto edge=polygon[(i+1)%polygon.size()]-polygon[i];
        const long double origin=Cross(edge,start-polygon[i]),slope=Cross(edge,direction);
        const long double uncertainty=tolerance*Length(edge);
        if(std::abs(slope)<=uncertainty) {
            if(origin< -uncertainty)return {};
        } else {
            const double crossing=static_cast<double>(-origin/slope);
            if(slope>0)lo=std::max(lo,crossing);else hi=std::min(hi,crossing);
        }
    }
    if(lo>hi+tolerance/segment_length||hi< -tolerance/segment_length||lo>1+tolerance/segment_length)return {};
    lo=Clamp(lo,0,1);hi=Clamp(hi,0,1);
    if(lo>hi)lo=hi=.5*lo+.5*hi;
    return Hull({start+direction*lo,start+direction*hi},tolerance);
}

inline Feature ClipPolygons(Feature subject,const Feature& clip,double tolerance) {
    for(std::size_t i=0;i<clip.size()&&!subject.empty();++i) {
        const auto a=clip[i],edge=clip[(i+1)%clip.size()]-a;
        const long double uncertainty=tolerance*Length(edge);
        auto side=[&](const Point2& p){return Cross(edge,p-a);};
        Feature output;output.reserve(std::min<std::size_t>(subject.size()+1,64));auto previous=subject.back();long double dp=side(previous);
        for(const auto& current:subject) {
            const long double dc=side(current);
            if((dc>=-uncertainty)!=(dp>=-uncertainty)) {
                const double t=Clamp(static_cast<double>(dp/(dp-dc)),0,1);
                output.push_back(previous+(current-previous)*t);
            }
            if(dc>=-uncertainty)output.push_back(current);
            previous=current;dp=dc;
        }
        subject=Hull(std::move(output),tolerance);
    }
    return subject;
}

inline Feature Intersect(const Feature& a,const Feature& b,double tolerance) {
    if(a.empty()||b.empty())return {};
    if(a.size()==1)return PointIntersection(a[0],b,tolerance);
    if(b.size()==1)return PointIntersection(b[0],a,tolerance);
    if(a.size()==2&&b.size()==2)return SegmentIntersection(a,b,tolerance);
    if(a.size()==2)return ClipSegment(a,b,tolerance);
    if(b.size()==2)return ClipSegment(b,a,tolerance);
    return ClipPolygons(a,b,tolerance);
}

inline double GeometryScale(const std::vector<MotionVector<>>& vertices) {
    double scale=std::numeric_limits<double>::min();
    for(const auto& p:vertices)scale=std::max({scale,std::abs(p.x()),std::abs(p.y()),std::abs(p.z())});
    return scale;
}

inline bool ValidLocalPrism(const std::vector<MotionVector<>>& vertices) {
    if(vertices.size()<6||vertices.size()%2)return false;
    for(const auto& p:vertices)if(!Finite(p))return false;
    const std::size_t n=vertices.size()/2;
    const double tolerance=64*std::numeric_limits<double>::epsilon()*GeometryScale(vertices);
    const double lo=vertices.front().z(),hi=vertices[n].z();
    if(!(hi>lo))return false;
    long double area=0;const auto origin=vertices.front();
    for(std::size_t i=0;i<n;++i) {
        const auto& p=vertices[i];const auto& top=vertices[i+n];const auto edge=vertices[(i+1)%n]-p;
        if(std::abs(p.z()-lo)>tolerance||std::abs(top.z()-hi)>tolerance||
           std::abs(p.x()-top.x())>tolerance||std::abs(p.y()-top.y())>tolerance)return false;
        const double length=std::hypot(edge.x(),edge.y());if(!(length>0))return false;
        for(std::size_t j=0;j<n;++j) {
            const auto q=vertices[j]-p;
            if(static_cast<long double>(edge.x())*q.y()-static_cast<long double>(edge.y())*q.x()< -tolerance*length)return false;
        }
        const auto a=p-origin,b=vertices[(i+1)%n]-origin;
        area+=static_cast<long double>(a.x())*b.y()-static_cast<long double>(a.y())*b.x();
    }
    return area>0;
}

inline bool CanonicalFrame(const MotionCoordsys<>& input,MotionCoordsys<>& output) {
    if(!Finite(input.pos))return false;
    const double components[]{input.rot.e0(),input.rot.e1(),input.rot.e2(),input.rot.e3()};
    double scale=0;
    for(double component:components) {
        if(!std::isfinite(component))return false;
        scale=std::max(scale,std::abs(component));
    }
    if(!(scale>0))return false;
    // A finite nonzero quaternion represents a rotation up to scale. Normalize
    // a local copy, rather than rejecting accumulated unit-quaternion roundoff
    // or changing the caller's body state. Scaling first avoids norm overflow
    // and underflow for large and small equivalent representations.
    const Quaternion scaled(components[0]/scale,components[1]/scale,components[2]/scale,components[3]/scale);
    const double length=std::sqrt(scaled.Length2());
    output=MotionCoordsys<>(input.pos,Quaternion(scaled.e0()/length,scaled.e1()/length,scaled.e2()/length,scaled.e3()/length));
    return true;
}

struct Axis {
    MotionVector<> normal;
    double supportA,supportB,gap;
};

inline ConvexPrismContact GeneralContact(const std::vector<MotionVector<>>& a,const MotionCoordsys<>& input_a,
    const std::vector<MotionVector<>>& original_b,const MotionCoordsys<>& input_b,const MotionVector<>& reference_world,
    bool parallel,bool use_subset_pruning=true) {
    ConvexPrismContact result;MotionCoordsys<> fa,fb;
    if(!CanonicalFrame(input_a,fa)||!CanonicalFrame(input_b,fb))return result;
    result.supported=true;
    const auto rotation=fa.rot.GetConjugate()*fb.rot;
    const auto translation=fa.rot.RotateBack(fb.pos-fa.pos);
    std::vector<MotionVector<>> b;b.reserve(original_b.size());
    for(const auto& p:original_b)b.push_back(translation+rotation.Rotate(p));
    const double scale=std::max(GeometryScale(a),GeometryScale(b));
    const double tolerance=64*std::numeric_limits<double>::epsilon()*scale;
    const auto reference=fa.TransformParentToLocal(reference_world);
    std::vector<Axis> axes;
    // Reserve only storage; preserve axis construction, projection and tie order.
    // Cap the speculative cross-axis capacity for large/pruned polygons.
    const std::size_t reserve_a=std::min<std::size_t>(a.size()/2+1,128);
    const std::size_t reserve_b=std::min<std::size_t>(original_b.size()/2+1,128);
    axes.reserve(std::min<std::size_t>(128,reserve_a+reserve_b+(parallel?0:reserve_a*reserve_b)));
    double running_best=-std::numeric_limits<double>::infinity();
    bool best_is_side=false,finite_gaps=true,proof_checked=false,proof_eligible=false,cross_axes=false;
    auto axis=[&](MotionVector<> n) {
        const double length=Length(n);
        if(length<=64*std::numeric_limits<double>::epsilon())return;
        n/=length;
        // A two-vertex projection interval is contained in the full one, so
        // its bidirectional gap is an upper bound for this complete axis gap.
        // Strictly worse than an existing full axis minus the unchanged tie
        // tolerance means this axis can neither win nor become a fallback.
        // Gate on a side winner: cap contacts rarely benefit from this test.
        if(use_subset_pruning&&cross_axes&&best_is_side&&finite_gaps&&std::abs(n.z())>.5) {
            if(!proof_checked) {
                proof_checked=true;
                proof_eligible=a.size()>=6&&a.size()%2==0&&b.size()>=6&&b.size()%2==0&&
                    std::isfinite(scale)&&scale<std::numeric_limits<double>::max()/16;
                if(proof_eligible) {
                    for(const auto& p:a)if(!Finite(p)){proof_eligible=false;break;}
                    for(const auto& p:b)if(!Finite(p)){proof_eligible=false;break;}
                }
            }
            if(proof_eligible&&Finite(n)&&std::abs(n.x())<=2&&std::abs(n.y())<=2&&std::abs(n.z())<=2&&
               std::isfinite(running_best)) {
                double amin=1e300,amax=-1e300,bmin=1e300,bmax=-1e300;
                for(std::size_t i:{std::size_t(0),a.size()/2}) {
                    const double s=Projection(a[i],n);amin=std::min(amin,s);amax=std::max(amax,s);
                }
                for(std::size_t i:{std::size_t(0),b.size()/2}) {
                    const double s=Projection(b[i],n);bmin=std::min(bmin,s);bmax=std::max(bmax,s);
                }
                const double upper=std::max(bmin-amax,amin-bmax),threshold=running_best-8*tolerance;
                if(std::isfinite(upper)&&std::isfinite(threshold)&&upper<threshold)return;
            }
        }
        double amin=1e300,amax=-1e300,bmin=1e300,bmax=-1e300;
        for(const auto& p:a){const double s=Projection(p,n);amin=std::min(amin,s);amax=std::max(amax,s);}
        for(const auto& p:b){const double s=Projection(p,n);bmin=std::min(bmin,s);bmax=std::max(bmax,s);}
        if(bmin-amax>=amin-bmax)axes.push_back({n,amax,bmin,bmin-amax});
        else axes.push_back({-n,-amin,-bmax,amin-bmax});
        if(!std::isfinite(axes.back().gap))finite_gaps=false;
        else if(axes.back().gap>running_best) {
            running_best=axes.back().gap;best_is_side=std::abs(axes.back().normal.z())<=.5;
        }
    };
    std::vector<MotionVector<>> ea,eb;ea.reserve(a.size()/2+1);eb.reserve(original_b.size()/2+1);
    for(std::size_t i=0;i<a.size()/2;++i) {
        auto edge=a[(i+1)%(a.size()/2)]-a[i];edge/=Length(edge);ea.push_back(edge);
        axis(Vcross(edge,MotionVector<>(0,0,1)));
    }
    for(std::size_t i=0;i<original_b.size()/2;++i) {
        auto edge=original_b[(i+1)%(original_b.size()/2)]-original_b[i];edge/=Length(edge);edge=rotation.Rotate(edge);
        eb.push_back(edge);axis(Vcross(edge,rotation.Rotate(MotionVector<>(0,0,1))));
    }
    ea.push_back(MotionVector<>(0,0,1));eb.push_back(rotation.Rotate(MotionVector<>(0,0,1)));
    axis(ea.back());axis(eb.back());
    cross_axes=true;
    if(!parallel)for(const auto& u:ea)for(const auto& v:eb)axis(Vcross(u,v));
    if(axes.empty())return result;
    const auto winning=std::max_element(axes.begin(),axes.end(),[](const Axis& x,const Axis& y){return x.gap<y.gap;});
    const double best=winning->gap;result.separated=best>0;
    // An exactly tied minimum may have several legitimate normal-cone axes.
    // Try only arithmetic ties if one feature intersection is ill-conditioned.
    std::vector<const Axis*> candidates{&*winning};
    if(!result.separated)for(const auto& candidate:axes)
        if(&candidate!=&*winning&&candidate.gap>=best-8*tolerance)candidates.push_back(&candidate);
    for(const auto* candidate:candidates) {
        const auto n=candidate->normal;
        MotionVector<> helper;
        if(std::abs(n.x())<=std::abs(n.y())&&std::abs(n.x())<=std::abs(n.z()))helper=MotionVector<>(1,0,0);
        else if(std::abs(n.y())<=std::abs(n.z()))helper=MotionVector<>(0,1,0);
        else helper=MotionVector<>(0,0,1);
        auto u=Vcross(n,helper);u/=Length(u);const auto v=Vcross(n,u);
        auto support=[&](const std::vector<MotionVector<>>& vertices,double height) {
            Feature points;
            for(const auto& p:vertices)if(std::abs(Projection(p,n)-height)<=tolerance)
                points.push_back({Projection(p,u),Projection(p,v)});
            return Hull(std::move(points),tolerance);
        };
        const auto feature_a=support(a,candidate->supportA),feature_b=support(b,candidate->supportB);
        if(feature_a.empty()||feature_b.empty())continue;
        const Point2 hint{Projection(reference,u),Projection(reference,v)};
        Point2 qa,qb;
        if(result.separated){qa=Closest(hint,feature_a);qb=Closest(hint,feature_b);}
        else {
            const auto common=Intersect(feature_a,feature_b,8*tolerance);
            if(common.empty())continue;
            qa=qb=Closest(hint,common);
        }
        const auto pa=candidate->supportA*n+qa.x*u+qa.y*v;
        const auto pb=candidate->supportB*n+qb.x*u+qb.y*v;
        auto contained=[&](const std::vector<MotionVector<>>& original,const MotionVector<>& local) {
            const double tol=32*tolerance;const std::size_t count=original.size()/2;
            if(local.z()<original[0].z()-tol||local.z()>original[count].z()+tol)return false;
            for(std::size_t i=0;i<count;++i) {
                const auto e=original[(i+1)%count]-original[i],q=local-original[i];
                if(static_cast<long double>(e.x())*q.y()-static_cast<long double>(e.y())*q.x()<
                   -tol*std::hypot(e.x(),e.y()))return false;
            }
            return true;
        };
        if(!contained(a,pa)||!contained(original_b,rotation.RotateBack(pb-translation)))continue;
        result.normal=fa.rot.Rotate(n);
        result.pointA=fa.TransformLocalToParent(pa);result.pointB=fa.TransformLocalToParent(pb);
        result.distance=Vdot(result.pointB-result.pointA,result.normal);
        result.valid=true;return result;
    }
    return result;
}

// Internal entry for immutable local cells whose ValidLocalPrism result has
// already been checked. Keep the original frame-normalization chain exactly:
// normalization is not bitwise idempotent, even for nominal unit quaternions.
// Finite trial frames and reference points are still checked on every query.
inline ConvexPrismContact ContactWithValidatedLocalPrisms(
    const std::vector<MotionVector<>>& verticesA,const MotionCoordsys<>& frameA,
    const std::vector<MotionVector<>>& verticesB,const MotionCoordsys<>& frameB,
    const MotionVector<>& reference_world) {
    ConvexPrismContact result;MotionCoordsys<> normalizedA,normalizedB;
    if(!CanonicalFrame(frameA,normalizedA)||!CanonicalFrame(frameB,normalizedB)||!Finite(reference_world))return result;
    const bool parallel=Length(Vcross(normalizedA.rot.Rotate(MotionVector<>(0,0,1)),normalizedB.rot.Rotate(MotionVector<>(0,0,1))))<=
        64*std::numeric_limits<double>::epsilon();
    if(parallel) {
        result=ReconstructParallelPrismContact(verticesA,normalizedA,verticesB,normalizedB,reference_world,0);
        if(result.valid&&!result.separated)return result;
    }
    return GeneralContact(verticesA,normalizedA,verticesB,normalizedB,reference_world,parallel);
}

}  // namespace convex_prism_detail

/// Exact SAT and finite support witnesses for original double convex Z-prism
/// vertices in arbitrary rigid frames. Lower cap is CCW and the upper cap uses
/// the matching vertex order. No force law, penetration tolerance or body state
/// is changed. Frame quaternion copies are normalized as rotation
/// representations; input body states are never modified. A separated pair
/// also returns finite individual support points;
/// their tangential coordinates need not agree because no contact exists.
inline ConvexPrismContact ReconstructConvexPrismContact(
    const std::vector<MotionVector<>>& verticesA,const MotionCoordsys<>& frameA,
    const std::vector<MotionVector<>>& verticesB,const MotionCoordsys<>& frameB,
    const MotionVector<>& reference_world) {
    if(!convex_prism_detail::ValidLocalPrism(verticesA)||!convex_prism_detail::ValidLocalPrism(verticesB))
        return ConvexPrismContact{};
    return convex_prism_detail::ContactWithValidatedLocalPrisms(verticesA,frameA,verticesB,frameB,reference_world);
}

}  // namespace collision
}  // namespace motion
#endif
