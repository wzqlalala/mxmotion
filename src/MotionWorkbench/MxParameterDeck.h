#pragma once
#include <QJsonObject>
#include <QString>

namespace MxMotionUi::ParameterDeck {
bool readFile(const QString& path,QJsonObject& data,QString& error);
bool writeFile(const QString& path,const QJsonObject& data,QString& error);
}
