#pragma once

#include "Engine/NativeMotionDocument.h"
#include <QByteArray>
#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <functional>
#include <memory>

class QTemporaryDir;
class QWidget;
class QProcess;

namespace MxMotionExt::Migration {

// 嵌入几何从外部交换文件读取，或从已保存模型复原。两条路径执行同一校验。
bool validStepData(const QByteArray& content,QString& error);

// 原始文件和展示名分离。报告只输出文件名和行号。
struct InputFile {
    QString path;
    QByteArray digest;
    QString label;
    QString version;
};

enum class Level { Imported, Recorded, Warning, Blocked };
struct Entry {
    int file = 0;
    int line = 0;
    int endLine = 0;
    QString type;
    QString key;
    QString sourceLabel;
    QString text;
    QString context;
    QString variant;
    QString owner;
    QMap<QString, QString> fields;
    QMap<QString, QString> originalFields;
    QStringList dependsOn;
    QStringList flags;
    QStringList notes;
    QStringList targets;
    QStringList unmapped;
    Level level = Level::Recorded;
    bool suppressed=false;
    void issue(const QString& message, bool blocking=true);
    void bind(const QString& kind, int id);
    QString title() const;
    QString status() const;
};

struct Preview {
    QVector<InputFile> inputs;
    QVector<Entry> records;
    QString format;
    QString model;
    QString origin;
    QStringList errors;
    QStringList warnings;
    QStringList availableModels;
    // 自定义一致性系数不能唯一反推实体的物理单位。保留候选，等待工程师确认。
    double unitConsistency=0.;
    QString sourceUnitChoice;
    QJsonArray cableRoutes;
    QJsonArray recipe;
    QJsonArray geometryLinks;
    MotionOcc::NativeMotionDocument document;
    // 受限草稿仅保存脱敏后的检查信息和引用关系，从不作为源文件路径或求解输入。
    bool reviewOnly=false;
    // 持有核对所用的临时求解文件，直到本次预检、写入或取消结束。
    std::shared_ptr<QTemporaryDir> expansionWorkspace;
    QVector<QVector<int>> reviewLinks;
    bool canSaveReview() const;
    bool saveReview(const QString& path,QString& error) const;
    bool assisted = false;
    bool designEdit = false; // 本地重算与重新读取相同源文件的取值规则不同。
    bool canImport() const;
    int problemCount(bool blocking) const;
    bool unchanged(QString& error) const;
    QJsonObject report() const;
    bool saveReport(const QString& path, QString& error) const;
};

struct Options {
    QString model;
    QString analysis;
    QString sourceUnitChoice;
    QString resourceRoot;
    QString databaseSource;
    QString sourceVersion;
    QByteArray databaseDigest;
    bool assisted = false;
    bool preferDataset = false;
    bool allowCableApproximation = false;
    bool restorePulleyBodies = true;
    double equivalentCableDamping = 0;
    QMap<QString,double> designOverrides;
    QMap<QString,QStringList> geometryOverrides;
    QJsonObject storedSolids;
};

// 从不执行输入中的命令、脚本或插件。所有诊断只对应本次解析所得的快照。
Preview inspect(const QString& fileName, const Options& options={});
// 仅从本地保存的声明重算，不需要回到源文件或启动外部应用。
Preview recalculateDesign(const MotionOcc::NativeMotionDocument& current,
                          const QMap<QString,double>& changes);
struct Revision {
    MotionOcc::NativeMotionDocument document;
    QStringList changes;
    QStringList conflicts;
    QJsonArray conflictDetails;
    QStringList errors;
    bool newGeometry=false;
    bool ready() const {return !document.root.isEmpty() && conflicts.isEmpty() && errors.isEmpty();}
};
// 针对同一源模型逐字段比较，保留本地独有编辑。冲突必须显式选择。
Revision reviseModel(const MotionOcc::NativeMotionDocument& current, const Preview& incoming,
                     const QMap<QString,bool>& takeIncoming={});
struct BatchOutcome {
    QString directory;
    QString error;
    QJsonObject summary;
};
// 批量转换不执行外部程序，不代替用户接受折算条件，不覆盖任何既有目录。
BatchOutcome packageModels(const QStringList& sources,const QString& root,const QString& destination,bool exportModels,
                           const std::function<bool()>& canceled={},
                           const std::function<bool(const MotionOcc::NativeMotionDocument&,QString&)>& geometryCheck={},
                           const std::function<void(int)>& progress={});
QStringList candidateInputs(const QString& directory);
QStringList availableSourcePrograms();
bool canExpandDiscreteCable(const Preview& input);
bool supportsDiscreteExpansion(const QString& program);
Preview expandDiscreteCable(const QString& source,const QByteArray& expected,const QString& program,
                            const std::function<bool()>& canceled={});
struct DatabaseExport {
    std::shared_ptr<QTemporaryDir> workspace;
    InputFile source;
    QStringList models;
    QStringList commands;
    QStringList datasets;
    QString error;
};
DatabaseExport exportDatabase(const QString& source, const QString& program,
                              const std::function<bool()>& canceled={});
int runChecks(QWidget* mainWindow, const QString& output);

} // namespace MxMotionExt::Migration
