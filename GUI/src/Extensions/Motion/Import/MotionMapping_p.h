#pragma once
#include "MotionMigration_p.h"
#include <Eigen/Geometry>
#include <Eigen/Eigenvalues>

namespace MxMotionExt::Migration {
using Vec=Eigen::Vector3d;
using Mat=Eigen::Matrix3d;

struct Frame {
    Vec p=Vec::Zero();
    Mat r=Mat::Identity();
};

struct Marker:Frame {
    int id=-1;
    int body=-1;
    int modalNode=-1;
    QString name;
};

struct ModalPart {
    double mass=0;
    Vec center=Vec::Zero();
    Mat inertia=Mat::Zero();
    QMap<int,Vec> nodes;
    QSet<int> interfaces;
    QJsonObject binding;
    QJsonObject definition;
    Entry* source=nullptr;
};
struct Part:Frame {
    QString key;
    int id=-1;
    Entry* definition=nullptr;
    Entry* mass=nullptr;
    Entry* velocity=nullptr;
    bool startRate=false;
    Vec startVelocity=Vec::Zero(),startSpin=Vec::Zero();
    Mat startRotation=Mat::Identity();
    Vec startShift=Vec::Zero();
};

struct Units {
    double length=0, mass=0, force=0, time=0, angle=0;
    bool defined=false;
    double consistency=0.;
    void apply(Entry& row);
    double moment() const {return force*length;}
    double density() const {return mass/(length*length*length);}
};

struct Shape {
    QString kind;
    int body=-1;
    Frame frame;
    // 盒为三边长度，椭球为三轴半径，连杆为两点间距、宽度和厚度。
    Vec size=Vec::Zero();
    double sweep=0.; // 带符号的局部圆柱张角，单位 rad。
    Entry* source=nullptr;
};

QString field(const Entry& row, const QString& keys, const QString& fallback={});
double scalar(Entry& row, const QString& keys, double fallback=0, bool required=false);
Vec triple(Entry& row, const QString& key, double scale=1, double angleUnit=0);
QJsonObject point(const Vec& v);
QJsonArray values(const Vec& v);
QJsonObject quaternion(const Mat& r);
QString displayName(const Entry& row, const QString& label, int id);
QJsonObject entity(int id, const QString& name);
bool logical(const QString& s);
QString driveDerivative(const Entry& entry);
bool accelerationPosition(const QString& source,double timeScale,double displacementScale,double rate,QString& position);
bool compileFormula(const QString& source,double timeScale,double outputScale,QString& output,
                    double* constant=nullptr,bool allowState=false,int measuredInputs=-1);

class Mapper {
public:
    Mapper(Preview& preview,const Options& opt):out(preview), options(opt), command(preview.format=="CMD") {}
    void run();
private:
    Preview& out;
    const Options& options;
    bool command;
    QVector<Entry*> rows;
    Units u;
    QMap<QString,Part> parts;
    QMap<QString,Marker> markers;
    QMap<int,ModalPart> modalParts;
    QJsonObject modalFiles;
    qint64 modalBytes=0;
    QMap<QString,QPair<int,Entry*>> floating;
    QMap<QString,Shape> shapes;
    QMap<int,QStringList> partShapes;
    QMap<QString,double> densities;
    QMap<QString,int> joints,primitives,scalarLoads;
    QSet<QString> measuredSingleForces;
    QMap<int,Entry*> loadOwners;
    QHash<QString,int> measuredLoadIds;
    QMap<int,QPair<double,double>> jointZero; // 原标记位姿相对装配零位的位移 mm 和转角 rad。
    QMap<QString,int> drives;
    QMap<const Entry*,double> initialDriveRates;
    QMap<QString,int> contacts;
    QMap<QString,Entry*> variables;
    QMap<QString,QString> evaluatedVariables;
    QMap<QString,int> portResults,splineTables;
    void collectTables();
    bool tableCall(Entry& owner,QString expression,double scale,QJsonObject& function,QString& input);
    int tableOutput(Entry& source,const QString& expression,const QString& label,int position=0,const QString& port={});
    QJsonArray ports,runtimeVariables,constantArrays,sourceEquations;
    void resolveConstants();
    void recordPassiveStates();
    void resolveSignals();
    void buildSignalOutputs();
    int motionOutput(Entry& owner,const QString& text,const QString& label);
    QMap<QString,Entry*> equations;
    QMap<QString,int> stateSprings,stateForces;
    bool axialFeedback(Entry& force,const QString& key,const QString& velocity,double rest,QJsonObject& spring);
    QMap<QString,double> parameters;
    QMap<QString,QVector<QJsonObject>> objects;
    QJsonArray requested;
    QJsonArray hingeFrames;
    QJsonArray parametersUsed;
    QJsonArray visual;
    Vec gravity=Vec::Zero();
    bool hasGravity=false;
    bool timed=false;
    double duration=1, step=0.001;
    QString analysis="Dynamic";
    QString modelName;
    QJsonObject solverSettings;
    QJsonArray curves;
    QSet<QString> curveNames;
    QSet<QString> handled;
    void add(Entry& e,const QString& group,QJsonObject item);
    int next(const QString& group) const;
    QString reference(const QString& key) const;
    Marker* findMarker(Entry& e,const QString& name);
    bool pair(Entry& e, Marker*& i, Marker*& j);
    void prepare();
    void resolveDesign();
    void collectParts();
    void modalPart(Entry& row);
    void bindModalParts();
    void modalMarker(Entry& row,const Part& body,Marker& marker);
    void modalJoint(Entry& row,const Marker& marker,int joint);
    Frame frame(Entry& e,const Frame& parent);
    void collectMarkers();
    void assembleJointStarts();
    void collectGeometry();
    void linkGeometry();
    bool shapeProperties(Part& part,double density,Vec& cm,double& mass,Mat& inertia);
    void buildBodies();
    void buildJoints();
    void buildForces();
    void markerLoad(Entry& row,bool single=false,bool actionOnly=false);
    bool filteredForce(Entry& force,const Marker& i,const Marker& j,const QString& expression);
    QSet<const Entry*> cableAliases;
    void buildCableRoutes();
    void buildCableSet();
    void distance(Entry& row);
    void matrixField(Entry& row);
    void bushing(Entry& e,const Marker& i,const Marker& j);
    void spring(Entry& e,const Marker& i,const Marker& j);
    void singleForce(Entry& e,const Marker& i,const Marker& j);
    void contact(Entry& row);
    void buildDrives();
    void buildCouplers();
    void buildAnalysis();
    void request(Entry& row);
    void finish();
};
} // namespace MxMotionExt::Migration
