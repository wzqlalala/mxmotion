#pragma once
#include <QString>
class QToolButton;
class QWidget;
namespace MxMotionExt {
void installLoadTransferMenu(QToolButton*);
void installTrialEditMenu(QToolButton*,QWidget*,const QString& command);
}
