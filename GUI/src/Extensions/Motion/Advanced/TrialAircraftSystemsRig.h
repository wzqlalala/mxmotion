#pragma once
#include "TrialAircraftSystems.h"
#include "NativeMotionDocument.h"

namespace MxMotionExt::Trial::Fleet {
struct Connection {
    int strut=-1,beam=-1,upper=-1,lower=-1,bogie=-1;
    QVector<int> axles;
    int fixed=0,driveCount=0;
    QString caption;
};
struct Rig {
    Connection connection;
    Air::Parameters law;
    sys::Oleo strut;
    double upper_kg=5600,lower_kg=95,bogie_kg=180,wheel_kg=85;
    double gap_mm=30,sink_m_s=1.5,stiffness_N_mm=1600,step_s=.0005,duration_s=.4;
    bool replaceLoads=false;
};
struct Built {
    QString path;
    QVector<double> radius_mm;
    QStringList wheels;
    int solids=0;
};
QVector<Connection> candidates(const MotionOcc::NativeMotionDocument&);
bool verifyRig(const MotionOcc::NativeMotionDocument&,const Rig&,QString&);
bool buildRig(const MotionOcc::NativeMotionDocument& source,const QString& cad,const Rig& rig,const QString& newFolder,
              Built& created,QString& error,const std::shared_ptr<std::atomic_bool>& cancel={});
}  // namespace MxMotionExt::Trial::Fleet
