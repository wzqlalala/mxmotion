#include "mPostExportAPIRegistrar.h"

#include "mAPIServer.h"
#include "mPostDataManager.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mPhysicalFieldEnum.h"

#include "mPostReportRenderer.h"
#include "mPostHtmlReportRenderer.h"
#include "mPostWordReportRenderer.h"
#include "mPostPptReportRenderer.h"

// Qt
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QTextStream>
#include <QHash>
#include <QStringList>
#include <QPointer>

namespace
{


// X1 件 2：db 值面导出口随库族退役坍缩早退（导出 API 消费方按失败处理）。
bool writePostVariableToText(const QString& postName, const QString& varName)
{
	Q_UNUSED(postName); Q_UNUSED(varName);
	return false;
}

    QVariant exportPostVariableToTextAPI(const APIServer::APIParams& params, QString& error)
    {
        QString variableName = APIServer::mAPISchedulingServer::getParamValue(params, "variableName").value(0);
        QString componentName = APIServer::mAPISchedulingServer::getParamValue(params, "componentName").value(0);
        QString filePath = APIServer::mAPISchedulingServer::getParamValue(params, "filePath").value(0);

        if (variableName.isEmpty() || filePath.isEmpty())
        {
            error = "missing required parameters";
            return QVariant();
        }

        // X1 件 2：db 领取面退役，本注册体坍缩早退（API 参数校验后按失败返回）。
        error = "post variable export unavailable (post database retired)";
        return QVariant();
    }
}

void registerPostExportRenderers()
{
    PostData::mPostReportRendererFactory::instance()->registerRenderer(
        QSharedPointer<PostData::mPostReportRenderer>(new PostData::mPostHtmlReportRenderer()));
    PostData::mPostReportRendererFactory::instance()->registerRenderer(
        QSharedPointer<PostData::mPostReportRenderer>(new PostData::mPostWordReportRenderer()));
    PostData::mPostReportRendererFactory::instance()->registerRenderer(
        QSharedPointer<PostData::mPostReportRenderer>(new PostData::mPostPptReportRenderer()));
}

void registerPostExportAPIs()
{
    registerPostExportRenderers();

    getAPISchedulingServer->registerAPI("exportPostVariableToText",
                                         &exportPostVariableToTextAPI,
                                         "Export post-processing variable to text file");
}

void unregisterPostExportAPIs()
{
    getAPISchedulingServer->unregisterAPI("exportPostVariableToText");
}
