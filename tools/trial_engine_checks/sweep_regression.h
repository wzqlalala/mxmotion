#pragma once

#include "MxMotionGeometry.h"
#include "MxSweepDisplay.h"
#include <BRepPrimAPI_MakeBox.hxx>
#include <array>
#include <limits>
#include <map>
#include <set>
#include <vector>

// 与 geometry.cpp 共用结果汇总，失败时保留最小夹具的掩码或异常类型。
void test(QString, bool, QString);

inline void checkSweepRegression() {
    using namespace MxMotionCore;
    using Block = std::array<int, 6>;
    using Index = std::uint32_t;
    QString error;

    // 直接从四边形的有向边重建邻接关系。没有分叉的顶点必须只有一个邻接环。
    auto topology = [](const SweepResult& s, size_t& edges, size_t& corners) {
        edges = corners = 0;
        std::map<std::pair<Index, Index>, int> halves;
        std::vector<std::map<Index, Index>> next(s.vertices.size());
        for(const auto& q : s.quads) {
            if(std::set<Index>(q.begin(), q.end()).size() != 4) return false;
            for(int i = 0; i < 4; ++i) {
                const auto v = q[i], a = q[(i+3)%4], b = q[(i+1)%4];
                if(v >= next.size()) return false;
                ++halves[{v, b}];
                next[v][a] = b;
            }
        }
        std::set<Index> branched;
        using Pair=std::pair<Index,Index>;
        std::set<Pair> expected, rendered, reported;
        for(const auto& entry : halves) {
            const auto a = entry.first.first, b = entry.first.second;
            const auto reverse = halves.find({b, a});
            if(reverse == halves.end() || reverse->second != entry.second) return false;
            if(a < b && entry.second > 1) {
                ++edges;expected.emplace(a,b);
                branched.insert(a);
                branched.insert(b);
            }
        }
        for(Index i = 0; i < next.size(); ++i) {
            if(branched.count(i)) continue;
            auto& links = next[i];
            if(links.empty()) return false;
            const auto first = links.begin()->first;
            auto current = first;
            do {
                auto it = links.find(current);
                if(it == links.end()) return false;
                current = it->second;
                links.erase(it);
            } while(current != first);
            if(!links.empty()) {++corners;expected.emplace(i,i);}
        }
        for(const auto& c:s.contacts) {
            if(c.vertex>=s.vertices.size() || c.axis>2 || c.axis< -1)return false;
            auto pos=s.vertices[c.vertex];
            if(c.axis>=0)pos[c.axis]+=s.cellMm;
            auto it=std::find(s.vertices.begin(),s.vertices.end(),pos);
            if(it==s.vertices.end())return false;
            auto other=Index(it-s.vertices.begin());
            if(!reported.insert(std::minmax(c.vertex,other)).second)return false;
        }
        if(reported!=expected)return false;
        // 每条非共面棱恰出现一次。颠倒面顺序不应改变棱线集合。
        bool ok=true;
        auto gather=[&](const SweepResult& shape) {
            std::set<Pair> lines;
            forEachSweepEdge(shape,[&](Index a,Index b,int count) {
                const Pair pair=std::minmax(a,b);
                if(!lines.insert(pair).second || count!=2*halves[pair])ok=false;
                if(count>2)rendered.insert(pair);
            });
            return lines;
        };
        auto reversed=s;
        std::reverse(reversed.quads.begin(),reversed.quads.end());
        const auto first=gather(s);
        const auto again=gather(reversed);
        for(const auto& p:reported)if(p.first==p.second)rendered.insert(p);
        return ok && !first.empty() && first==again && rendered==expected;
    };

    // 0x81 为两个对角实格，0x7e 为两个对角空格，二者都只有一个多环顶点。
    // 其余构型包括共面拼接、四面共棱和正常的六邻点顶点。
    int mask = 1;
    for(; mask < 256; ++mask) {
        SweepResult s;
        s.cellMm = .5;
        size_t faces = 0;
        for(int i = 0; i < 8; ++i) {
            if(!(mask & (1 << i))) continue;
            const int x = (i & 1)-1, y = ((i>>1) & 1)-1, z = (i>>2)-1;
            s.blocks.push_back({x, x+1, y, y+1, z, z+1});
            faces += 3;
            for(int d : {1, 2, 4}) if(!(mask & (1 << (i^d)))) ++faces;
        }
        size_t edges = 0, corners = 0;
        if(!restoreMotionSweep(s, false, error) || s.voxels != s.blocks.size() ||
           s.volumeMm3 != s.blocks.size()*.125 || s.quads.size() != faces ||
           !topology(s, edges, corners) || edges != s.edgeContacts || corners != s.cornerContacts ||
           ((mask == 0x81 || mask == 0x7e) && (edges != 0 || corners != 1))) break;
    }
    test("包络 255 种顶点邻域的体积、外表面和接触计数", mask == 256,
         mask == 256 ? QString() : QString("首个失败掩码 %1，%2").arg(mask).arg(error));

    // 两个静止小盒分别落在单格内部。当前弦高补偿使每格扩成 3×3×3。
    // 分别在两轴和三轴错开三格，触发实际生成路径中的棱接触与角接触。
    MotionOcc::RigidResult result;
    result.termination = MotionOcc::ResultTermination::EndTime;
    result.runId = "sweep-regression";
    for(int i : {0, 1}) {
        MotionOcc::RigidFrame frame;
        frame.seconds = i;
        for(int id : {1, 2}) {
            MotionOcc::BodyState body{};
            body.bodyId = id;
            body.rotation = {1., 0., 0., 0.};
            frame.bodies.push_back(body);
        }
        result.frames.push_back(frame);
    }
    auto box = [](double x, double y, double z) {
        return BRepPrimAPI_MakeBox(gp_Pnt(x+.2,y+.2,z+.2), gp_Pnt(x+.8,y+.8,z+.8)).Shape();
    };
    for(bool corner : {false, true}) {
        const std::vector<SweepSource> parts{{1, box(0,0,0), "A"}, {2, box(3,3,corner ? 3 : 0), "B"}};
        SweepOptions options;
        options.cellMm = 1.;
        SweepResult raw, sealed;
        size_t edges = 0, corners = 0;
        bool ok = buildMotionSweep(parts, result, options, raw, error) &&
                  raw.voxels == 54 && raw.volumeMm3 == 54. && topology(raw, edges, corners) &&
                  edges == (corner ? 0u : 3u) && corners == (corner ? 1u : 0u) &&
                  raw.edgeContacts == edges && raw.cornerContacts == corners;
        options.closeContacts = true;
        ok = ok && buildMotionSweep(parts, result, options, sealed, error) &&
             topology(sealed, edges, corners) && !edges && !corners &&
             !sealed.edgeContacts && !sealed.cornerContacts && sealed.filledCells > 0 &&
             sealed.voxels == raw.voxels + sealed.filledCells && sealed.volumeMm3 == sealed.voxels;
        test(corner ? "包络点接触封合" : "包络棱接触封合", ok, error + raw.notes + sealed.notes);
    }

    const Block unit{0,1,0,1,0,1};
    for(bool solid : {false, true}) {
        auto reject = [&](QString reason, std::vector<Block> blocks, double h, GeometryProgress cb = {}) {
            SweepResult s;
            s.cellMm = 1.;
            s.blocks = {unit};
            // 前一次恢复成功后复用对象，异常返回不能让调用方拿到旧体积或半成品。
            bool ok = restoreMotionSweep(s, solid, error) && s.volumeMm3 == 1. &&
                      s.shape.IsNull() != solid;
            s.cellMm = h;
            s.blocks = blocks;
            ok = ok && !restoreMotionSweep(s, solid, error, cb) && !error.isEmpty() &&
                 s.shape.IsNull() && s.vertices.empty() && s.quads.empty() &&
                 s.volumeMm3 == 0. && !s.boxes && !s.voxels && !s.edgeContacts && !s.cornerContacts && s.contacts.empty();
            test(QString("包络恢复拒绝%1（%2）").arg(reason).arg(solid ? "实体" : "预览"), ok, error);
        };
        reject("完全重复块", {unit, unit}, 1.);
        reject("局部重叠块", {{-1,1,0,1,0,1}, {0,2,0,1,0,1}}, 1.);
        reject("零宽块", {{0,0,0,1,0,1}}, 1.);
        reject("空块表", {}, 1.);
        reject("越界格点", {{-100001002,-100001001,0,1,0,1}}, 1.);
        reject("非数尺寸", {unit}, std::numeric_limits<double>::quiet_NaN());
        reject("超限体素数", {{0,100000000,0,2,0,1}}, 1.);
        reject("用户取消", {unit}, 1., [](int) { return false; });
    }
}
