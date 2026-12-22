#include "DemoMainWindow.h"

#include "RenderBgfx/MxBgfxContext.h"

#include <QApplication>
#include <QTimer>

// 用法
//   MxGeoMeshViewer.exe                     打开交互界面
//   MxGeoMeshViewer.exe 模型.step           启动后直接导入模型
//   MxGeoMeshViewer.exe --self-test 输出目录  无人值守自检：示例装配、网格剖分、截图、拾取、STEP 回读
int main(int argc, char* argv[])
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps, true);

    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("MxSim"));
    app.setApplicationName(QStringLiteral("MxGeoMeshViewer"));
    app.setStyle(QStringLiteral("Fusion"));

    QString selfTestDir;
    QString modelPath;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i)
    {
        if (args[i] == QLatin1String("--self-test") && i + 1 < args.size())
            selfTestDir = args[++i];
        else if (!args[i].startsWith(QLatin1String("--")))
            modelPath = args[i];
    }

    int rc = 0;
    {
        DemoMainWindow win;
        win.resize(1600, 1000);
        win.show();

        if (!selfTestDir.isEmpty())
        {
            QTimer::singleShot(200, &win, [&win, &app, &rc, selfTestDir] {
                rc = win.runSelfTest(selfTestDir);
                app.exit(rc);
            });
        }
        else if (!modelPath.isEmpty())
        {
            QTimer::singleShot(0, &win, [&win, modelPath] { win.openModelFile(modelPath); });
        }
        else
        {
            QTimer::singleShot(0, &win, [&win] { win.loadShowcaseAssembly(); });
        }

        const int execRc = app.exec();
        if (selfTestDir.isEmpty())
            rc = execRc;
    }

    // 视口全部销毁后再释放 bgfx
    MxRender::MxBgfxContext::instance().shutdown();
    return rc;
}
