#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QVector3D>

class QDialog;

namespace MxUi
{
    class MxMainWindow;

    struct CaseLibraryEntry
    {
        QString title;
        QString category;
        QString primaryFilePath;
        QString caseFolderPath;
        QString formatLabel;
        QString featureSummary;
        QString descriptionText;
        QStringList assetFileNames;
        QString exercisePage;
        QString exerciseSteps;
        QString exerciseExpected;
        QVector3D exerciseViewDirection; // 视线指向场景，零向量沿用当前方式。
    };

    // 解析内置《案例库》根目录（兼容发布包 dist/案例库 与开发目录 案例库）
    QString resolveCaseLibraryRootDir();

    // 扫描《案例库》目录下全部可打开的工程、运动模型与三维几何案例
    QVector<CaseLibraryEntry> scanCaseLibraryEntries(const QString& customRootDir = QString());

    // 创建内置案例库浏览对话框（可供交互式模态打开或自动化截图核验）
    QDialog* createCaseLibraryDialog(MxMainWindow* hostWindow, bool exercises=false);
    QString motionExerciseDir();
    QVector<CaseLibraryEntry> motionExercises();

    // 打开内置案例库浏览与一键加载窗口
    void openCaseLibraryDialog(MxMainWindow* hostWindow);

    // 在操作系统文件管理器中直接打开内置《案例库》文件夹
    void openCaseLibraryFolderInExplorer(MxMainWindow* hostWindow);
} // namespace MxUi
