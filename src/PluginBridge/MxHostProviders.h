#pragma once

#include "IRibbonHost.h"
#include "mPanelHostProvider.h"
#include "mWorkbenchExtensionProvider.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace MxPlugin
{
    struct ExtensionRuntimeSummary
    {
        int moduleCount = 0;
        int treeContributorCount = 0;
        int streamParticipantCount = 0;
        QStringList moduleIds;
        QStringList participantIds;
        QStringList dynamicDllIds;
    };

    // 扫描应用程序目录及 extensions/ 下的 MxExt_*.dll 并收集所有注册的工作台模块摘要
    ExtensionRuntimeSummary initializeAndQueryExtensions();
    const QStringList& dynamicLoadedExtensionIds();

    // 统一打包/解包所有已注册 IModelStreamParticipant 的扩展工程段（100% 兼容 MXEX 二进制尾块协议）
    QByteArray serializeAllExtensionStreams(int modelId = 1);
    bool deserializeAllExtensionStreams(const QByteArray& payload, int modelId = 1);
    void clearAllExtensionStreams(int modelId = 1);
}
