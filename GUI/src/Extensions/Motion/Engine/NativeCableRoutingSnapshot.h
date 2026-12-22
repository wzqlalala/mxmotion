#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCablePartSnapshot.h"
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace MotionOcc {
namespace CableRoutingDetail {

// 每个安装实例单独焊点，保留原三角形方向。坐标以毫米计，索引从零开始。
class Surface
{
    CablePartSnapshot& part;
    std::size_t& remaining;
    std::map<std::array<long long,3>,int> vertices;

    void consume(std::size_t bytes)
    {
        if (remaining < bytes)
            throw QStringLiteral("障碍物表面超过 96 MiB，请减少所选零件。");
        remaining -= bytes;
    }

public:
    Surface(CablePartSnapshot& snapshot, std::size_t& bytes) : part(snapshot), remaining(bytes) {}

    int point(double x, double y, double z)
    {
        const auto key = [](double v) {
            if (!std::isfinite(v) || std::abs(v) > 9.e12)
                throw QStringLiteral("表面坐标无效。");
            return std::llround(v * 1.e6);
        };
        const auto result = vertices.emplace(std::array<long long,3>{key(x),key(y),key(z)},
                                             static_cast<int>(part.nodes.size()/3));
        if (result.second) {
            consume(3*sizeof(double));
            part.nodes.insert(part.nodes.end(), {x,y,z});
        }
        return result.first->second;
    }

    void triangle(int i, int j, int k)
    {
        if (i == j || i == k || j == k) return;
        const auto* a = part.nodes.data() + 3*i;
        const auto* b = part.nodes.data() + 3*j;
        const auto* c = part.nodes.data() + 3*k;
        const double x = (b[1]-a[1])*(c[2]-a[2]) - (b[2]-a[2])*(c[1]-a[1]);
        const double y = (b[2]-a[2])*(c[0]-a[0]) - (b[0]-a[0])*(c[2]-a[2]);
        const double z = (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0]);
        if (x*x + y*y + z*z < 1.e-24) return;
        consume(3*sizeof(int));
        part.triangles.insert(part.triangles.end(), {i,j,k});
    }
};

// 先核对完整选择，再逐件离散。目录查询不读取三角面，错误时不返回局部结果。
template<class List, class Read>
std::vector<CablePartSnapshot> collect(const NativeMotionDocument& doc,
                                       const std::vector<int>& requested, QString& error,
                                       List list, Read read)
{
    error.clear();
    QString context;
    try {
        std::set<int> wanted(requested.begin(), requested.end());
        std::vector<CablePartSnapshot> result;
        std::map<int,std::size_t> index;
        list([&](int id, const QString& name) {
            if (!requested.empty() && !wanted.erase(id)) return;
            if (!index.emplace(id, result.size()).second) return;
            CablePartSnapshot part;
            part.partId = id;
            part.name = name.trimmed();
            if (part.name.isEmpty()) part.name = QStringLiteral("零件 %1").arg(id);
            result.push_back(std::move(part));
        });
        if (!wanted.empty())
            throw QStringLiteral("找不到零件 %1 的装配几何，请重新选择。").arg(*wanted.begin());

        // 一次遍历建立名称表，避免在大型装配中逐体重复扫描。
        QMap<int,QString> labels;
        for (const auto& value : doc.collection("bodies")) {
            const auto body = value.toObject();
            const int id = body.value("id").toInt(-1);
            if (id < 0) continue;
            auto label = body.value("name").toString().trimmed();
            if (label.isEmpty()) label = QStringLiteral("运动体 %1").arg(id);
            labels.insert(id,label);
        }
        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it) {
            if (!labels.contains(it.key())) continue;
            for (int id : it.value()) {
                const auto pos = index.find(id);
                if (pos == index.end()) continue;
                auto& part = result[pos->second];
                part.bodyId = it.key();
                part.bodyName = labels.value(it.key());
            }
        }
        if (requested.empty()) return result;
        std::size_t remaining = 96u*1024u*1024u;
        for (auto& part : result) {
            context = QStringLiteral("%1（编号 %2）：").arg(part.name).arg(part.partId);
            Surface surface(part, remaining);
            read(part.partId, surface);
            if (part.triangles.empty())
                throw QStringLiteral("没有可用于避障的三角面。");
        }
        return result;
    } catch (const QString& message) {
        error = context + message;
    } catch (...) {
        error = context + QStringLiteral("读取装配表面失败，请检查零件几何和可用内存。");
    }
    return {};
}

} // namespace CableRoutingDetail
} // namespace MotionOcc
