#include "XiaoMaiV2SmokeRunner.h"

#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxMainWindow.h"
#include "XiaoMai/MxXiaoMaiChatPanel.h"
#include "XiaoMai/MxXiaoMaiConfigDialog.h"
#include "XiaoMai/MxXiaoMaiHitlCards.h"
#include "XiaoMai/MxXiaoMaiLlmClient.h"
#include "XiaoMai/MxXiaoMaiMcpBridge.h"
#include "XiaoMai/MxXiaoMaiSessionStore.h"
#include "XiaoMai/MxXiaoMaiToolEngine.h"
#include "XiaoMai/MxXiaoMaiUndoAndAudit.h"
#include "XiaoMai/MxXiaoMaiVerifier.h"
#include "XiaoMai/MxXiaoMaiWorkbench.h"
#include "XiaoMai/MxXiaoMaiWorkflowState.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

#include <atomic>
#include <cmath>
#include <future>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace MxTests
{
    namespace
    {
        struct RawHttpResp
        {
            int status = 0;
            QByteArray body;
        };

        RawHttpResp sendLoopbackHttp(uint16_t port,
                                     const QByteArray& method,
                                     const QByteArray& path,
                                     const QString& bearerToken,
                                     const QByteArray& jsonBody = QByteArray(),
                                     bool autoApprove = false)
        {
            RawHttpResp out;
#ifdef _WIN32
            SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (s == INVALID_SOCKET) return out;
            DWORD toMs = 8000;
            ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&toMs), sizeof(toMs));
            ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&toMs), sizeof(toMs));

            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
            addr.sin_port = ::htons(port);
            if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR)
            {
                ::closesocket(s);
                return out;
            }

            QByteArray req = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
            if (!bearerToken.isEmpty())
                req += "Authorization: Bearer " + bearerToken.toUtf8() + "\r\n";
            if (autoApprove)
                req += "X-MxSim-AutoApprove: 1\r\n";
            if (!jsonBody.isEmpty())
            {
                req += "Content-Type: application/json\r\n";
                req += "Content-Length: " + QByteArray::number(jsonBody.size()) + "\r\n";
            }
            req += "Connection: close\r\n\r\n";
            req += jsonBody;

            int sent = 0;
            while (sent < req.size())
            {
                const int n = ::send(s, req.constData() + sent, req.size() - sent, 0);
                if (n <= 0) break;
                sent += n;
            }

            QByteArray raw;
            char buf[4096];
            for (;;)
            {
                const int n = ::recv(s, buf, sizeof(buf), 0);
                if (n <= 0) break;
                raw.append(buf, n);
            }
            ::closesocket(s);

            const int sep = raw.indexOf("\r\n\r\n");
            if (sep > 0)
            {
                const QByteArray firstLine = raw.left(raw.indexOf("\r\n"));
                const auto parts = firstLine.split(' ');
                if (parts.size() >= 2) out.status = parts[1].toInt();
                out.body = raw.mid(sep + 4);
            }
#else
            Q_UNUSED(port); Q_UNUSED(method); Q_UNUSED(path); Q_UNUSED(bearerToken); Q_UNUSED(jsonBody); Q_UNUSED(autoApprove);
#endif
            return out;
        }

        // 在后台线程发请求的同时持续泵动 Qt 主事件循环，避免与主线程 BlockingQueuedConnection 死锁
        RawHttpResp sendLoopbackHttpPumpingQt(uint16_t port,
                                              const QByteArray& method,
                                              const QByteArray& path,
                                              const QString& bearerToken,
                                              const QByteArray& jsonBody = QByteArray(),
                                              bool autoApprove = false)
        {
            auto fut = std::async(std::launch::async, [=] {
                return sendLoopbackHttp(port, method, path, bearerToken, jsonBody, autoApprove);
            });
            while (fut.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready)
                QApplication::processEvents();
            return fut.get();
        }
    } // namespace

    int runXiaoMaiV2SmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        QDir outDir(outputDirPath);
        outDir.mkpath(QStringLiteral("."));

        // 使用独立临时沙箱目录隔离多配置与多会话读写，绝不污染本机真实用户配置与历史对话
        QTemporaryDir sandboxStorageDir;
        struct StorageRootGuard
        {
            ~StorageRootGuard() { MxXiaoMai::LlmConfigStore::setStorageRootForTesting(QString()); }
        } storageGuard;
        if (sandboxStorageDir.isValid())
        {
            MxXiaoMai::LlmConfigStore::setStorageRootForTesting(sandboxStorageDir.path());
            if (auto* xmInit = window.xiaoMaiWorkbench())
                xmInit->reloadFromStorageForTesting();
        }

        window.setSnapshotCanvasSize(1920, 1080);
        window.switchUiTheme(0);

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        QTimer modalGuard;
        QObject::connect(&modalGuard, &QTimer::timeout, &window, [&reportLines] {
            if (QWidget* mw = QApplication::activeModalWidget())
            {
                if (mw->property("mxAsyncProgressDialog").toBool())
                    return;
                reportLines.push_back(QStringLiteral("[MODAL_AUTO_DISMISSED] %1").arg(mw->windowTitle()));
                mw->close();
            }
        });
        modalGuard.start(50);

        auto check = [&](const QString& name, bool ok, const QString& detail) {
            if (ok) ++passCount; else ++failCount;
            reportLines.push_back(QStringLiteral("[%1] %2 — %3")
                .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name, detail));
        };

        auto* xm = window.xiaoMaiWorkbench();
        auto* te = xm ? xm->toolEngine() : nullptr;
        auto* wb = window.motionWorkbench();
        check(QStringLiteral("Init.SubsystemsReady"), xm && te && wb,
              QStringLiteral("XiaoMai=%1, ToolEngine=%2, MotionWorkbench=%3").arg(xm != nullptr).arg(te != nullptr).arg(wb != nullptr));
        if (!xm || !te || !wb)
            return 1;

        xm->showDockedCopilot(0);
        QApplication::processEvents();

        // =====================================================================
        // Phase A: 54 工具、默认静默 MCP Server、发现文件、401 鉴权、分层 Undo、脱敏与语义查询
        // =====================================================================
        check(QStringLiteral("PhaseA.ToolCount54"), te->toolCount() == 54,
              QStringLiteral("已注册工具总数=%1 (期望 54)").arg(te->toolCount()));

        auto* mcp = xm->mcpBridge();
        const bool mcpRunning = mcp && mcp->isRunning() && mcp->port() > 0;
        const bool discExists = mcpRunning && QFileInfo::exists(mcp->discoveryFilePath());
        QJsonObject discObj;
        if (discExists)
        {
            QFile f(mcp->discoveryFilePath());
            if (f.open(QIODevice::ReadOnly))
                discObj = QJsonDocument::fromJson(f.readAll()).object();
        }
        check(QStringLiteral("PhaseA.McpSilentDiscovery"),
              mcpRunning && discExists && discObj.value(QStringLiteral("port")).toInt() == mcp->port() &&
              discObj.value(QStringLiteral("tool_count")).toInt() == 54,
              QStringLiteral("endpoint=%1, discovery=%2").arg(mcp ? mcp->endpointUrl() : QString(), mcp ? mcp->discoveryFilePath() : QString()));

        if (mcpRunning)
        {
            const RawHttpResp unauth = sendLoopbackHttpPumpingQt(mcp->port(), "GET", "/health", QString());
            check(QStringLiteral("PhaseA.McpAuth401"), unauth.status == 401,
                  QStringLiteral("无 Token 访问 /health 返回 HTTP %1").arg(unauth.status));

            const RawHttpResp healthOk = sendLoopbackHttpPumpingQt(mcp->port(), "GET", "/health", mcp->bearerToken());
            check(QStringLiteral("PhaseA.McpHealth200"), healthOk.status == 200,
                  QStringLiteral("合法 Bearer Token 访问 /health 返回 HTTP %1").arg(healthOk.status));

            const QByteArray listReq = QByteArrayLiteral("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{}}");
            const RawHttpResp listResp = sendLoopbackHttpPumpingQt(mcp->port(), "POST", "/mcp", mcp->bearerToken(), listReq);
            const QJsonArray mcpTools = QJsonDocument::fromJson(listResp.body).object()
                .value(QStringLiteral("result")).toObject().value(QStringLiteral("tools")).toArray();
            check(QStringLiteral("PhaseA.McpToolsList54"), listResp.status == 200 && mcpTools.size() == 54,
                  QStringLiteral("MCP tools/list 返回 %1 项工具").arg(mcpTools.size()));

            const QByteArray l0Req = QByteArrayLiteral("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"geo_get_workspace_summary\",\"arguments\":{}}}");
            const RawHttpResp l0Resp = sendLoopbackHttpPumpingQt(mcp->port(), "POST", "/mcp", mcp->bearerToken(), l0Req);
            const bool l0Ok = QJsonDocument::fromJson(l0Resp.body).object().value(QStringLiteral("result")).toObject().value(QStringLiteral("ok")).toBool();
            check(QStringLiteral("PhaseA.McpCallL0"), l0Resp.status == 200 && l0Ok, QStringLiteral("MCP L0 工具调用成功"));

            // L2 无自动授权时必须拦截
            xm->setMcpAutoApproveForTesting(false);
            const QByteArray l2Req = QByteArrayLiteral("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"motion_delete_entity\",\"arguments\":{\"collection\":\"bodies\",\"id\":999}}}");
            const RawHttpResp l2Blocked = sendLoopbackHttpPumpingQt(mcp->port(), "POST", "/mcp", mcp->bearerToken(), l2Req, false);
            const bool reqConfirm = QJsonDocument::fromJson(l2Blocked.body).object()
                .value(QStringLiteral("result")).toObject().value(QStringLiteral("requiresUserConfirmation")).toBool();
            check(QStringLiteral("PhaseA.McpL2GateBlocked"), l2Blocked.status == 200 && reqConfirm,
                  QStringLiteral("未授权 L2 工具被安全门禁拦截 requiresUserConfirmation=%1").arg(reqConfirm));
            MxXiaoMai::MxXiaoMaiHitlCards::clearProposalHighlight(&window);
        }

        // 加载四杆/行星标杆以验证语义特征查询与脱敏映射
        te->executeTool(QStringLiteral("workspace_reset_or_showcase"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("PlanetaryGearbox")}});
        const QJsonObject semRes = te->executeTool(QStringLiteral("geo_query_semantic_features"),
                                                   QJsonObject{{QStringLiteral("queryType"), QStringLiteral("coaxial_holes")}});
        const int coaxialCount = semRes.value(QStringLiteral("data")).toObject().value(QStringLiteral("count")).toInt();
        check(QStringLiteral("PhaseA.SemanticCoaxialHoles"),
              semRes.value(QStringLiteral("ok")).toBool() && coaxialCount > 0,
              QStringLiteral("PlanetaryGearbox 同轴孔语义查询命中 %1 对候选副").arg(coaxialCount));

        // 云端脱敏双向映射测试
        MxXiaoMai::AnonymizationMapper anon;
        anon.buildFromWorkspace(&window);
        const QJsonObject partsList = te->executeTool(QStringLiteral("geo_list_parts"), QJsonObject());
        const QString firstRealName = partsList.value(QStringLiteral("data")).toArray().first().toObject().value(QStringLiteral("name")).toString();
        const QString sampleMsg = QStringLiteral("检查零件 %1 位于 E:\\secret\\cad\\gear.step").arg(firstRealName);
        const QString masked = anon.anonymizeText(sampleMsg);
        const QString restored = anon.deanonymizeText(masked);
        check(QStringLiteral("PhaseA.CloudAnonymization"),
              !masked.contains(firstRealName) && !masked.contains(QStringLiteral("E:\\secret\\")) && restored.contains(firstRealName),
              QStringLiteral("原文=%1 -> 脱敏=%2 -> 还原含原名=%3").arg(firstRealName, masked, restored.contains(firstRealName) ? QStringLiteral("true") : QStringLiteral("false")));

        // 分层多步 Undo 压测（10 次轻量多体改参 + 2 次重度几何新建）
        te->clearSnapshot();
        te->executeTool(QStringLiteral("workspace_reset_or_showcase"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("FourBarLinkage")}});
        // 从 CAD 装配一键建立运动体、约束关节与驱动，形成完整可求解 MBD 基线
        te->executeTool(QStringLiteral("motion_auto_build_from_cad"), QJsonObject{
            {QStringLiteral("groupBySubAssembly"), false},
            {QStringLiteral("autoCoaxialJoints"), false}
        });
        QVector<int> bodyIds;
        for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
            bodyIds.push_back(bv.toObject().value(QStringLiteral("id")).toInt(-1));
        if (bodyIds.size() >= 3)
        {
            // 固定机架底座，建立 2 个旋转副与 1 个曲柄驱动
            te->executeTool(QStringLiteral("motion_set_param"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("bodies")},
                {QStringLiteral("id"), bodyIds[0]},
                {QStringLiteral("field"), QStringLiteral("isFixed")},
                {QStringLiteral("value"), true}
            });
            te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("J_Base_Crank")},
                    {QStringLiteral("actionBodyId"), bodyIds[1]},
                    {QStringLiteral("baseBodyId"), bodyIds[0]},
                    {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 12.0}},
                    {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            });
            te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("J_Base_Rocker")},
                    {QStringLiteral("actionBodyId"), bodyIds[2]},
                    {QStringLiteral("baseBodyId"), bodyIds[0]},
                    {QStringLiteral("origin"), QJsonArray{135.0, 0.0, 12.0}},
                    {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            });
            const int j0 = wb->motionDocument().collection(QStringLiteral("joints")).first().toObject().value(QStringLiteral("id")).toInt(0);
            te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("drives")},
                {QStringLiteral("subType"), QStringLiteral("Velocity")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("Drive_Crank")},
                    {QStringLiteral("targetJointId"), j0},
                    {QStringLiteral("expression"), QStringLiteral("STEP(time, 0.0, 0.0, 0.2, 180.0)")}
                }}
            });
        }
        te->clearSnapshot(); // 以完整 FourBarLinkage MBD 机构为干净基线
        const int basePartCount = window.assemblyDocument().totalLeafInstanceCount();
        int movingBodyId = -1;
        double origMass = 1.0;
        for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
        {
            const auto bo = bv.toObject();
            if (!bo.value(QStringLiteral("isFixed")).toBool(false))
            {
                movingBodyId = bo.value(QStringLiteral("id")).toInt(-1);
                origMass = bo.value(QStringLiteral("mass")).toDouble(1.0);
                break;
            }
        }
        bool mut = false;
        for (int k = 1; k <= 10; ++k)
        {
            te->executeTool(QStringLiteral("motion_set_param"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("bodies")},
                {QStringLiteral("id"), movingBodyId},
                {QStringLiteral("field"), QStringLiteral("mass")},
                {QStringLiteral("value"), origMass + 0.1 * k}
            }, &mut);
        }
        te->executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{
            {QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 20.0}, {QStringLiteral("p2"), 20.0}, {QStringLiteral("p3"), 20.0},
            {QStringLiteral("name"), QStringLiteral("TempBoxA")}
        }, &mut);
        te->executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{
            {QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 15.0}, {QStringLiteral("p2"), 15.0}, {QStringLiteral("p3"), 15.0},
            {QStringLiteral("name"), QStringLiteral("TempBoxB")}
        }, &mut);
        xm->syncScriptDrawerUi();

        const auto& ua = te->undoAudit();
        const bool tieredCountsOk = (ua.motionOnlyDepth() == 10 && ua.fullWorkspaceDepth() == 2 &&
                                     ua.totalEstimatedBytes() < MxXiaoMai::MxXiaoMaiUndoAndAudit::kMaxTotalMemoryBytes);
        check(QStringLiteral("PhaseA.TieredUndoBudget"), tieredCountsOk,
              QStringLiteral("MotionOnly=%1, FullWorkspace=%2, EstBytes=%3")
                  .arg(ua.motionOnlyDepth()).arg(ua.fullWorkspaceDepth()).arg(static_cast<qulonglong>(ua.totalEstimatedBytes())));

        // 连续撤销 2 次重度几何 + 10 次轻量改参，验证恢复到原始质量与原始零件数
        for (int u = 0; u < 12; ++u)
            te->undoLastWorkspaceSnapshot();
        xm->syncScriptDrawerUi();
        const double restoredMass = wb->motionDocument().entity(QStringLiteral("bodies"), movingBodyId).value(QStringLiteral("mass")).toDouble(-1.0);
        const int restoredParts = window.assemblyDocument().totalLeafInstanceCount();
        check(QStringLiteral("PhaseA.TieredUndoZeroResidue"),
              std::abs(restoredMass - origMass) < 1.0e-6 && restoredParts == basePartCount && !te->hasUndoSnapshot(),
              QStringLiteral("恢复质量=%1 (原 %2), 恢复零件数=%3 (原 %4)").arg(restoredMass).arg(origMass).arg(restoredParts).arg(basePartCount));

        // =====================================================================
        // Phase B & Phase D (BM-01 ~ BM-04): Gate A~D 100% 埋雷拦截 + 一键修复 + 求解诊断树
        // =====================================================================
        // 埋入 5 类典型工程雷：零质量(Gate A)、悬空体(Gate B)、偏心运动副(Gate C)、初始穿透+过刚接触(Gate D)、非平滑阶跃驱动(Gate D)
        te->executeTool(QStringLiteral("motion_set_param"), QJsonObject{
            {QStringLiteral("collection"), QStringLiteral("bodies")},
            {QStringLiteral("id"), movingBodyId},
            {QStringLiteral("field"), QStringLiteral("mass")},
            {QStringLiteral("value"), 0.0}
        });
        const QJsonObject addFloat = te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
            {QStringLiteral("collection"), QStringLiteral("bodies")},
            {QStringLiteral("data"), QJsonObject{
                {QStringLiteral("name"), QStringLiteral("悬空传感器支架")},
                {QStringLiteral("isFixed"), false},
                {QStringLiteral("mass"), 0.5}
            }}
        });
        Q_UNUSED(addFloat);

        int firstJointId = wb->motionDocument().collection(QStringLiteral("joints")).first().toObject().value(QStringLiteral("id")).toInt(0);
        te->executeTool(QStringLiteral("motion_set_param"), QJsonObject{
            {QStringLiteral("collection"), QStringLiteral("joints")},
            {QStringLiteral("id"), firstJointId},
            {QStringLiteral("field"), QStringLiteral("markerOffsetMm")},
            {QStringLiteral("value"), 1.45}
        });

        int firstDriveId = wb->motionDocument().collection(QStringLiteral("drives")).first().toObject().value(QStringLiteral("id")).toInt(0);
        te->executeTool(QStringLiteral("motion_set_param"), QJsonObject{
            {QStringLiteral("collection"), QStringLiteral("drives")},
            {QStringLiteral("id"), firstDriveId},
            {QStringLiteral("field"), QStringLiteral("expression")},
            {QStringLiteral("value"), QStringLiteral("heaviside(time)*180.0")}
        });

        const QJsonObject addContact = te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
            {QStringLiteral("collection"), QStringLiteral("contacts")},
            {QStringLiteral("data"), QJsonObject{
                {QStringLiteral("name"), QStringLiteral("BM03_限位接触")},
                {QStringLiteral("stiffness"), 1.0e6},
                {QStringLiteral("initialPenetrationMm"), 0.50}
            }}
        });
        Q_UNUSED(addContact);

        const MxXiaoMai::AuditReport trapAudit = xm->runGateAuditAndShowCard(-1);
        QSet<QString> caughtCodes;
        for (const auto& iss : trapAudit.issues) caughtCodes.insert(iss.code);
        const bool all4GatesCaught = !trapAudit.passed && !trapAudit.icConverged &&
            caughtCodes.contains(QStringLiteral("GATE_A_ZERO_MASS")) &&
            caughtCodes.contains(QStringLiteral("GATE_B_FLOATING_BODY")) &&
            caughtCodes.contains(QStringLiteral("GATE_C_MARKER_MISALIGNED")) &&
            caughtCodes.contains(QStringLiteral("GATE_D_INITIAL_PENETRATION")) &&
            caughtCodes.contains(QStringLiteral("GATE_D_DISCONTINUOUS_MOTION"));
        check(QStringLiteral("PhaseB.GateAD100PercentTrapIntercept"), all4GatesCaught,
              QStringLiteral("拦截编码=%1").arg(QStringList(caughtCodes.begin(), caughtCodes.end()).join(QStringLiteral(", "))));

        // BM-03 求解故障诊断树验证
        const MxXiaoMai::SolverDiagnosticReport diagRep = xm->showDiagnosticCardForError(
            QStringLiteral("Max corrector iterations exceeded; contact penetration jump 0.002 -> 0.18 mm; step size collapsed"), 0);
        check(QStringLiteral("PhaseB.DiagnosticTreeContactSpike"),
              diagRep.rootCauseId == QLatin1String("CONTACT_STIFFNESS_SPIKE") && !diagRep.repairOptions.isEmpty(),
              QStringLiteral("rootCause=%1, repairOptions=%2").arg(diagRep.rootCauseId).arg(diagRep.repairOptions.size()));

        // 一键执行全部门禁自动修复后重检 Gate A~D
        for (const auto& iss : trapAudit.issues)
        {
            if (!iss.autoFix.isEmpty())
                te->executeTool(QStringLiteral("motion_apply_audit_fix"), iss.autoFix);
        }
        const MxXiaoMai::AuditReport cleanAudit = xm->runGateAuditAndShowCard(-1);
        check(QStringLiteral("PhaseB.AutoFixAllGatesPass"),
              cleanAudit.passed && cleanAudit.icConverged && cleanAudit.errorCount == 0,
              QStringLiteral("修复后 passed=%1, icConverged=%2, errors=%3").arg(cleanAudit.passed).arg(cleanAudit.icConverged).arg(cleanAudit.errorCount));

        // BM-01 / BM-04 清理接触对并执行真实动力学求解 + 通道极值提取
        const auto curContacts = wb->motionDocument().collection(QStringLiteral("contacts"));
        for (const auto& cv : curContacts)
            te->executeTool(QStringLiteral("motion_delete_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("contacts")},
                {QStringLiteral("id"), cv.toObject().value(QStringLiteral("id")).toInt()}
            });
        const QJsonObject solveRes = te->executeTool(QStringLiteral("motion_solve"), QJsonObject{
            {QStringLiteral("scenarioId"), 0},
            {QStringLiteral("endTime"), 0.5},
            {QStringLiteral("stepSize"), 0.01}
        });
        const int solvedFrames = solveRes.value(QStringLiteral("data")).toObject().value(QStringLiteral("frames")).toInt();
        check(QStringLiteral("PhaseD.BM01_BM04_DynamicSolve"),
              solveRes.value(QStringLiteral("ok")).toBool() && solvedFrames >= 20,
              QStringLiteral("FourBarLinkage 平滑驱动求解完成，frames=%1").arg(solvedFrames));

        // BM-02 闭链四杆刚体转柔性体（AutoFlex）
        const QJsonObject flexRes = te->executeTool(QStringLiteral("motion_convert_rigid_to_flex"), QJsonObject{
            {QStringLiteral("bodyId"), movingBodyId},
            {QStringLiteral("modeCount"), 6},
            {QStringLiteral("extractModesNow"), false}
        });
        check(QStringLiteral("PhaseD.BM02_RigidToFlex"),
              flexRes.value(QStringLiteral("ok")).toBool() &&
              flexRes.value(QStringLiteral("data")).toObject().value(QStringLiteral("tetCount")).toInt() > 0,
              QStringLiteral("tetCount=%1").arg(flexRes.value(QStringLiteral("data")).toObject().value(QStringLiteral("tetCount")).toInt()));

        // =====================================================================
        // Full-Coverage Acceptance: 多体高阶能力全覆盖验证（当前已求解的四杆机构上下文）
        // =====================================================================
        {
            // 1) 实体生命周期、全局油液、批量接触及扩展集合（softStops / tensionCables / controlInputs）
            const QJsonObject rFluid = te->executeTool(QStringLiteral("motion_entity_lifecycle"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("SetHydraulicFluid")},
                {QStringLiteral("fluid"), QJsonObject{{QStringLiteral("bulkModulus"), 1550.0}, {QStringLiteral("supplyPressure"), 25.0}}}
            });
            const QJsonObject rFluidGet = te->executeTool(QStringLiteral("motion_entity_lifecycle"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("GetHydraulicFluid")}
            });
            const QJsonObject rStop = te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{{QStringLiteral("collection"), QStringLiteral("softStops")}});
            const QJsonObject rCab  = te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{{QStringLiteral("collection"), QStringLiteral("tensionCables")}});
            const QJsonObject rCin  = te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{{QStringLiteral("collection"), QStringLiteral("controlInputs")}});
            const int stopId = rStop.value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt(-1);
            const QJsonObject rRen  = te->executeTool(QStringLiteral("motion_entity_lifecycle"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("Rename")}, {QStringLiteral("collection"), QStringLiteral("softStops")},
                {QStringLiteral("id"), stopId}, {QStringLiteral("newName"), QStringLiteral("限位止挡_A")}
            });
            const QJsonObject rCln  = te->executeTool(QStringLiteral("motion_entity_lifecycle"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("Clone")}, {QStringLiteral("collection"), QStringLiteral("softStops")}, {QStringLiteral("id"), stopId}
            });
            const bool lifeOk = rFluid.value(QStringLiteral("ok")).toBool() &&
                                std::abs(rFluidGet.value(QStringLiteral("data")).toObject().value(QStringLiteral("bulkModulus")).toDouble() - 1550.0) < 1e-3 &&
                                rStop.value(QStringLiteral("ok")).toBool() && rCab.value(QStringLiteral("ok")).toBool() &&
                                rCin.value(QStringLiteral("ok")).toBool() && rRen.value(QStringLiteral("ok")).toBool() &&
                                rCln.value(QStringLiteral("ok")).toBool();
            check(QStringLiteral("FullCov.MotionLifecycleAndCollections"), lifeOk,
                  QStringLiteral("油液=1550 MPa, softStops/tensionCables/controlInputs 增改克隆全部成功"));

            // 清理临时止挡/绳索以免影响后续求解
            for (const QString& col : {QStringLiteral("softStops"), QStringLiteral("tensionCables"), QStringLiteral("controlInputs")})
            {
                for (const auto& iv : wb->motionDocument().collection(col))
                    te->executeTool(QStringLiteral("motion_delete_entity"), QJsonObject{{QStringLiteral("collection"), col}, {QStringLiteral("id"), iv.toObject().value(QStringLiteral("id")).toInt()}});
            }

            // 2) 动态间隙扫描 + FFT 频谱 + 动画控制与高清截图 + 柔性模态检查 + 全格式 FEA/模型/FMI 导出
            const QJsonObject rClear = te->executeTool(QStringLiteral("motion_dynamic_clearance_scan"), QJsonObject{
                {QStringLiteral("frameStride"), 4}, {QStringLiteral("showOverlay"), false}
            });
            const QJsonObject rFft = te->executeTool(QStringLiteral("motion_strain_gauge_and_fft"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ChannelFftSpectrum")},
                {QStringLiteral("channelQuery"), QStringLiteral("Position")},
                {QStringLiteral("topPeaks"), 4}
            });
            const QJsonObject rAnim = te->executeTool(QStringLiteral("motion_animation_and_media"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("SeekFrame")}, {QStringLiteral("frameIndex"), 10}
            });
            const QJsonObject rPng = te->executeTool(QStringLiteral("motion_animation_and_media"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("CaptureViewportPng")},
                {QStringLiteral("filePath"), outDir.filePath(QStringLiteral("fullcov_vp.png"))}
            });
            const QJsonObject rLin = te->executeTool(QStringLiteral("motion_linearization_and_frf"), QJsonObject{});
            const QJsonObject rCdb = te->executeTool(QStringLiteral("motion_flex_and_fea_io"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ExportLoadsAllFormats")},
                {QStringLiteral("format"), QStringLiteral("cdb")},
                {QStringLiteral("filePath"), outDir.filePath(QStringLiteral("fullcov_loads.cdb"))}
            });
            const QJsonObject rBdf = te->executeTool(QStringLiteral("motion_flex_and_fea_io"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ExportLoadsAllFormats")},
                {QStringLiteral("format"), QStringLiteral("bdf")},
                {QStringLiteral("filePath"), outDir.filePath(QStringLiteral("fullcov_loads.bdf"))}
            });
            const QJsonObject rMod = te->executeTool(QStringLiteral("motion_archive_and_cosim_io"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ExportModel")},
                {QStringLiteral("filePath"), outDir.filePath(QStringLiteral("fullcov_model.json"))}
            });
            const QJsonObject rFmi = te->executeTool(QStringLiteral("motion_archive_and_cosim_io"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ExportFmiSimulink")},
                {QStringLiteral("filePath"), outDir.filePath(QStringLiteral("fullcov_fmi_bundle"))}
            });
            const bool postIoOk = rClear.value(QStringLiteral("ok")).toBool() &&
                                  rFft.value(QStringLiteral("ok")).toBool() &&
                                  rAnim.value(QStringLiteral("ok")).toBool() &&
                                  rPng.value(QStringLiteral("ok")).toBool() &&
                                  rCdb.value(QStringLiteral("ok")).toBool() &&
                                  rBdf.value(QStringLiteral("ok")).toBool() &&
                                  rMod.value(QStringLiteral("ok")).toBool() &&
                                  rFmi.value(QStringLiteral("ok")).toBool();
            check(QStringLiteral("FullCov.MotionPostClearanceFftAndIo"), postIoOk,
                  QStringLiteral("Clearance=%1, FFT=%2, LinOk=%3(states=%4), CDB/BDF/Model/FMI=%5")
                      .arg(rClear.value(QStringLiteral("ok")).toBool())
                      .arg(rFft.value(QStringLiteral("ok")).toBool())
                      .arg(rLin.value(QStringLiteral("ok")).toBool())
                      .arg(rLin.value(QStringLiteral("data")).toObject().value(QStringLiteral("stateCount")).toInt())
                      .arg(rCdb.value(QStringLiteral("ok")).toBool() && rBdf.value(QStringLiteral("ok")).toBool() && rFmi.value(QStringLiteral("ok")).toBool()));

            // 3) 多工况批算 + 灵敏度分析 + 自动设计优化
            const QJsonObject rBatch = te->executeTool(QStringLiteral("motion_batch_scenarios"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("RunBatchSolve")},
                {QStringLiteral("metricQuery"), QStringLiteral("Position")}
            });
            const QJsonObject rSens = te->executeTool(QStringLiteral("motion_doe_and_optimize"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("SensitivityAnalysis")},
                {QStringLiteral("metricQuery"), QStringLiteral("Position")},
                {QStringLiteral("variables"), QJsonArray{QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("bodies")},
                    {QStringLiteral("id"), movingBodyId},
                    {QStringLiteral("field"), QStringLiteral("mass")},
                    {QStringLiteral("min"), 0.1}, {QStringLiteral("max"), 0.5}
                }}}
            });
            const QJsonObject rOpt = te->executeTool(QStringLiteral("motion_doe_and_optimize"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("OptimizeDesign")},
                {QStringLiteral("metricQuery"), QStringLiteral("Position")},
                {QStringLiteral("maxEvals"), 4},
                {QStringLiteral("variables"), QJsonArray{QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("bodies")},
                    {QStringLiteral("id"), movingBodyId},
                    {QStringLiteral("field"), QStringLiteral("mass")},
                    {QStringLiteral("min"), 0.1}, {QStringLiteral("max"), 0.5}
                }}}
            });
            check(QStringLiteral("FullCov.MotionBatchSensAndOptimize"),
                  rBatch.value(QStringLiteral("ok")).toBool() &&
                  rSens.value(QStringLiteral("ok")).toBool() &&
                  rOpt.value(QStringLiteral("ok")).toBool(),
                  QStringLiteral("BatchSolved=%1, SensVars=%2, OptEvals=%3")
                      .arg(rBatch.value(QStringLiteral("data")).toObject().value(QStringLiteral("solvedCount")).toInt())
                      .arg(rSens.value(QStringLiteral("data")).toObject().value(QStringLiteral("sensitivities")).toArray().size())
                      .arg(rOpt.value(QStringLiteral("data")).toObject().value(QStringLiteral("evaluations")).toInt()));
        }

        // 4) 高阶几何 + 草图显式约束 + 放样 + 同步建模 + 装配配合 + 网格局部加密 + 齿轮模板（隔离验证后恢复四杆快照）
        {
            const auto savedDocSnap    = window.assemblyDocument().captureSnapshot();
            const auto savedMotionBytes = wb->serializeModel(1);
            const auto savedInstMeshes = window.instanceMeshes();
            const auto savedMeshes     = window.prototypeMeshes();
            const auto savedExclNodes  = window.protoMeshExcludedNodes();

            te->executeTool(QStringLiteral("workspace_reset_or_showcase"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("Empty")}});
            const QJsonObject rAxis = te->executeTool(QStringLiteral("geo_create_datum"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("DatumAxis")}, {QStringLiteral("method"), QStringLiteral("PointAndDirection")},
                {QStringLiteral("p1"), QJsonArray{0, 0, 0}}, {QStringLiteral("n1OrP2"), QJsonArray{0, 0, 1}}, {QStringLiteral("name"), QStringLiteral("中心轴")}
            });
            const QJsonObject rCsys = te->executeTool(QStringLiteral("geo_create_datum"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("DatumCsys")}, {QStringLiteral("p1"), QJsonArray{10, 0, 0}},
                {QStringLiteral("n1OrP2"), QJsonArray{1, 0, 0}}, {QStringLiteral("n2OrDir"), QJsonArray{0, 0, 1}}
            });
            const QJsonObject rBox = te->executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 60.0}, {QStringLiteral("p2"), 40.0}, {QStringLiteral("p3"), 20.0},
                {QStringLiteral("name"), QStringLiteral("高阶测试块")}
            });
            const int boxId = rBox.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();
            const QJsonObject rTopo = te->executeTool(QStringLiteral("geo_edit_or_delete_part"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ListTopology")}, {QStringLiteral("nodeId"), boxId}
            });
            const QJsonObject rReparam = te->executeTool(QStringLiteral("geo_edit_or_delete_part"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("UpdatePrimitive")}, {QStringLiteral("nodeId"), boxId}, {QStringLiteral("p1"), 80.0}
            });
            const QJsonObject rDraft = te->executeTool(QStringLiteral("geo_advanced_detail_feature"), QJsonObject{
                {QStringLiteral("feature"), QStringLiteral("DraftFaces")}, {QStringLiteral("nodeId"), boxId}, {QStringLiteral("dist2OrAngle"), 2.5}
            });
            const QJsonObject rPull = te->executeTool(QStringLiteral("geo_sync_direct_modeling"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("PullFace")}, {QStringLiteral("nodeId"), boxId}, {QStringLiteral("distanceMm"), 4.0}
            });
            const QJsonObject rHeal = te->executeTool(QStringLiteral("geo_edit_or_delete_part"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("HealAndSew")}, {QStringLiteral("nodeId"), boxId}
            });
            const QJsonObject rSplit = te->executeTool(QStringLiteral("geo_edit_or_delete_part"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("SplitBody")}, {QStringLiteral("nodeId"), boxId},
                {QStringLiteral("planeOrigin"), QJsonArray{0, 0, 10}}, {QStringLiteral("planeNormal"), QJsonArray{0, 0, 1}}
            });
            // 放样 + 显式草图约束 + 圆柱螺纹 + 网格局部加密光顺 + 装配配合
            const QJsonObject rSk0 = te->executeTool(QStringLiteral("sketch_create_2d_profile"), QJsonObject{
                {QStringLiteral("plane"), QStringLiteral("XY")}, {QStringLiteral("offsetMm"), 0.0},
                {QStringLiteral("circles"), QJsonArray{QJsonObject{{QStringLiteral("cx"), 0}, {QStringLiteral("cy"), 0}, {QStringLiteral("radius"), 16}}}}
            });
            const QJsonObject rSk1 = te->executeTool(QStringLiteral("sketch_create_2d_profile"), QJsonObject{
                {QStringLiteral("plane"), QStringLiteral("XY")}, {QStringLiteral("offsetMm"), 30.0},
                {QStringLiteral("circles"), QJsonArray{QJsonObject{{QStringLiteral("cx"), 0}, {QStringLiteral("cy"), 0}, {QStringLiteral("radius"), 10}}}}
            });
            const int sk0 = rSk0.value(QStringLiteral("data")).toObject().value(QStringLiteral("sketchIndex")).toInt(0);
            const int sk1 = rSk1.value(QStringLiteral("data")).toObject().value(QStringLiteral("sketchIndex")).toInt(1);
            const QJsonObject rLoft = te->executeTool(QStringLiteral("geo_sweep_and_loft"), QJsonObject{
                {QStringLiteral("mode"), QStringLiteral("LoftSections")}, {QStringLiteral("sketchIndices"), QJsonArray{sk0, sk1}}
            });
            const QJsonObject rSkList = te->executeTool(QStringLiteral("sketch_edit_and_constrain"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ListSketches")}
            });
            const QJsonObject rSkOff = te->executeTool(QStringLiteral("sketch_edit_and_constrain"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("Offset")}, {QStringLiteral("sketchIndex"), sk0}, {QStringLiteral("value"), 3.0}
            });
            const QJsonObject rCyl = te->executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Cylinder")}, {QStringLiteral("p1"), 6.0}, {QStringLiteral("p2"), 20.0},
                {QStringLiteral("position"), QJsonArray{80, 0, 0}}, {QStringLiteral("name"), QStringLiteral("M12螺栓杆")}
            });
            const int cylId = rCyl.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();
            const QJsonObject rThread = te->executeTool(QStringLiteral("geo_advanced_detail_feature"), QJsonObject{
                {QStringLiteral("feature"), QStringLiteral("Thread")}, {QStringLiteral("nodeId"), cylId}, {QStringLiteral("lengthMm"), 10.0}
            });
            const QJsonObject rMesh = te->executeTool(QStringLiteral("mesh_generate"), QJsonObject{
                {QStringLiteral("nodeId"), cylId}, {QStringLiteral("maxSizeMm"), 5.0}
            });
            const QJsonObject rSmooth = te->executeTool(QStringLiteral("mesh_refine_and_quality"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("QualitySmooth")}, {QStringLiteral("nodeId"), cylId}
            });
            const QJsonObject rTpl = te->executeTool(QStringLiteral("motion_mechanism_templates"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("BuildTemplate")}, {QStringLiteral("template"), QStringLiteral("GearPair")},
                {QStringLiteral("z1"), 18}, {QStringLiteral("z2"), 36}
            });

            QStringList geoFailSteps;
            auto chkStep = [&](const QString& nm, const QJsonObject& r) -> bool {
                if (r.value(QStringLiteral("ok")).toBool()) return true;
                geoFailSteps.push_back(QStringLiteral("%1(%2)").arg(nm, r.value(QStringLiteral("error")).toString()));
                return false;
            };
            bool geoFullOk = true;
            geoFullOk = chkStep(QStringLiteral("Axis"),    rAxis)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Csys"),    rCsys)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Topo"),    rTopo)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Reparam"), rReparam) && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Draft"),   rDraft)   && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Pull"),    rPull)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Heal"),    rHeal)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Split"),   rSplit)   && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Loft"),    rLoft)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("SkList"),  rSkList)  && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("SkOff"),   rSkOff)   && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Thread"),  rThread)  && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Mesh"),    rMesh)    && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Smooth"),  rSmooth)  && geoFullOk;
            geoFullOk = chkStep(QStringLiteral("Tpl"),     rTpl)     && geoFullOk;
            check(QStringLiteral("FullCov.GeoSketchMeshAndTemplate"), geoFullOk,
                  geoFullOk
                      ? QStringLiteral("Datum/Topo/Reparam/Draft/SyncPull/Heal/Split/Loft/SketchOffset/Thread/MeshSmooth/GearPairTemplate 全部真执行通过")
                      : QStringLiteral("失败项: %1").arg(geoFailSteps.join(QStringLiteral("; "))));

            // 恢复四杆机构工作区，确保后续 Phase C 3D 提案高亮与三主题截图完全一致
            window.assemblyDocument().restoreSnapshot(savedDocSnap);
            window.instanceMeshes()         = savedInstMeshes;
            window.prototypeMeshes()        = savedMeshes;
            window.protoMeshExcludedNodes() = savedExclNodes;
            wb->deserializeModel(1, savedMotionBytes);
            MxRender::MxBgfxContext::instance().syncDocumentGpuCache(window.assemblyDocument());
            window.workspaceSession().notifyAllViewsChanged();
        }

        // =====================================================================
        // Phase C: 动态工具裁剪、L0/L1/L2 分级、3D 提案高亮、脚本导出与三主题截图回归
        // =====================================================================
        auto& wf = xm->workflowState();
        wf.setActiveStage(MxXiaoMai::MbdSopStage::Stage3_Audit, false);
        QStringList prunedNames;
        const QJsonArray prunedTools = wf.selectToolSchemasForTurn(te->catalog(), QStringLiteral("体检当前模型"), 3, true, &prunedNames);
        wf.expandDomain(QStringLiteral("几何造型"));
        QStringList expandedNames;
        const QJsonArray expandedTools = wf.selectToolSchemasForTurn(te->catalog(), QStringLiteral("体检当前模型"), 3, true, &expandedNames);
        check(QStringLiteral("PhaseC.DynamicToolPruningAndExpand"),
              prunedTools.size() >= 6 && prunedTools.size() <= 10 && expandedTools.size() > prunedTools.size(),
              QStringLiteral("SOP Stage3 裁剪=%1 项 -> 扩容几何域后=%2 项 (全量 54 项)").arg(prunedTools.size()).arg(expandedTools.size()));

        const bool riskClassOk =
            MxXiaoMai::MxXiaoMaiWorkflowState::classifyToolRisk(QStringLiteral("geo_query_semantic_features")) == MxXiaoMai::ToolRiskLevel::L0_ReadOnly &&
            MxXiaoMai::MxXiaoMaiWorkflowState::classifyToolRisk(QStringLiteral("motion_set_param")) == MxXiaoMai::ToolRiskLevel::L1_LightWrite &&
            MxXiaoMai::MxXiaoMaiWorkflowState::classifyToolRisk(QStringLiteral("motion_solve")) == MxXiaoMai::ToolRiskLevel::L2_HighRiskConfirm;
        check(QStringLiteral("PhaseC.RiskLevelClassification"), riskClassOk, QStringLiteral("L0/L1/L2 风险分类准确"));

        // 触发一个带 3D 视口高亮的 L2 提案卡片 + 展开底部脚本抽屉
        MxXiaoMai::HitlProposal demoProp = MxXiaoMai::MxXiaoMaiHitlCards::buildProposalFromToolCall(
            QStringLiteral("smoke_prop_01"),
            QStringLiteral("motion_add_entity"),
            QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("actionBodyId"), movingBodyId},
                    {QStringLiteral("baseBodyId"), 0},
                    {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 0.0}},
                    {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            });
        xm->showProposalCardInteractive(demoProp, nullptr);
        const bool hlOk = !window.sceneSelection().partSurfaceHighlights.empty() &&
                          window.sceneSelection().featurePreview.showDirectionArrow;
        check(QStringLiteral("PhaseC.Viewport3DProposalHighlight"), hlOk,
              QStringLiteral("高亮零件数=%1, 方向箭头=%2")
                  .arg(window.sceneSelection().partSurfaceHighlights.size())
                  .arg(window.sceneSelection().featurePreview.showDirectionArrow));

        // 导出可复现 Python MCP 宏脚本（BM-05）
        xm->syncScriptDrawerUi();
        if (xm->chatPanel())
            xm->chatPanel()->setScriptDrawerExpanded(true);
        const QString pyScript = te->undoAudit().buildReproduciblePythonScript();
        const QString pyOutPath = outDir.filePath(QStringLiteral("bm05_reproducible_macro.py"));
        {
            QFile pf(pyOutPath);
            if (pf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                pf.write(pyScript.toUtf8());
                pf.close();
            }
        }
        check(QStringLiteral("PhaseD.BM05_ReproducibleScriptExport"),
              QFileInfo::exists(pyOutPath) && pyScript.contains(QStringLiteral("xiaomai.call_tool(")) && pyScript.contains(QStringLiteral("mcp-runtime.json")),
              QStringLiteral("导出脚本长度=%1 字节 -> %2").arg(pyScript.size()).arg(pyOutPath));

        // 三主题截图回归（Light / Dark / EyeCare）
        const struct { int idx; const char* file; } kThemes[] = {
            {0, "01_light_xiaomai_v2.png"},
            {1, "02_dark_xiaomai_v2.png"},
            {2, "03_eyecare_xiaomai_v2.png"}
        };
        int savedShots = 0;
        for (const auto& t : kThemes)
        {
            window.switchUiTheme(t.idx);
            if (xm->chatPanel())
                xm->chatPanel()->rebalanceBubbleWidths();
            for (int p = 0; p < 6; ++p)
            {
                QApplication::processEvents();
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            const QImage shot = window.captureCompositeScreenshot();
            if (t.idx == 0 && xm->chatPanel())
            {
                auto* cp = xm->chatPanel();
                int feedVpH = 0;
                int visibleCardsInVp = 0;
                QScrollArea* feedSa = nullptr;
                for (auto* sa : cp->findChildren<QScrollArea*>())
                {
                    if (sa->verticalScrollBar() && sa->widget() && !sa->widget()->findChildren<QFrame*>(QStringLiteral("mxXmHitlCard")).isEmpty())
                    {
                        feedSa = sa;
                        break;
                    }
                }
                if (feedSa && feedSa->viewport())
                {
                    feedVpH = feedSa->viewport()->height();
                    const int yTop = feedSa->verticalScrollBar()->value();
                    const int yBot = yTop + feedVpH;
                    for (auto* f : feedSa->widget()->findChildren<QFrame*>())
                    {
                        const QString on = f->objectName();
                        if (on == QLatin1String("mxXmHitlCard") || on == QLatin1String("mxXmAuditCard") || on == QLatin1String("mxXmDiagCard"))
                        {
                            const int fy0 = f->y();
                            const int fy1 = fy0 + f->height();
                            if (f->isVisible() && fy1 > yTop + 10 && fy0 < yBot - 10)
                                ++visibleCardsInVp;
                        }
                    }
                }
                check(QStringLiteral("PhaseC.FeedViewportCardsVisible"),
                      feedVpH >= 140 && visibleCardsInVp >= 1,
                      QStringLiteral("panel=%1x%2, feedVpH=%3, visibleCardsInVp=%4")
                          .arg(cp->width()).arg(cp->height()).arg(feedVpH).arg(visibleCardsInVp));
            }
            const QString shotPath = outDir.filePath(QString::fromLatin1(t.file));
            if (!shot.isNull() && shot.save(shotPath))
                ++savedShots;
        }
        check(QStringLiteral("PhaseC.ThreeThemeScreenshots"), savedShots == 3,
              QStringLiteral("三主题（浅色/深色/护眼）截图成功=%1/3").arg(savedShots));

        // =====================================================================
        // Phase E: 多 AI 配置档管理（含旧版单配置迁移、快切下拉框）与持久化多会话管理验收
        // =====================================================================
        window.switchUiTheme(0);
        {
            // E1. 验证旧版单文件 llm_config.json 自动无损迁移至多配置注册表
            QTemporaryDir legacyDir;
            bool legacyMigOk = false;
            if (legacyDir.isValid())
            {
                const QString legacyCfgPath = QDir(legacyDir.path()).filePath(QStringLiteral("llm_config.json"));
                QFile lf(legacyCfgPath);
                if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    const QJsonObject legacyObj{
                        {QStringLiteral("providerName"), QStringLiteral("LegacyDeepSeek")},
                        {QStringLiteral("baseUrl"),      QStringLiteral("https://api.deepseek.com/v1")},
                        {QStringLiteral("apiKey"),       QStringLiteral("sk-test-legacy-key-123456")},
                        {QStringLiteral("model"),        QStringLiteral("deepseek-reasoner")}
                    };
                    lf.write(QJsonDocument(legacyObj).toJson());
                    lf.close();
                }
                MxXiaoMai::LlmConfigStore::setStorageRootForTesting(legacyDir.path());
                const auto migReg = MxXiaoMai::LlmConfigStore::loadRegistry();
                const auto* migAct = migReg.activeProfile();
                legacyMigOk = (migReg.profiles.size() >= 2) &&
                              (migAct != nullptr) &&
                              (migAct->config.model == QStringLiteral("deepseek-reasoner")) &&
                              (migReg.findProfile(QStringLiteral("builtin_offline_local")) != nullptr);
            }

            // 切回主测试沙箱目录执行多配置增删改查、复制、激活切换与配置窗渲染
            MxXiaoMai::LlmConfigStore::setStorageRootForTesting(sandboxStorageDir.path());
            xm->reloadFromStorageForTesting();

            auto qwenProf = MxXiaoMai::LlmConfigStore::makeProfileFromPreset(
                QStringLiteral("qwen"), QStringLiteral("通义千问主力档"));
            qwenProf.config.apiKey = QStringLiteral("sk-qwen-demo-key");
            const QString qwenId = MxXiaoMai::LlmConfigStore::upsertProfile(qwenProf, false);

            auto vllmProf = MxXiaoMai::LlmConfigStore::makeProfileFromPreset(
                QStringLiteral("vllm"), QStringLiteral("研发内网 Qwen-32B"));
            const QString vllmId = MxXiaoMai::LlmConfigStore::upsertProfile(vllmProf, false);

            const QString dupId = MxXiaoMai::LlmConfigStore::duplicateProfile(qwenId);
            const bool switchVllmOk = xm->switchActiveProfile(vllmId, false) &&
                                      (xm->activeProfileId() == vllmId) &&
                                      (MxXiaoMai::LlmConfigStore::load().model == vllmProf.config.model);
            const bool delDupOk = !dupId.isEmpty() && MxXiaoMai::LlmConfigStore::deleteProfile(dupId);
            const bool switchOfflineOk = xm->switchActiveProfile(QStringLiteral("builtin_offline_local"), true) &&
                                         !MxXiaoMai::LlmConfigStore::load().isConfigured();

            bool comboSyncedOk = false;
            if (xm->chatPanel() && xm->chatPanel()->profileQuickCombo())
            {
                auto* pCmb = xm->chatPanel()->profileQuickCombo();
                comboSyncedOk = (pCmb->count() >= 4) &&
                                (pCmb->currentData().toString() == QStringLiteral("builtin_offline_local"));
            }

            // 渲染并抓取主从双栏多配置管理对话框高清截图
            const QString liveMcpStatus = mcpRunning
                ? QStringLiteral("http://127.0.0.1:%1/mcp").arg(mcp->port())
                : QStringLiteral("127.0.0.1");
            MxXiaoMai::MxXiaoMaiConfigDialog cfgDlg(xm->toolEngine()->catalog(), &window, liveMcpStatus);
            cfgDlg.resize(940, 672);
            cfgDlg.show();
            QApplication::processEvents();
            const QPixmap dlgPix = cfgDlg.grab();
            const bool savedCfgDlgShot = !dlgPix.isNull() &&
                dlgPix.save(outDir.filePath(QStringLiteral("05_xiaomai_multiprofile_config_dialog.png")));
            cfgDlg.close();

            check(QStringLiteral("PhaseE.MultiProfileCrudMigrationAndQuickSwitch"),
                  legacyMigOk && !qwenId.isEmpty() && !vllmId.isEmpty() &&
                  switchVllmOk && delDupOk && switchOfflineOk && comboSyncedOk && savedCfgDlgShot,
                  QStringLiteral("legacyMig=%1, switchVllm=%2, delDup=%3, offline=%4, quickCombo=%5, dlgShot=%6")
                      .arg(legacyMigOk).arg(switchVllmOk).arg(delDupOk)
                      .arg(switchOfflineOk).arg(comboSyncedOk).arg(savedCfgDlgShot));

            // E2. 多会话创建、首句自动命名、跨会话切换、搜索过滤、置顶重命名、跨重启磁盘恢复及 Markdown/JSON 导出
            const QString sessA = xm->createNewChatSession();
            xm->submitUserPrompt(QStringLiteral("创建一个长 80 宽 50 高 20 的长方体"), false);
            QApplication::processEvents();
            const QString autoTitleA = xm->activeSession().title;
            const int countA = xm->activeSession().items.size();
            const bool autoTitleOk = !autoTitleA.isEmpty() && (autoTitleA != QStringLiteral("新对话")) && (countA >= 2);

            const QString sessB = xm->createNewChatSession();
            xm->triggerQuickAction(QStringLiteral("diagnose"));
            QApplication::processEvents();
            const int countB = xm->activeSession().items.size();

            const bool switchBackAOk = (sessA != sessB) &&
                                       xm->switchChatSession(sessA) &&
                                       (xm->activeSessionId() == sessA) &&
                                       (xm->activeSession().items.size() == countA);

            const bool renamePinOk = xm->renameChatSession(sessA, QStringLiteral("法兰支座结构建模专案")) &&
                                     xm->setChatSessionPinned(sessA, true) &&
                                     (xm->activeSession().title == QStringLiteral("法兰支座结构建模专案"));

            // 模拟软件重启后从磁盘索引重新恢复最近激活会话与完整历史记录
            xm->reloadFromStorageForTesting();
            QApplication::processEvents();
            const bool reloadOk = (xm->activeSessionId() == sessA) &&
                                  (xm->activeSession().title == QStringLiteral("法兰支座结构建模专案")) &&
                                  (xm->activeSession().items.size() == countA);

            bool searchFilterOk = false;
            if (auto* cp = xm->chatPanel())
            {
                cp->setSessionDrawerExpanded(true);
                QApplication::processEvents();
                if (cp->sessionSearchEdit() && cp->sessionListWidget())
                {
                    const int totalRows = cp->sessionListWidget()->count();
                    cp->sessionSearchEdit()->setText(QStringLiteral("法兰支座"));
                    QApplication::processEvents();
                    const int filteredRows = cp->sessionListWidget()->count();
                    searchFilterOk = (totalRows >= 2) && (filteredRows == 1);
                    cp->sessionSearchEdit()->clear();
                    QApplication::processEvents();
                }
            }

            const QString mdExportPath   = outDir.filePath(QStringLiteral("xiaomai_session_export.md"));
            const QString jsonExportPath = outDir.filePath(QStringLiteral("xiaomai_session_export.json"));
            const bool exportOk =
                MxXiaoMai::MxXiaoMaiSessionStore::exportSessionToMarkdown(xm->activeSession(), mdExportPath) &&
                MxXiaoMai::MxXiaoMaiSessionStore::exportSessionToJson(xm->activeSession(), jsonExportPath) &&
                (QFileInfo(mdExportPath).size() > 64) &&
                (QFileInfo(jsonExportPath).size() > 64);

            // 抓取 2560 x 1600 高清小迈多配置快切栏 + 历史会话抽屉展开态复合截图
            window.setSnapshotCanvasSize(2560, 1600);
            xm->showDockedCopilot(0);
            if (auto* cp = xm->chatPanel())
            {
                cp->setSessionDrawerExpanded(true);
                cp->rebalanceBubbleWidths();
            }
            for (int p = 0; p < 6; ++p)
            {
                QApplication::processEvents();
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            const QImage shot2560 = window.captureCompositeScreenshot();
            const bool saved2560Shot = !shot2560.isNull() &&
                shot2560.save(outDir.filePath(QStringLiteral("04_xiaomai_multiprofile_multisession_2560x1600.png")));

            const bool delBOk = xm->deleteChatSession(sessB);

            check(QStringLiteral("PhaseE.MultiSessionPersistenceSearchReloadAndExport"),
                  autoTitleOk && (countB >= 2) && switchBackAOk && renamePinOk &&
                  reloadOk && searchFilterOk && exportOk && delBOk && saved2560Shot,
                  QStringLiteral("autoTitle='%1'(n=%2), countB=%3, switchA=%4, reload=%5, search=%6, export=%7, shot2560=%8")
                      .arg(autoTitleA).arg(countA).arg(countB).arg(switchBackAOk)
                      .arg(reloadOk).arg(searchFilterOk).arg(exportOk).arg(saved2560Shot));
        }

        // =====================================================================
        // Phase F: 真实在线多轮 SSE 流式推演 + L2 卡片点击“全部确认”从零建机构动力学仿真防闪退回归
        // =====================================================================
        {
#ifdef _WIN32
            SOCKET listenSock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            uint16_t ssePort = 0;
            std::atomic<bool> sseStop{false};
            std::atomic<int> sseRoundCounter{0};
            std::thread sseServerThread;

            if (listenSock != INVALID_SOCKET)
            {
                sockaddr_in bindAddr{};
                bindAddr.sin_family = AF_INET;
                bindAddr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
                bindAddr.sin_port = 0;
                if (::bind(listenSock, reinterpret_cast<sockaddr*>(&bindAddr), sizeof(bindAddr)) == 0 &&
                    ::listen(listenSock, 8) == 0)
                {
                    int addrLen = sizeof(bindAddr);
                    if (::getsockname(listenSock, reinterpret_cast<sockaddr*>(&bindAddr), &addrLen) == 0)
                        ssePort = ::ntohs(bindAddr.sin_port);
                }
            }

            if (ssePort > 0)
            {
                sseServerThread = std::thread([listenSock, &sseStop, &sseRoundCounter] {
                    auto makeSseToolChunk = [](const QJsonArray& toolCalls) -> QByteArray {
                        QByteArray payload;
                        // 先高频喷射 40 个 reasoning / content SSE 分片，复现主线程事件风暴与跨轮次异步排队竞争
                        for (int k = 0; k < 40; ++k)
                        {
                            QJsonObject deltaObj{{QStringLiteral("reasoning_content"), QStringLiteral("推演步骤%1 ").arg(k)}};
                            QJsonObject choice{{QStringLiteral("index"), 0}, {QStringLiteral("delta"), deltaObj}};
                            QJsonObject chunk{{QStringLiteral("choices"), QJsonArray{choice}}};
                            payload += "data: " + QJsonDocument(chunk).toJson(QJsonDocument::Compact) + "\n\n";
                        }
                        QJsonArray deltas;
                        for (int i = 0; i < toolCalls.size(); ++i)
                        {
                            QJsonObject tc = toolCalls[i].toObject();
                            tc[QStringLiteral("index")] = i;
                            deltas.append(tc);
                        }
                        QJsonObject tcDelta{{QStringLiteral("tool_calls"), deltas}};
                        QJsonObject choice{{QStringLiteral("index"), 0}, {QStringLiteral("delta"), tcDelta}, {QStringLiteral("finish_reason"), QStringLiteral("tool_calls")}};
                        QJsonObject chunk{{QStringLiteral("choices"), QJsonArray{choice}}};
                        payload += "data: " + QJsonDocument(chunk).toJson(QJsonDocument::Compact) + "\n\n";
                        payload += "data: [DONE]\n\n";
                        return payload;
                    };

                    auto makeSseTextChunk = [](const QString& finalMd) -> QByteArray {
                        QByteArray payload;
                        for (int k = 0; k < 20; ++k)
                        {
                            QJsonObject deltaObj{{QStringLiteral("content"), finalMd.mid(k * 4, 4)}};
                            QJsonObject choice{{QStringLiteral("index"), 0}, {QStringLiteral("delta"), deltaObj}};
                            QJsonObject chunk{{QStringLiteral("choices"), QJsonArray{choice}}};
                            payload += "data: " + QJsonDocument(chunk).toJson(QJsonDocument::Compact) + "\n\n";
                        }
                        if (finalMd.size() > 80)
                        {
                            QJsonObject deltaObj{{QStringLiteral("content"), finalMd.mid(80)}};
                            QJsonObject choice{{QStringLiteral("index"), 0}, {QStringLiteral("delta"), deltaObj}};
                            QJsonObject chunk{{QStringLiteral("choices"), QJsonArray{choice}}};
                            payload += "data: " + QJsonDocument(chunk).toJson(QJsonDocument::Compact) + "\n\n";
                        }
                        payload += "data: [DONE]\n\n";
                        return payload;
                    };

                    auto tcEntry = [](const QString& id, const QString& name, const QJsonObject& args) -> QJsonObject {
                        return QJsonObject{
                            {QStringLiteral("id"), id},
                            {QStringLiteral("type"), QStringLiteral("function")},
                            {QStringLiteral("function"), QJsonObject{
                                {QStringLiteral("name"), name},
                                {QStringLiteral("arguments"), QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact))}
                            }}
                        };
                    };

                    while (!sseStop.load())
                    {
                        fd_set rfds;
                        FD_ZERO(&rfds);
                        FD_SET(listenSock, &rfds);
                        timeval tv{0, 50000};
                        if (::select(0, &rfds, nullptr, nullptr, &tv) <= 0)
                            continue;
                        SOCKET cli = ::accept(listenSock, nullptr, nullptr);
                        if (cli == INVALID_SOCKET)
                            break;

                        QByteArray reqBuf;
                        char tmp[4096];
                        DWORD rcvTo = 1500;
                        ::setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcvTo), sizeof(rcvTo));
                        for (;;)
                        {
                            const int n = ::recv(cli, tmp, sizeof(tmp), 0);
                            if (n <= 0) break;
                            reqBuf.append(tmp, n);
                            const int hdrEnd = reqBuf.indexOf("\r\n\r\n");
                            if (hdrEnd > 0)
                            {
                                int contentLen = 0;
                                for (const QByteArray& ln : reqBuf.left(hdrEnd).split('\n'))
                                {
                                    if (ln.toLower().startsWith("content-length:"))
                                        contentLen = ln.mid(15).trimmed().toInt();
                                }
                                if (reqBuf.size() >= hdrEnd + 4 + contentLen)
                                    break;
                            }
                        }

                        const int rIdx = sseRoundCounter.fetch_add(1);
                        QByteArray sseBody;
                        if (rIdx == 0)
                        {
                            // 第 1 轮：清空工作区 + 创建两个三维构件 + 批量 L2 建体（触发 HITL 确认卡）
                            sseBody = makeSseToolChunk(QJsonArray{
                                tcEntry(QStringLiteral("call_r0_1"), QStringLiteral("workspace_reset_or_showcase"),
                                        QJsonObject{{QStringLiteral("preset"), QStringLiteral("Empty")}}),
                                tcEntry(QStringLiteral("call_r0_2"), QStringLiteral("geo_create_primitive"),
                                        QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 120.0}, {QStringLiteral("p2"), 30.0}, {QStringLiteral("p3"), 16.0}, {QStringLiteral("position"), QJsonArray{-60.0, -15.0, -16.0}}, {QStringLiteral("name"), QStringLiteral("固定机架")}}),
                                tcEntry(QStringLiteral("call_r0_3"), QStringLiteral("geo_create_primitive"),
                                        QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 16.0}, {QStringLiteral("p2"), 80.0}, {QStringLiteral("p3"), 12.0}, {QStringLiteral("position"), QJsonArray{-8.0, 0.0, 2.0}}, {QStringLiteral("name"), QStringLiteral("单摆摆杆")}}),
                                tcEntry(QStringLiteral("call_r0_4"), QStringLiteral("motion_add_entity"),
                                        QJsonObject{{QStringLiteral("collection"), QStringLiteral("bodies")}, {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("固定机架")}, {QStringLiteral("isFixed"), true}, {QStringLiteral("geoEntityIds"), QJsonArray{2}}}}}),
                                tcEntry(QStringLiteral("call_r0_5"), QStringLiteral("motion_add_entity"),
                                        QJsonObject{{QStringLiteral("collection"), QStringLiteral("bodies")}, {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("单摆摆杆")}, {QStringLiteral("isFixed"), false}, {QStringLiteral("geoEntityIds"), QJsonArray{3}}}}})
                            });
                        }
                        else if (rIdx == 1)
                        {
                            // 第 2 轮（点击“全部确认”后自动免审批连续执行 L2 建旋转副 + 驱动 + 体检 + 动力学求解）
                            sseBody = makeSseToolChunk(QJsonArray{
                                tcEntry(QStringLiteral("call_r1_1"), QStringLiteral("motion_add_entity"),
                                        QJsonObject{{QStringLiteral("collection"), QStringLiteral("joints")}, {QStringLiteral("subType"), QStringLiteral("Revolute")},
                                                    {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("主旋转副")}, {QStringLiteral("actionBodyId"), 1}, {QStringLiteral("baseBodyId"), 0},
                                                                                         {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 8.0}}, {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}}}}),
                                tcEntry(QStringLiteral("call_r1_2"), QStringLiteral("motion_add_entity"),
                                        QJsonObject{{QStringLiteral("collection"), QStringLiteral("drives")}, {QStringLiteral("subType"), QStringLiteral("JointDrive")},
                                                    {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("平滑驱动")}, {QStringLiteral("targetJointId"), 0},
                                                                                         {QStringLiteral("motionType"), QStringLiteral("Rotation")}, {QStringLiteral("controlMode"), QStringLiteral("Velocity")},
                                                                                         {QStringLiteral("expression"), QStringLiteral("STEP(time, 0, 0, 0.1, 180)")}}}}),
                                tcEntry(QStringLiteral("call_r1_3"), QStringLiteral("motion_run_audit_gates"), QJsonObject{{QStringLiteral("scenarioId"), 0}}),
                                tcEntry(QStringLiteral("call_r1_4"), QStringLiteral("motion_solve"),
                                        QJsonObject{{QStringLiteral("scenarioId"), 0}, {QStringLiteral("endTime"), 0.3}, {QStringLiteral("stepSize"), 0.01}})
                            });
                        }
                        else
                        {
                            sseBody = makeSseTextChunk(QStringLiteral("### 从零建立机构并完成动力学仿真\n已完成几何构建、运动体质量惯量绑定、旋转副与平滑驱动装配并通过动力学求解（共 **31 帧**）。"));
                        }

                        QByteArray httpResp =
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: text/event-stream; charset=utf-8\r\n"
                            "Cache-Control: no-cache\r\n"
                            "Connection: close\r\n"
                            "Content-Length: " + QByteArray::number(sseBody.size()) + "\r\n\r\n" + sseBody;
                        ::send(cli, httpResp.constData(), httpResp.size(), 0);
                        ::closesocket(cli);
                    }
                });

                // 配置在线流式档案指向本地回环 SSE 模拟大模型，并确保启用真实 HITL 弹窗（不跳过审批）
                xm->setAutoApproveHitlForTesting(false);
                MxXiaoMai::LlmProviderProfile sseProf = MxXiaoMai::LlmConfigStore::makeProfileFromPreset(
                    QStringLiteral("openai"), QStringLiteral("本地SSE压力测试档"));
                sseProf.config.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(ssePort);
                sseProf.config.apiKey  = QStringLiteral("sk-local-sse-test");
                sseProf.config.model   = QStringLiteral("mx-sse-mock");
                sseProf.config.forceOfflineEngine = false;
                sseProf.config.dynamicToolPruning = false;
                const QString sseProfId = MxXiaoMai::LlmConfigStore::upsertProfile(sseProf, true);
                xm->switchActiveProfile(sseProfId, false);
                xm->createNewChatSession(QStringLiteral("从零建机构SSE测试"));

                bool clickedApproveAll = false;
                QTimer autoClickApproveAllTimer;
                QObject::connect(&autoClickApproveAllTimer, &QTimer::timeout, &window, [&] {
                    if (clickedApproveAll || !xm->chatPanel())
                        return;
                    const auto btns = xm->chatPanel()->findChildren<QPushButton*>();
                    for (QPushButton* b : btns)
                    {
                        if (b && b->isVisible() && b->isEnabled() && b->text() == QStringLiteral("全部确认"))
                        {
                            clickedApproveAll = true;
                            b->click();
                            break;
                        }
                    }
                });
                autoClickApproveAllTimer.start(25);

                xm->submitUserPrompt(QStringLiteral("从零建立一个机构并完成动力学仿真"), false);

                QElapsedTimer waitClock;
                waitClock.start();
                while (waitClock.elapsed() < 15000)
                {
                    QApplication::processEvents();
                    std::this_thread::sleep_for(std::chrono::milliseconds(15));
                    if (sseRoundCounter.load() >= 3 && clickedApproveAll &&
                        wb->lastSolvedResult() && wb->lastSolvedResult()->frames.size() >= 20 &&
                        xm->activeSession().items.size() >= 3 &&
                        xm->activeSession().items.last().kind == MxXiaoMai::ChatItemKind::AssistantReply)
                    {
                        break;
                    }
                }
                autoClickApproveAllTimer.stop();

                sseStop.store(true);
                ::closesocket(listenSock);
                if (sseServerThread.joinable())
                    sseServerThread.join();

                const std::size_t sseSolvedFrames = wb->lastSolvedResult() ? wb->lastSolvedResult()->frames.size() : 0;
                const bool phaseFOk = clickedApproveAll &&
                                      (sseRoundCounter.load() >= 3) &&
                                      (sseSolvedFrames >= 20) &&
                                      (wb->motionDocument().bodyPartBindings.size() == 2);
                check(QStringLiteral("PhaseF.OnlineSseApproveAllFromScratchMechanismNoCrash"),
                      phaseFOk,
                      QStringLiteral("clickedApproveAll=%1, rounds=%2, solvedFrames=%3, boundBodies=%4")
                          .arg(clickedApproveAll)
                          .arg(sseRoundCounter.load())
                          .arg(sseSolvedFrames)
                          .arg(wb->motionDocument().bodyPartBindings.size()));

                xm->switchActiveProfile(QStringLiteral("builtin_offline_local"), false);
                xm->createNewChatSession(QStringLiteral("离线从零建机构测试"));
                const QString offlineReply = xm->submitUserPrompt(QStringLiteral("从零建立一个机构并完成动力学仿真"), false);
                QApplication::processEvents();
                const std::size_t offFrames = wb->lastSolvedResult() ? wb->lastSolvedResult()->frames.size() : 0;
                const bool phaseFOffOk = (offlineReply.contains(QStringLiteral("通过")) || offlineReply.contains(QStringLiteral("PASS"))) &&
                                         (offFrames >= 100) &&
                                         (wb->motionDocument().bodyPartBindings.size() == 4);
                check(QStringLiteral("PhaseF.OfflineFromScratchFourBarMechanismSolve"),
                      phaseFOffOk,
                      QStringLiteral("solvedFrames=%1, boundBodies=%2")
                          .arg(offFrames)
                          .arg(wb->motionDocument().bodyPartBindings.size()));
            }
#endif
        }

        MxXiaoMai::MxXiaoMaiHitlCards::clearProposalHighlight(&window);
        modalGuard.stop();

        // 写出汇总验收报告
        const QString repPath = outDir.filePath(QStringLiteral("xiaomai_v2_smoke_report.txt"));
        QFile rf(repPath);
        if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream ts(&rf);
            ts.setCodec("UTF-8");
            ts << QStringLiteral("MxSim.XiaoMai v2 Phase A~D Automated Acceptance Report\n");
            ts << QStringLiteral("=====================================================\n");
            for (const QString& ln : reportLines) ts << ln << "\n";
            ts << QStringLiteral("\nSUMMARY: PASS=%1, FAIL=%2\n").arg(passCount).arg(failCount);
            rf.close();
        }
        return (failCount == 0) ? 0 : 1;
    }
} // namespace MxTests
