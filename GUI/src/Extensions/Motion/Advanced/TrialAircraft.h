#pragma once
#include <Aircraft.h>
#include <QJsonObject>
#include <QPointer>
#include <QStringList>
#include <memory>

class QWidget;
class QDialog;
class QDir;
namespace MxMotionExt::Trial {
struct Context;
void openAircraft(Context& ctx,const QString& command);
void mountAircraftStrut(Context& ctx,int selected=-1);
bool checkAircraft(QWidget* main,const QDir& out,QString& detail);
namespace Air {
// 显式引入试验类型，避免与其他业务的 Study 命名空间冲突。
using motion::aircraft::Study;
using motion::aircraft::Parameters;
using motion::aircraft::Result;
using motion::aircraft::Column;
using motion::aircraft::Field;
using motion::aircraft::Metric;
using motion::aircraft::fields;
using motion::aircraft::field;
using motion::aircraft::validate;
using motion::aircraft::findStudy;
using motion::aircraft::studyKey;
using motion::aircraft::studyTitle;
using motion::aircraft::scope;
using motion::aircraft::solve;
inline QString text(const std::string& s){return QString::fromUtf8(s.data(),int(s.size()));}
inline QString text(const char* s){return QString::fromUtf8(s);}
struct Unit {
    QString symbol;
    double multiplier=1;
    QString label() const;
    QString format(double value,int digits=8) const;
};
Unit display(const std::string& key,const std::string& unit);
QString caption(const Column& c);
QStringList choices(const Field& f);
QString parameterText(const Field& f,const Parameters& p);
bool relevant(const Field& f,Study study,const Parameters& p);
struct Plan {
    Study study=Study::Trim;
    Parameters p;
    QJsonObject encode() const;
    static bool read(const QJsonObject& object,Plan& result,QString& error,bool hasCharacteristic=false);
};
struct Run {
    Plan plan;
    Result result;
};
using Snapshot=std::shared_ptr<const Run>;
QString exampleDirectory();
QString planFilter();
bool loadPlan(const QString& path,Plan& plan,QString& error);
bool savePlan(const QString& path,const Plan& plan,QString& error);
bool saveCsv(const QString& path,const Run& run,QString& error);
bool saveReport(const QString& path,const Run& run,const Run* previous,const QByteArray& plot,QString& error);
QDialog* inspect(QWidget* parent,Snapshot run,Snapshot previous);
}  // namespace Air
}  // namespace MxMotionExt::Trial
