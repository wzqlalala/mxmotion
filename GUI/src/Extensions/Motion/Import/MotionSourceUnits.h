#pragma once
#include <QString>
#include <QVector>
#include <QJsonObject>

namespace MxMotionExt::Migration {
struct UnitPreset {
    QString key,title;
    double length,mass,force,time;
    double consistency() const {return force*time*time*1000./(mass*length);}
};
QVector<UnitPreset> unitChoices(double consistency);
bool closeScale(double a,double b);
// 参考请求的文件头独立校验，用户单位必须与模型导入时的明确选择相同。
bool verifyResultUnits(const QJsonObject& metadata,const QString& code,double headerScale);
double resultScale(const QJsonObject& units,const QString& unit);
} // namespace MxMotionExt::Migration
