#pragma once
#include "MxMotionGeometry.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace MxMotionCore {
// 每个格点最多发出三条正向单位棱。按低端点与轴合并邻面，先统计再输出，
// 既去掉同平面内的小格边，也让四面共棱与四边形遍历次序无关。
template<class Visit> void forEachSweepEdge(const SweepResult& sweep,Visit visit) {
    struct Incidence {unsigned char count=0,mask=0;uint32_t end=0;};
    std::vector<std::array<Incidence,3>> edges(sweep.vertices.size());
    for(const auto& q:sweep.quads) {
        const auto& a=sweep.vertices[q[0]];const auto& b=sweep.vertices[q[2]];
        const int normal=a[0]==b[0]?0:a[1]==b[1]?1:2;
        for(int k=0;k<4;++k) {
            auto i=q[k],j=q[(k+1)%4];
            const auto& p=sweep.vertices[i];const auto& t=sweep.vertices[j];
            const int axis=p[0]!=t[0]?0:p[1]!=t[1]?1:2;
            if(p[axis]>t[axis])std::swap(i,j);
            auto& edge=edges[i][axis];
            ++edge.count;
            edge.mask|=static_cast<unsigned char>(1<<normal);
            edge.end=j;
        }
    }
    for(uint32_t i=0;i<edges.size();++i)for(const auto& edge:edges[i]) {
        if(!edge.count)continue;
        const bool coplanar=(edge.mask&(edge.mask-1))==0;
        if(edge.count!=2 || !coplanar)visit(i,edge.end,edge.count);
    }
}

// 显示副本只读外边界。求交、体积、装配和导出始终用原始 SweepResult。
struct SweepDisplay {
    using V=MotionOcc::Vector3d;
    std::vector<V> points,normals;
    static constexpr double maxShiftCells=.35;

    explicit SweepDisplay(const SweepResult& sweep):points(sweep.vertices) {
        if(points.empty() || sweep.quads.empty() || !(sweep.cellMm>0.))return;
        struct Ring {
            // 网格顶点只有六个可能的邻点。交叉棱、角接触处不移动顶点。
            uint32_t links[6]{};
            unsigned char used[6]{};
            unsigned char count=0;
            bool fixed=false;
        };
        std::vector<Ring> rings(points.size());
        for(const auto& q:sweep.quads)for(int k=0;k<4;++k) {
            auto i=q[k];
            auto& ring=rings[i];
            for(auto j:{q[(k+1)%4],q[(k+3)%4]}) {
                int n=0;
                while(n<ring.count && ring.links[n]!=j)++n;
                if(n==6){ring.fixed=true;continue;}
                if(n==ring.count)ring.links[ring.count++]=j;
                ++ring.used[n];
            }
        }
        for(auto& r:rings) {
            if(r.count<3 || r.count==6)r.fixed=true;
            for(int n=0;n<r.count;++n)if(r.used[n]!=2)r.fixed=true;
        }
        std::vector<V> next(points.size());
        const double radius=maxShiftCells*sweep.cellMm;
        // 约束半径小于单位格三角形最窄方向宽度的一半，投影不会翻面。
        for(int pass=0;pass<6;++pass) {
            for(size_t i=0;i<points.size();++i) {
                const auto& ring=rings[i];
                const auto& base=sweep.vertices[i];
                if(ring.fixed){next[i]=base;continue;}
                V dr{};double squared=0.;
                for(int k=0;k<3;++k) {
                    double sum=0.;
                    for(int n=0;n<ring.count;++n)sum+=points[ring.links[n]][k]-base[k];
                    dr[k]=.35*(points[i][k]-base[k])+.65*sum/ring.count;
                    squared+=dr[k]*dr[k];
                }
                double scale=squared>radius*radius?radius/std::sqrt(squared):1.;
                for(int k=0;k<3;++k)next[i][k]=base[k]+dr[k]*scale;
            }
            next.swap(points);
        }
        normals.resize(points.size());
        for(const auto& q:sweep.quads) {
            const auto& a=points[q[0]];const auto& b=points[q[1]];
            const auto& c=points[q[2]];const auto& d=points[q[3]];
            for(int k=0;k<3;++k) {
                const int u=(k+1)%3,v=(k+2)%3;
                const double n=(c[u]-a[u])*(d[v]-b[v])-(c[v]-a[v])*(d[u]-b[u]);
                for(const auto j:q)normals[j][k]+=n;
            }
        }
        // 法向单独平均，避免轴向色带。法向变化不影响包络轮廓。
        for(int pass=0;pass<3;++pass) {
            for(size_t j=0;j<points.size();++j) {
                const auto& r=rings[j];
                auto& n=next[j];n=normals[j];
                if(!r.fixed)for(int i=0;i<r.count;++i)
                    for(int k=0;k<3;++k)n[k]+=normals[r.links[i]][k]/r.count;
                double len=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
                if(len>1.e-15)for(double& c:n)c/=len;
                else n=V{0.,0.,1.};
            }
            normals.swap(next);
        }
    }
};
}
