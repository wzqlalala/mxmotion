#pragma once
#include <QJsonObject>
class QWidget;

namespace MxMotionExt {
QString outputScheduleLabel(const QJsonObject& scenario);
bool editOutputSchedule(QWidget* owner,const QJsonObject& scenario,QJsonObject& patch);
} // namespace MxMotionExt
