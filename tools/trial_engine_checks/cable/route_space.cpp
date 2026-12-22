// 独立检查，C++17，包含路径指向 Motion 的 Engine 目录。
#ifdef NDEBUG
#undef NDEBUG
#endif
#define min(a,b) unexpected_min_macro
#define max(a,b) unexpected_max_macro
#include "NativeCableRouteSpace.h"
#if !defined(min) || !defined(max)
#error NativeCableRouteSpace must restore caller macros
#endif
#undef min
#undef max
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

using namespace MotionOcc::CableRoute;

static void box(Space& s, int id, Vec a, Vec b) {
    std::vector<double> p;
    for (int i=0; i<8; ++i)
        for (int k=0; k<3; ++k) p.push_back((i & (1<<k)) ? b[k] : a[k]);
    assert(s.add(id,p,{0,1,3,0,3,2,4,5,7,4,7,6,0,1,5,0,5,4,2,3,7,2,7,6,
                       0,2,6,0,6,4,1,3,7,1,7,5}));
}

// 方形通孔沿 z 方向贯穿，端面与侧面分别生成，刻意重复缝上的顶点。
static void ring(Space& s) {
    const Vec corners[] = {{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}};
    const auto point = [&](int i, int r, int z) {
        return Vec{r*corners[i%4][0],r*corners[i%4][1],double(z)};
    };
    const auto quad = [&](Vec a,Vec b,Vec c,Vec d) {
        std::vector<double> xyz;
        for (const auto& v : {a,b,c,d}) xyz.insert(xyz.end(),v.begin(),v.end());
        assert(s.add(8,xyz,{0,1,2,0,2,3}));
    };
    for (int i=0; i<4; ++i) {
        for (int r : {1,3}) quad(point(i,r,-1),point(i+1,r,-1),point(i+1,r,1),point(i,r,1));
        for (int z : {-1,1}) quad(point(i,1,z),point(i+1,1,z),point(i+1,3,z),point(i,3,z));
    }
}

static void compare() {
    using namespace MotionOcc::CableMeshClearance::detail;
    std::mt19937 rng(1618);
    std::uniform_real_distribution<double> range(-40.,40.);
    const auto point = [&]() -> Vec { return {range(rng),range(rng),range(rng)}; };
    Space s;
    std::vector<Face> faces;
    for (int i=0; i<100; ++i) {
        Face f{};
        f.v[0] = point();
        for (int j : {1,2}) f.v[j] = plus(f.v[0],mul(point(),.1));
        f.n = cross(sub(f.v[1],f.v[0]),sub(f.v[2],f.v[0]));
        f.nn = dot(f.n,f.n);
        faces.push_back(f);
        std::vector<double> xyz;
        for (const auto& v : f.v) xyz.insert(xyz.end(),v.begin(),v.end());
        assert(s.add(i,xyz,{0,1,2}));
    }
    assert(s.build());
    for (int i=0; i<3000; ++i) {
        Vec a = point(), b = i%3 ? point() : a;
        double dist = MotionOcc::CableClearance::infinity;
        for (const auto& f : faces)
            dist = std::min(dist,closest({a,b,{},{},0.,0.},f).gapMm);
        auto hit = s.nearest(a,b);
        assert(std::abs(hit.distance-dist)<1.e-10);
        assert(s.blocked(a,b,dist+1.e-8));
        if (dist>1.e-8) assert(!s.blocked(a,b,dist-1.e-8));
    }
}

static void benchmark() {
    using Clock = std::chrono::steady_clock;
    Space s;
    const auto begin = Clock::now();
    for (int i=0; i<1600; ++i) {
        double x = 10.*(i%40), y = 10.*(i/40);
        box(s,i,{x,y,0},{x+5,y+5,5});
    }
    assert(s.build());
    std::mt19937 rng(123);
    std::uniform_real_distribution<double> range(0.,400.);
    std::vector<Vec> query;
    for (int i=0; i<200000; ++i) query.push_back({range(rng),range(rng),range(rng)/40.});
    const auto start = Clock::now();
    int blocked = 0;
    for (const auto& a : query) blocked += s.blocked(a,{a[0]+1,a[1]+1,a[2]+1},1.);
    const auto mid = Clock::now();
    double sum = 0.;
    for (const auto& a : query) sum += s.nearest(a,{a[0]+1,a[1]+1,a[2]+1}).distance;
    const auto end = Clock::now();
    using Ms = std::chrono::duration<double,std::milli>;
    std::printf("19200 faces, setup %.1f ms, 200000 blocked %.1f ms (%d), nearest %.1f ms (%.3f)\n",
                Ms(start-begin).count(),Ms(mid-start).count(),blocked,Ms(end-mid).count(),sum);
}

int main() {
    Vec p{}, a{-2,0,0}, b{2,0,0};
    Space s;
    assert(!s.ready() && s.blocked(a,b,0.) && s.inside(p));
    assert(s.build() && s.empty() && !s.blocked(a,b,0.) && !s.inside(p));
    assert(std::isinf(s.nearest(a,b).distance) && s.nearest(a,b).part == -1);
    assert(!s.add(1,{0,0,0},{0,0,0}) && !s.build() && !s.empty());
    Space solid;
    box(solid,42,{-1,-1,-1},{1,1,1});
    assert(solid.build() && solid.inside(p) && !solid.inside(a));
    assert(solid.blocked(a,b,0.) && solid.nearest(a,b).distance == 0.);
    assert(!solid.blocked(a,a,.999) && solid.blocked(a,a,1.));
    const auto hit = solid.nearest(a,a);
    assert(hit.distance == 1. && hit.part == 42 && hit.onPart[0] == -1. && hit.onRoute == a);
    Space missingFace;
    assert(missingFace.add(1,{-1,-1,-1,1,-1,-1,-1,1,-1,1,1,-1,-1,-1,1,1,-1,1,-1,1,1,1,1,1},
                          {0,1,3,0,3,2,0,1,5,0,5,4,2,3,7,2,7,6,0,2,6,0,6,4,1,3,7,1,7,5}));
    assert(missingFace.build() && !missingFace.inside(p) && missingFace.blocked(a,b,0.));
    Space hollow;
    box(hollow,0,{-1,-1,-1},{1,1,1});
    box(hollow,0,{-.99999,-.99999,-.99999},{.99999,.99999,.99999});
    box(hollow,1,{-.2,-.2,-.2},{.2,.2,.2});
    assert(hollow.build() && hollow.inside(p) && !hollow.inside({.8,0,0}));
    assert(hollow.inside({.999995,0,0}));
    Space open;
    assert(open.add(4,{0,0,0,1,1,0,1,0,1},{0,1,2,1,1,1,0,1,1}));
    assert(open.build() && !open.inside({.7,.3,.3}) && open.blocked(p,p,0.));
    for (const auto& ids : std::vector<std::vector<int>>{{},{0,1,0},{0,-1,0},{0,0}}) {
        Space bad;
        assert(!bad.add(0,{0,0,0},ids) && !bad.build() && bad.blocked(p,p,0.));
    }
    Space bad;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    assert(!bad.add(0,{0,nan,0},{0,0,0}));
    assert(solid.blocked(a,b,nan) && solid.blocked({nan,0,0},p,0.));
    Space large;
    assert(large.add(0,{-1e6,-1e6,0,1e6,-1e6,0,0,1e6,0},{0,1,2}));
    assert(large.build() && large.blocked({.1,.7,8.},{.9,.3,-1.},0.));
    assert(large.blocked({0,0,1.},{0,0,0.},0.));
    Space degenerate;
    assert(degenerate.add(0,{-1,0,0,1,0,0,1,0,0},{0,1,2}));
    assert(degenerate.build() && degenerate.blocked({0,-1,0},{0,1,0},0.));
    assert(!degenerate.inside(p));
    Space tunnel;
    ring(tunnel);
    assert(tunnel.build() && !tunnel.inside(p) && tunnel.inside(b));
    assert(!tunnel.blocked({0,0,-2},{0,0,2},.999999));
    assert(tunnel.blocked({0,0,-2},{0,0,2},1.));
    compare();
    benchmark();
    puts("ok");
}
