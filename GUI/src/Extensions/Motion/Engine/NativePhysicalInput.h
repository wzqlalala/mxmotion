#pragma once
#include "NativeMotionDocument.h"
#include <functional>
#include <memory>

namespace motion { class MotionFunction; }

namespace MotionOcc {
class NativeMotionSystem;
struct PhysicalInputVariable {
    QString key, title, unit, category, unavailable;
    bool constant=false;
    double value=0;
    bool canDelay=false;
};

// 参数表整批求值成功才更新。originalName 只供编辑时同步引用，不写入工程。
bool applyGlobalParameters(NativeMotionDocument& doc,const QJsonArray& rows,QString& error,int& badRow);
bool usesPhysicalInput(const QString& expression);
QVector<PhysicalInputVariable> physicalInputVariables(const NativeMotionDocument& doc,bool accepted=false);
bool checkPhysicalInput(const QString& expression,const QString& unit,const NativeMotionDocument& doc,
                        QString* error, QStringList* used=nullptr, bool permitFeedback=true, bool spring=false);
bool previewPhysicalInput(const QString& expression,const QString& unit,const NativeMotionDocument& doc,
                          const QMap<QString,double>& inputs,double time,double& result,QString& error,
                          bool permitFeedback=true,bool spring=false);
bool scanPhysicalInput(const QString& expression,const QString& unit,const NativeMotionDocument& doc,
                       const QMap<QString,double>& inputs,double time,const QString& axis,
                       const QVector<double>& points,QVector<double>& results,QString& error,
                       bool permitFeedback,bool spring,bool accepted=false);
QJsonObject physicalUnitDefinition(const QString& unit);
bool convertPhysicalValue(double value,const QString& from,const QString& to,double& result);
bool parsePhysicalValue(const QString& text,const QString& displayUnit,double& result,QString& error);
// 首行为两列带单位的名称，后续每行一组数。保持原始顺序，拒绝重复横坐标。
bool measuredCurveExpression(QByteArray csv,const QString& axis,const QString& axisUnit,
                            bool hold,QString& expression,QString& error);
QString legacyInput(const QString& expression);
// 规定运动只读取时间与已知参数，输出为引擎中相应的长度或角度单位。
std::shared_ptr<motion::MotionFunction> nativeTrajectoryFunction(const NativeMotionDocument& doc,const QJsonObject& row,
    const QString& axis,const QString& expression,const QString& unit);
// 读取当前元件模式下的工程单位。无量纲指令用空字符串表示。
QString nativeCommandUnit(const QString& kind,const QJsonObject& row);
struct NativeServoUnits {
    QString position, speed, kpPosition, kpSpeed, kiSpeed, kpCurrent;
    double initialStrokeMm=0.;
};
// 逆变器的反馈由唯一启用的执行器决定。找不到唯一绑定时返回空结构。
NativeServoUnits nativeServoUnits(const QString& kind,const QJsonObject& row,const NativeMotionDocument& doc);
QString nativeCommandUnit(const QString& kind,const QJsonObject& row,const NativeMotionDocument& doc);
std::shared_ptr<motion::MotionFunction> nativeCommandFunction(NativeMotionSystem& system,
    const QString& kind,const QJsonObject& row,const QString& expression);
bool checkAcceptedCondition(const QString& expression,const QString& unit,const NativeMotionDocument& document,QString* error,QStringList* used=nullptr);
std::function<double(double)> acceptedCondition(NativeMotionSystem& system,const NativeMotionDocument& document,
                                                const QString& expression,const QString& unit,
                                                const std::shared_ptr<double>& localOrigin={});
void installNativePhysicalInputs(NativeMotionSystem& system,const NativeMotionDocument& doc);
} // namespace MotionOcc
