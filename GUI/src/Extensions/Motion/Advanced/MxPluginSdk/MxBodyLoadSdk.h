#pragma once

#include <QJsonObject>
#include <QString>
#include <QVector>
#include <array>
#include <memory>

namespace MxPluginSdk {
// 行业载荷只接触不可变的求解快照。回调在计算线程执行，同一时刻可能反复试算或回退，禁止访问窗口、改动工程或推进历史。
using Vec3=std::array<double,3>;

struct BodyLoadFrame {
    double seconds=0;
    Vec3 initialCenterMm{}, centerMm{}, velocityMmS{}, omegaRadS{}; // 质心、线速度与角速度均位于世界系
    std::array<double,4> relativeRotation{1,0,0,0}; // 初始装配姿态到当前姿态，w x y z
};

struct BodyLoadResult {
    Vec3 pointMm{}, forceN{}, momentNmm{}; // 世界系，力矩关于当前作用点
    QVector<double> outputs; // 与描述表的变量顺序完全一致
};

struct BodyLoadField {
    QString variable,title,unit;
};

class IBodyLoadLaw {
public:
    virtual ~IBodyLoadLaw()=default;
    virtual bool evaluate(const BodyLoadFrame& state,BodyLoadResult& response,QString& error) const=0;
};

struct BodyLoadDefinition {
    QString collection, prefix, group, name;
    int id=-1,bodyId=-1;
    QVector<BodyLoadField> fields;
    std::shared_ptr<const IBodyLoadLaw> law;
};

class IBodyLoadProvider {
public:
    virtual ~IBodyLoadProvider()=default;
    virtual QString sectionKey() const=0; // pluginExtensions 下既有的持久化分段
    // build=false 只列出各输出供变量面板使用，build=true 必须完成数据检查并生成所有启用的载荷。
    // 仅保留参与整机运动的输入，供结果历史判定。缺省按整段比较。
    virtual QJsonObject physicalInputs(const QJsonObject& section) const { return section; }
    virtual bool prepare(const QJsonObject& section,bool build,QVector<BodyLoadDefinition>& items,QString& error) const=0;
};
}
