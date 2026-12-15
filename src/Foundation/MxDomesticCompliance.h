#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace MxFoundation
{
    struct ComplianceCheckItem
    {
        QString category;    // 操作系统与芯片架构 / 自研核心引擎 / 开源许可证合规 / 国产CAD模型兼容
        QString itemName;
        QString statusText;  // 通过 / 警告 / 未通过
        bool passed = true;
        QString detail;
    };

    struct SbomComponentEntry
    {
        QString name;
        QString version;
        QString linkage;     // 自研源码 / 动态链接 / 静态链接 / 头文件模板 / 字库资源
        QString licenseSpdx; // 自研自主产权 / LGPL-2.1 / LGPL-3.0 / MPL-2.0 / BSD-2-Clause / BSD-3-Clause / Apache-2.0 / OFL-1.1 / Public-Domain
        bool compliant = true;
        QString complianceNote;
    };

    struct DomesticComplianceReport
    {
        QString osDistribution;
        QString kernelVersion;
        QString cpuArchitecture;
        QString graphicsBackend;
        QString uiFontFamily;
        bool isDomesticLinuxDistro = false;
        bool allPassed = true;
        int passedCount = 0;
        int failedCount = 0;
        QVector<ComplianceCheckItem> checks;
        QVector<SbomComponentEntry> sbomEntries;
        QStringList supportedDomesticCadSystems;

        QJsonObject toJson() const;
        QString toMarkdownReport() const;
    };

    // 国产操作系统运行环境识别与国产化自主可控实时审查器
    class MxDomesticCompliance
    {
    public:
        static QString detectOsDistributionName(bool* outIsDomesticLinux = nullptr);
        static QString detectCpuArchitectureLabel();
        static DomesticComplianceReport runFullAudit(const QString& activeGraphicsBackend = QString());
        static bool exportReportToFile(const DomesticComplianceReport& report,
                                       const QString& targetFilePath,
                                       QString* outError = nullptr);
    };
} // namespace MxFoundation
