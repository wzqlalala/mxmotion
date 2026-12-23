#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QVector>
#include <stdexcept>

namespace MotionOcc {

// 依赖以六分量为单位。同一标架内读一个分量只依赖这一列，换轴或取模时需要三列。
// 这里只记录求值顺序。读取别的力元不会把它的载荷再装配一次。
class NativeLoadDependencies {
    QVector<QJsonObject> rows;
    QHash<int,int> index;
    QVector<QVector<int>> preceding;
    QVector<int> state;
    void check(int node,int depth) {
        if (state[node]==2) return;
        if (state[node]==1) throw std::invalid_argument("载荷分量存在循环引用，请调整引用方向或坐标系。");
        if (depth>128) throw std::invalid_argument("载荷引用层级过深，请分组定义。");
        state[node]=1;
        for (int dependency:preceding[node]) check(dependency,depth+1);
        state[node]=2;
    }
public:
    static bool isLoad(const QString& name) {
        return name.size()==2 && (name[0]=='F' || name[0]=='T') && QStringLiteral("XYZM").contains(name[1]);
    }
    explicit NativeLoadDependencies(const QJsonArray& list) {
        for (const auto& v:list) {
            const auto row=v.toObject();
            const int id=row.value("id").toInt(-1);
            if (id<0 || index.contains(id) || row.value("components").toArray().size()!=6)
                throw std::invalid_argument("标记载荷名称重复或分量不完整。");
            index.insert(id,rows.size());
            rows.append(row);
        }
        preceding.resize(rows.size()*6);
        for (int k=0;k<rows.size();++k) {
            const auto components=rows[k].value("components").toArray();
            for (int n=0;n<6;++n) {
                auto& needs=preceding[6*k+n];
                for (const auto& item:components.at(n).toObject().value("inputs").toArray()) {
                    const auto binding=item.toObject();
                    const auto variable=binding["variable"].toString();
                    if (!isLoad(variable)) continue;
                    const int other=index.value(binding["sourceId"].toInt(-1),-1);
                    const bool moment=variable[0]=='T';
                    if (other<0 || binding["sourceType"]!="markerLoads" || !binding["reaction"].isBool() ||
                        !rows[other].value(moment?"hasTorque":"hasForce").toBool() ||
                        (rows[k].value("enabled").toBool(true) && !rows[other].value("enabled").toBool(true)))
                        throw std::invalid_argument("引用的力或力矩不存在、已停用或作用端无效。");
                    const auto& source=rows.at(other);
                    const int first=6*other+(moment?3:0);
                    const int axis=QStringLiteral("XYZ").indexOf(variable[1]);
                    if (source["singleForce"].toBool()) needs.append(first+2);
                    else if (axis>=0 && binding["axisMarkerId"]==source["axisMarkerId"]) needs.append(first+axis);
                    else for (int a=0;a<3;++a) needs.append(first+a);
                }
            }
        }
        state.fill(0,preceding.size());
        for (int k=0;k<state.size();++k) check(k,0);
    }
    // 对每个实际力元只取与其有关的列，限制稀疏求导块的规模。
    QVector<int> program(int id) const {
        const int k=index.value(id,-1);
        if (k<0) throw std::invalid_argument("载荷未找到。");
        QVector<int> stack,order;
        QSet<int> visited;
        for (int n=5;n>=0;--n) stack.append(6*k+n);
        while (!stack.isEmpty()) {
            const int node=stack.takeLast();
            if (node<0) {order.append(-node-1);continue;}
            if (visited.contains(node)) continue;
            visited.insert(node);
            if (visited.size()>1024) throw std::invalid_argument("单个载荷依赖的分量过多，请拆分计算。");
            stack.append(-node-1);
            for (int p:preceding[node]) stack.append(p);
        }
        return order;
    }
    const QJsonObject& owner(int node) const {return rows.at(node/6);}
};
} // namespace MotionOcc
