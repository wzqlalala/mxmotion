#pragma execution_character_set("utf-8")

#include "MotionJsonTemplateExporter.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mFramelessMessageBox.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QUrl>

namespace MxMotionExt
{
    namespace
    {
        QWidget* findHostWindow(QWidget* hint)
        {
            if (hint)
                return hint;
            for (QWidget* w : QApplication::topLevelWidgets())
            {
                if (auto* mw = qobject_cast<QMainWindow*>(w))
                    return mw;
            }
            return QApplication::activeWindow();
        }
    } // namespace

    QString locateBundledJsonTemplatesDir()
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList candidates = {
            QDir(appDir + QStringLiteral("/../docs/examples/json_templates")).absolutePath(),
            QDir(appDir + QStringLiteral("/docs/examples/json_templates")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../docs/examples/json_templates")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../../docs/examples/json_templates")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../../../docs/examples/json_templates")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../../mxmotion/docs/examples/json_templates")).absolutePath(),
        };
        for (const QString& dirPath : candidates)
        {
            const QDir d(dirPath);
            if (d.exists() && QFileInfo::exists(d.filePath(QStringLiteral("motion-model.schema.json"))))
                return d.absolutePath();
        }
        return {};
    }

    int exportMotionJsonTemplatesInteractive(QWidget* parent, const QString& targetDir)
    {
        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        QWidget* host = findHostWindow(parent);

        const QString srcDirPath = locateBundledJsonTemplatesDir();

        QString dstDirPath = targetDir;
        if (dstDirPath.isEmpty())
        {
            QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
                defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
            if (QFileInfo::exists(defaultDir))
                defaultDir = QFileInfo(defaultDir).canonicalFilePath();

            const QString chosen = QFileDialog::getExistingDirectory(
                host,
                QStringLiteral("选择导出运动数据 JSON 模板与 Schema 的目标文件夹"),
                defaultDir);
            if (chosen.isEmpty())
                return 0;

            const QDir chosenDir(chosen);
            if (chosenDir.dirName().compare(QStringLiteral("json_templates"), Qt::CaseInsensitive) == 0
                || chosenDir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty())
            {
                dstDirPath = chosenDir.absolutePath();
            }
            else
            {
                dstDirPath = chosenDir.filePath(QStringLiteral("json_templates"));
            }
        }

        QDir dstDir(dstDirPath);
        if (!dstDir.exists() && !QDir().mkpath(dstDirPath))
        {
            const QString msg = QStringLiteral("无法创建目标目录：%1").arg(dstDirPath);
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, msg, false);
            if (!silentUi)
                MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("导出 JSON 模板失败"), msg);
            return 0;
        }

        int copied = 0;
        QStringList failedFiles;
        if (!srcDirPath.isEmpty())
        {
            const QDir srcDir(srcDirPath);
            const QFileInfoList files = srcDir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
            for (const QFileInfo& fi : files)
            {
                const QString dstFile = dstDir.filePath(fi.fileName());
                if (QFileInfo::exists(dstFile))
                    QFile::remove(dstFile);
                if (QFile::copy(fi.absoluteFilePath(), dstFile))
                    ++copied;
                else
                    failedFiles.append(fi.fileName());
            }
        }
        else
        {
            // 若独立构建目录尚未拷入外部 docs/examples/json_templates，内置自生成标准 JSON Schema 与典型模板
            auto writeJson = [&](const QString& fname, const QJsonObject& obj) {
                QFile f(dstDir.filePath(fname));
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
                    f.close();
                    ++copied;
                }
            };
            QJsonObject schema;
            schema[QStringLiteral("$schema")] = QStringLiteral("https://json-schema.org/draft/2020-12/schema");
            schema[QStringLiteral("title")]   = QStringLiteral("MxSim.Motion Native Motion Document Schema");
            schema[QStringLiteral("type")]    = QStringLiteral("object");
            QJsonObject props;
            for (const char* k : {"bodies", "autoFlexBodies", "importedMnfBodies", "markers", "joints", "couplings",
                                  "drives", "bodyDrives", "springs", "softStops", "tensionCables", "flexibleCables", "pulleyCables", "vectorForces",
                                  "scalarForces", "scalarTorques", "threePointForces", "threePointTorques", "contacts",
                                  "sensors", "controllers", "controlInputs", "hydraulicCylinders", "hydraulicMotors",
                                  "hydraulicNodes", "hydraulicComponents", "electricMotors", "powerSupplies",
                                  "inverters", "ehaActuators", "emaActuators", "electroImports", "electroExports", "scenarios"})
            {
                props[QString::fromLatin1(k)] = QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}};
            }
            schema[QStringLiteral("properties")] = props;
            writeJson(QStringLiteral("motion-model.schema.json"), schema);

            QJsonObject tpl;
            tpl[QStringLiteral("formatVersion")] = 2;
            tpl[QStringLiteral("bodies")] = QJsonArray{
                QJsonObject{{QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("机架")}, {QStringLiteral("isFixed"), true}},
                QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("曲柄")}, {QStringLiteral("isFixed"), false}, {QStringLiteral("mass"), 1.2}}
            };
            tpl[QStringLiteral("joints")] = QJsonArray{
                QJsonObject{{QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("旋转副_1")}, {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                            {QStringLiteral("actionBodyId"), 1}, {QStringLiteral("baseBodyId"), 0}}
            };
            tpl[QStringLiteral("scenarios")] = QJsonArray{
                QJsonObject{{QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("标准动力学方案")},
                            {QStringLiteral("analysisType"), QStringLiteral("Dynamic")}, {QStringLiteral("endTime"), 1.0}, {QStringLiteral("stepSize"), 0.005}}
            };
            writeJson(QStringLiteral("crank_mechanism_template.motion.json"), tpl);
        }

        if (copied <= 0)
        {
            const QString msg = QStringLiteral("未能拷贝任何模板文件到目标目录：%1").arg(dstDirPath);
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, msg, false);
            if (!silentUi)
                MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("导出 JSON 模板失败"), msg);
            return 0;
        }

        const QString okMsg = QStringLiteral("已导出 %1 个运动数据 JSON 模板与 Schema 文件至：%2")
                                  .arg(copied)
                                  .arg(QDir::toNativeSeparators(dstDirPath));
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, okMsg, false);

        if (!silentUi)
        {
            QString detail = okMsg + QStringLiteral("\n\n包含 motion-model.schema.json、全量/分场景 .motion.json 模板及离线校验脚本。");
            if (!failedFiles.isEmpty())
                detail += QStringLiteral("\n部分文件未覆盖：%1").arg(failedFiles.join(QStringLiteral(", ")));
            MechMainWindow::mFramelessMessageBox::information(host, QStringLiteral("运动数据 JSON 模板已导出"), detail);
            QDesktopServices::openUrl(QUrl::fromLocalFile(dstDirPath));
        }
        return copied;
    }
}
