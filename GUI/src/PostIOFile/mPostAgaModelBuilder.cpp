#include "mPostAgaModelBuilder.h"

#include "AltairResultIO/aga_data.h"


#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <algorithm>
#include <map>

namespace MxPost
{
    namespace
    {
        // (维度 flag, 顶点数) → Generic ASCII 单元类型
        bool mapElementType(int dim, int nodeCount, altairresultio::AgaElemType& out)
        {
            using ET = altairresultio::AgaElemType;
            if (dim == 2)
            {
                switch (nodeCount)
                {
                case 3:  out = ET::Tri3;  return true;
                case 4:  out = ET::Quad4; return true;
                case 6:  out = ET::Tri3;  return true;    // 高阶壳：P2 精确映射 TRI6，先按顶点导出
                case 8:  out = ET::Quad4; return true;
                default: return false;
                }
            }
            if (dim == 3)
            {
                switch (nodeCount)
                {
                case 4:  out = ET::Tet4;  return true;
                case 10: out = ET::Tet10; return true;
                case 8:  out = ET::Hex8;  return true;
                case 20: out = ET::Hex20; return true;
                default: return false;
                }
            }
            if (dim == 1)
            {
                if (nodeCount == 2) { out = ET::Rod; return true; }
                return false;
            }
            return false;
        }

        QString dimName(int dim)
        {
            switch (dim)
            {
            case 0: return QStringLiteral("0维");
            case 1: return QStringLiteral("1维");
            case 2: return QStringLiteral("2维");
            case 3: return QStringLiteral("3维");
            }
            return QStringLiteral("未知");
        }
    }

// X1 件 2（裁定⁨1 H3D 断供登记）：db→AGA 导出链随库族退役坍缩早退；
// "corpus 到导出器独立桥"另立任务在案（S2 批外挂账），X2 手测清单。
bool buildAgaModelFromPost(const QString& postName)
{
	Q_UNUSED(postName);
	return false;
}

    QString findHvTransExe()
    {
        // 1) %ALTAIR_HOME%/hwdesktop/hv/bin/win64/hvtrans.exe
        const QString altairHome = qEnvironmentVariable("ALTAIR_HOME");
        if (!altairHome.isEmpty())
        {
            const QString candidate = altairHome + "/hwdesktop/hv/bin/win64/hvtrans.exe";
            if (QFileInfo::exists(candidate))
                return QDir(candidate).absolutePath();
        }

        // 2) Program Files 下扫描 Altair 版本目录（取版本号最大的）
        const QString programFiles = qEnvironmentVariable("ProgramFiles", "C:/Program Files");
        QDir dir(programFiles + "/Altair");
        if (dir.exists())
        {
            const QFileInfoList versions =
                dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
            for (const QFileInfo& versionDir : versions)
            {
                const QString candidate = versionDir.absoluteFilePath()
                    + "/hwdesktop/hv/bin/win64/hvtrans.exe";
                if (QFileInfo::exists(candidate))
                    return candidate;
            }
        }
        return QString();
    }
}
