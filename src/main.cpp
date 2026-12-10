#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxMainWindow.h"
#include "M0SmokeRunner.h"
#include "M1M2SmokeRunner.h"
#include "M3MeshSmokeRunner.h"
#include "M4MotionSmokeRunner.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QResource>
#include <QTimer>

int main(int argc, char* argv[])
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps, true);

    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("MxSim"));
    app.setApplicationName(QStringLiteral("MxStudioNext"));

    // 动态挂载编译为二进制的 mMainWidgets.rcc 大型图标/QSS 资源包（避免巨型 qrc 拖慢 C++ 编译）
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString rccPath = QDir(appDir).filePath(QStringLiteral("mMainWidgets.rcc"));
    if (QFileInfo::exists(rccPath))
        QResource::registerResource(rccPath);

    QString m0SmokeOutDir;
    QString m1m2SmokeOutDir;
    QString m3SmokeOutDir;
    QString m4SmokeOutDir;
    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i)
    {
        if (args[i] == QStringLiteral("--m0-smoke"))
        {
            m0SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m0_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m1-m2-smoke"))
        {
            m1m2SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m1_m2_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m3-mesh-smoke"))
        {
            m3SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m3_mesh_smoke_out"));
            break;
        }
        if (args[i] == QStringLiteral("--m4-motion-smoke"))
        {
            m4SmokeOutDir = (i + 1 < args.size())
                ? args[i + 1]
                : QDir(appDir).filePath(QStringLiteral("m4_motion_smoke_out"));
            break;
        }
    }

    MxUi::MxMainWindow mainWin;
    mainWin.show();

    int exitCode = 0;
    if (!m0SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m0SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM0SmokeSuite(mainWin, m0SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m1m2SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m1m2SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM1M2SmokeSuite(mainWin, m1m2SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m3SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m3SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM3MeshSmokeSuite(mainWin, m3SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    if (!m4SmokeOutDir.isEmpty())
    {
        QTimer::singleShot(120, &mainWin, [&mainWin, &app, m4SmokeOutDir, &exitCode] {
            exitCode = MxTests::runM4MotionSmokeSuite(mainWin, m4SmokeOutDir);
            MxRender::MxBgfxContext::instance().shutdown();
            app.exit(exitCode);
        });
        const int rc = app.exec();
        return (exitCode != 0) ? exitCode : rc;
    }

    const int rc = app.exec();
    MxRender::MxBgfxContext::instance().shutdown();
    return rc;
}
