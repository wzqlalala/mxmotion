#pragma once
#pragma execution_character_set("utf-8")

// 仅供开发回归。读取已按旧相对路径展开的副本，不在用户机器搜寻同名 CAD。
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace MxCasePaths
{
    inline QString stage()
    {
        const auto path = qEnvironmentVariable("MX_CASES_STAGE").trimmed();
        return path.isEmpty() ? QString() : QDir(path).absolutePath();
    }

    inline QString root()
    {
        // 显式指定的副本缺件应在该副本报错，不能回退到发行包或开发者原目录。
        const auto selected = stage();
        if (!selected.isEmpty())
            return selected;
        const QDir bin(QCoreApplication::applicationDirPath());
        for (const auto& start : {bin.absolutePath(), QDir::currentPath()})
        {
            QDir probe(start);
            for (int depth = 0; depth < 9; ++depth)
            {
                if (probe.exists(QStringLiteral("航空算例")) && probe.exists(QStringLiteral("刚柔算例")))
                    return probe.absolutePath();
                if (!probe.cdUp())
                    break;
            }
        }
        return QDir::cleanPath(bin.absoluteFilePath(QStringLiteral("../..")));
    }

    inline QString input(const QString& relative, const QString& oldName = QString())
    {
        const QDir base(root());
        if (stage().isEmpty() && !oldName.isEmpty() && QFileInfo::exists(base.filePath(oldName)))
            return base.filePath(oldName);
        return base.filePath(relative);
    }

    inline QString externalDemos()
    {
        const auto selected = qEnvironmentVariable("MXMOTION_DEMO_DIR").trimmed();
        return selected.isEmpty()
            ? QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath(QStringLiteral("多体演示算例"))
            : selected;
    }
}
