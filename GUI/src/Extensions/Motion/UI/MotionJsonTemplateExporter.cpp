#pragma execution_character_set("utf-8")

#include "MotionJsonTemplateExporter.h"
#include "MotionModelStore.h"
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
        if (srcDirPath.isEmpty())
        {
            const QString msg = QStringLiteral("未找到随包附带的运动数据 JSON 模板目录（docs/examples/json_templates）。");
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, msg, false);
            if (!silentUi)
                MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("导出 JSON 模板失败"), msg);
            return 0;
        }

        QString dstDirPath = targetDir;
        if (dstDirPath.isEmpty())
        {
            QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
                defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
            defaultDir = MotionModelStore::resolveRealPath(defaultDir);

            const QString chosen = QFileDialog::getExistingDirectory(
                host,
                QStringLiteral("选择导出运动数据 JSON 模板与 Schema 的目标文件夹"),
                defaultDir);
            if (chosen.isEmpty())
                return 0;

            // 若用户选中的是已有非空目录且未包含模板名，默认在其下建立 json_templates 子目录避免文件散落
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

        const QDir srcDir(srcDirPath);
        const QFileInfoList files = srcDir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        int copied = 0;
        QStringList failedFiles;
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
