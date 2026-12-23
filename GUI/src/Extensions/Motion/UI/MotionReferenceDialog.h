#pragma once
#include <QString>
class QWidget;
namespace MxMotionExt::Migration {
void showResultComparison(QWidget* parent,int scenarioId=-1,const QString& reference={});
}
