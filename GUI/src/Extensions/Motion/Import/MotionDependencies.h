#pragma once
#include "MotionMigration.h"

namespace MxMotionExt::Migration {
// 序号仅用于关联同一份只读记录的条目。界面使用文件名、行号和模型树名称。
class ImpactGraph {
public:
    explicit ImpactGraph(const QVector<Entry>& rows);
    explicit ImpactGraph(const Preview& preview);
    const QVector<int>& direct(int index) const {return edges[index];}
    QVector<int> closure(int source,int& searchBudget,bool& complete) const;
    QVector<int> closure(int source) const;
    int linkCount() const {return count;}
private:
    QVector<QVector<int>> edges;
    int count=0;
};
} // namespace MxMotionExt::Migration
