#pragma once
#pragma execution_character_set("utf-8")

#include <QString>
#include <QVector>

class QTableWidget;
class QWidget;

namespace MxMotionExt {
// 手输、粘贴、文件和导出使用同一套两列规则，原表只能被完整通过校验的数据替换。
void setCurveHeaders(QTableWidget* table,const QString& first,const QString& second);
bool readCurveCells(QTableWidget* table,QVector<double>& x,QVector<double>& y,QString& error,int minimum=2);
bool curveCellValue(const QString& text,const QString& unit,double& value);
int importCurveText(QTableWidget* table,const QString& text,bool replace,QString& error);
bool saveCurveText(QTableWidget* table,const QString& path,QString& error);
bool reviewMeasuredCurve(QWidget* owner,const QByteArray& input,const QString& name,const QString& axisUnit,
                         bool hold,QString& expression,QString& error);
}
