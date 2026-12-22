#pragma once
#include "TrialAircraft.h"
#include <AircraftSystems.h>
#include <QJsonArray>
#include <QVector>
#include <QVariant>
#include <atomic>

namespace MxMotionExt::Trial {
void openAircraftSystems(Context& ctx,const QString& command);
void openAircraftRig(Context& ctx);
bool checkAircraftSystems(QWidget* main,const QDir& out,QString& detail);

namespace Fleet {
namespace sys=motion::aircraft::systems;
using Air::text;
struct Setup {
    sys::Assembly plane=sys::example(sys::Test::Taxi);
    std::vector<sys::Variation> axes;
    QJsonObject encode() const;
    static bool read(const QJsonObject&,Setup&,QString&);
    bool save(const QString& path,QString& error) const;
    bool load(const QString& path,QString& error);
};
QJsonObject encodeOleo(const sys::Oleo&);
bool readOleo(const QJsonObject&,const Air::Parameters&,sys::Oleo&,QString&);
QString gasTitle(sys::Gas);
QString styleTitle(sys::Style);
QStringList labelsFor(const sys::Input&);
QString folder();
bool saveGear(const QString& path,const sys::Gear&,QString&);
bool loadGear(const QString& path,sys::Gear&,QString&);
bool numberSI(const QString& expression,const std::string& key,const std::string& unit,double& value,QString& issue);
Air::Unit display(const std::string& key,const std::string& unit);
QString header(const QString& title,const Air::Unit& unit);
QString csvCell(const QString&);
bool writeFile(const QString& path,const QByteArray&,QString&);
enum class Sheet {Ports,Legs,Wheels,Modes,Controls,Gas,Holes};
struct Header {
    QString label;
    std::string unit;
    bool numeric=true;
    QStringList labels;
    Air::Unit display() const;
    QString title() const;
};
using Row=QVector<QVariant>;
struct Grid {
    QVector<Header> headers;
    QVector<Row> rows;
};
Grid grid(const sys::Assembly&,Sheet,int leg=0);
bool updateGrid(sys::Assembly&,Sheet,int leg,const QVector<Row>&,QString&);
bool readTable(const QString& path,sys::Assembly&,Sheet,QString&,int leg=0);
bool writeTable(const QString& path,const sys::Assembly&,Sheet,QString&,int leg=0);
struct TrialSet {
    Setup setup;
    sys::Batch batch;
};
using Runs=std::shared_ptr<const TrialSet>;
QDialog* inspect(QWidget* parent,Runs runs);
bool exportBatch(const QString& newFolder,const TrialSet&,QString&);
bool exportCase(const QString& file,const Air::Result&,QString&,const QVector<int>& selection={});
QString caseTitle(const TrialSet&,int i);
}  // namespace Fleet
}  // namespace MxMotionExt::Trial
