#include "PluginBridge/MxHostProviders.h"

#include <QBuffer>
#include <QDataStream>

namespace MechMainWindow
{
    IRibbonHost*& ribbonHostRef()
    {
        static IRibbonHost* s_host = nullptr;
        return s_host;
    }
}

namespace MechCommon
{
    IPanelHost*& panelHostRef()
    {
        static IPanelHost* s_panelHost = nullptr;
        return s_panelHost;
    }
}

namespace MxPlugin
{
    namespace
    {
        QStringList& dynamicDllListStorage()
        {
            static QStringList s_dlls;
            return s_dlls;
        }
    }

    const QStringList& dynamicLoadedExtensionIds()
    {
        return dynamicDllListStorage();
    }

    ExtensionRuntimeSummary initializeAndQueryExtensions()
    {
        MechCommon::loadWorkbenchExtensions();

        ExtensionRuntimeSummary out;
        for (auto* m : MechCommon::workbenchModules())
        {
            if (!m)
                continue;
            ++out.moduleCount;
            out.moduleIds.push_back(m->moduleId());
        }
        out.treeContributorCount = MechCommon::preTreeContributors().size();
        for (auto* p : MechCommon::modelStreamParticipants())
        {
            if (!p)
                continue;
            ++out.streamParticipantCount;
            out.participantIds.push_back(p->participantId());
        }
        out.dynamicDllIds = dynamicDllListStorage();
        return out;
    }

    QByteArray serializeAllExtensionStreams(int modelId)
    {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        QDataStream out(&buf);
        out.setVersion(QDataStream::Qt_5_15);
        MechCommon::writeModelExtensionStream(out, modelId);
        return bytes;
    }

    bool deserializeAllExtensionStreams(const QByteArray& payload, int modelId)
    {
        if (payload.isEmpty())
        {
            clearAllExtensionStreams(modelId);
            return true;
        }
        QBuffer buf;
        buf.setData(payload);
        buf.open(QIODevice::ReadOnly);
        QDataStream in(&buf);
        in.setVersion(QDataStream::Qt_5_15);
        MechCommon::readModelExtensionStream(in, modelId);
        return in.status() == QDataStream::Ok;
    }

    void clearAllExtensionStreams(int modelId)
    {
        for (auto* p : MechCommon::modelStreamParticipants())
        {
            if (p)
                p->clearModel(modelId);
        }
    }
}

extern "C" Q_DECL_EXPORT void mxHostNotifyDynamicExtensionLoaded(const char* pluginId, const char* version)
{
    if (!pluginId)
        return;
    const QString tag = version
        ? QStringLiteral("%1@%2").arg(QString::fromUtf8(pluginId), QString::fromUtf8(version))
        : QString::fromUtf8(pluginId);
    auto& list = MxPlugin::dynamicDllListStorage();
    if (!list.contains(tag))
        list.push_back(tag);
}
