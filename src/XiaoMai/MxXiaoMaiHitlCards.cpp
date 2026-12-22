#include "XiaoMai/MxXiaoMaiHitlCards.h"

#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "UiShell/MxMainWindow.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace MxFunctions;

namespace MxXiaoMai
{
    namespace
    {
        QVector3D parseVec3(const QJsonValue& v, const QVector3D& fb = QVector3D(0, 0, 0))
        {
            if (v.isArray())
            {
                const auto a = v.toArray();
                if (a.size() >= 3)
                    return QVector3D(static_cast<float>(a[0].toDouble()),
                                     static_cast<float>(a[1].toDouble()),
                                     static_cast<float>(a[2].toDouble()));
            }
            if (v.isObject())
            {
                const auto o = v.toObject();
                return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fb.x())),
                                 static_cast<float>(o.value(QStringLiteral("y")).toDouble(fb.y())),
                                 static_cast<float>(o.value(QStringLiteral("z")).toDouble(fb.z())));
            }
            return fb;
        }
    } // namespace

    HitlProposal MxXiaoMaiHitlCards::buildProposalFromToolCall(const QString& proposalId,
                                                               const QString& toolName,
                                                               const QJsonObject& args)
    {
        HitlProposal p;
        p.proposalId = proposalId;
        p.toolName   = toolName;
        p.arguments  = args;

        if (toolName == QLatin1String("motion_add_entity"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString();
            const QString sub = args.value(QStringLiteral("subType")).toString();
            const QJsonObject data = args.value(QStringLiteral("data")).toObject();
            p.title = QStringLiteral("模型变更确认：新建 %1%2")
                .arg(col, sub.isEmpty() ? QString() : QStringLiteral(" · %1").arg(sub));
            QString paramStr = QString::fromUtf8(QJsonDocument(data.isEmpty() ? args : data).toJson(QJsonDocument::Compact)).left(140);
            paramStr.replace(QLatin1String(","), QLatin1String(", "));
            p.rationale = QStringLiteral("将向多体文档写入新实体并同步三维符号，参数：%1").arg(paramStr);

            if (data.contains(QStringLiteral("actionBodyId"))) p.bodyIIds.push_back(data.value(QStringLiteral("actionBodyId")).toInt(-1));
            if (data.contains(QStringLiteral("baseBodyId")))   p.bodyJIds.push_back(data.value(QStringLiteral("baseBodyId")).toInt(-1));
            if (data.contains(QStringLiteral("bodyIId")))      p.bodyIIds.push_back(data.value(QStringLiteral("bodyIId")).toInt(-1));
            if (data.contains(QStringLiteral("bodyJId")))      p.bodyJIds.push_back(data.value(QStringLiteral("bodyJId")).toInt(-1));
            if (data.contains(QStringLiteral("origin")) || data.contains(QStringLiteral("axis")))
            {
                p.hasAxisVector = true;
                p.axisOrigin = parseVec3(data.value(QStringLiteral("origin")));
                p.axisDir    = parseVec3(data.value(QStringLiteral("axis")), QVector3D(0, 0, 1));
                p.axisLabel  = sub.isEmpty() ? col : sub;
            }
        }
        else if (toolName == QLatin1String("motion_auto_build_from_cad"))
        {
            p.title     = QStringLiteral("模型变更确认：从三维 CAD 装配批量构建运动体与同轴运动副");
            p.rationale = QStringLiteral("按装配结构生成运动体质量惯量并扫描同轴圆柱孔自动创建运动副。");
        }
        else if (toolName == QLatin1String("motion_convert_rigid_to_flex"))
        {
            const int bid = args.value(QStringLiteral("bodyId")).toInt(-1);
            p.title     = QStringLiteral("模型变更确认：将运动体 #%1 转换为 Craig-Bampton 自动柔性体").arg(bid);
            p.rationale = QStringLiteral("将剖分四面体体网格并建立 RBE2 耦合蜘蛛束，单元尺寸 %1 mm，保留 %2 阶模态。")
                .arg(args.value(QStringLiteral("elementSizeMm")).toDouble(0.0), 0, 'f', 1)
                .arg(args.value(QStringLiteral("modeCount")).toInt(6));
            if (bid >= 0) p.bodyIIds.push_back(bid);
        }
        else if (toolName == QLatin1String("motion_solve"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(-1);
            p.title = sid >= 0 ? QStringLiteral("操作确认：启动方案 #%1 多体动力学耦合求解").arg(sid)
                               : QStringLiteral("操作确认：启动当前方案多体动力学耦合求解");
            p.rationale = QStringLiteral("将运行求解前模型检查并启动瞬态动力学积分求解。");
        }
        else if (toolName == QLatin1String("geo_boolean_operation"))
        {
            const int t = args.value(QStringLiteral("targetNodeId")).toInt(0);
            const int u = args.value(QStringLiteral("toolNodeId")).toInt(0);
            p.title     = QStringLiteral("模型变更确认：三维布尔运算 %1 · 零件 #%2 与 #%3").arg(args.value(QStringLiteral("operation")).toString()).arg(t).arg(u);
            p.rationale = QStringLiteral("修改目标实体 B-Rep 拓扑结构。");
            if (t > 0) p.partNodeIds.push_back(static_cast<uint32_t>(t));
            if (u > 0) p.partNodeIds.push_back(static_cast<uint32_t>(u));
        }
        else if (toolName == QLatin1String("motion_delete_entity"))
        {
            p.title     = QStringLiteral("操作确认：删除 %1 #%2").arg(args.value(QStringLiteral("collection")).toString()).arg(args.value(QStringLiteral("id")).toInt(-1));
            p.rationale = QStringLiteral("高风险删除操作，请确认是否移除该实体及其关联引用。");
        }
        else
        {
            p.title     = QStringLiteral("操作确认：%1").arg(toolName);
            p.rationale = QStringLiteral("参数摘要：%1")
                .arg(QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)).left(150));
        }
        return p;
    }

    bool MxXiaoMaiHitlCards::previewProposalHighlight(MxUi::MxMainWindow* mainWin,
                                                      const HitlProposal& proposal,
                                                      QString* outSummary)
    {
        if (!mainWin)
            return false;

        auto& sess = mainWin->workspaceSession();
        auto& hl = sess.selectionState.partSurfaceHighlights;
        hl.clear();

        int highlightedParts = 0;
        auto addBodyParts = [&](int bodyId, const QColor& color) {
            if (bodyId < 0 || !mainWin->motionWorkbench())
                return;
            const auto bound = mainWin->motionWorkbench()->motionDocument().bodyPartBindings.value(bodyId);
            for (int rawPid : bound)
            {
                if (rawPid > 0)
                {
                    hl[static_cast<uint32_t>(rawPid)] = color;
                    ++highlightedParts;
                }
            }
        };

        const QColor kColorBodyI(37, 99, 235);    // 工程蓝：Body I
        const QColor kColorBodyJ(16, 185, 129);   // 翡翠绿：Body J
        const QColor kColorWarn(239, 68, 68);     // 警戒红：异常/接触

        for (int bid : proposal.bodyIIds)       addBodyParts(bid, kColorBodyI);
        for (int bid : proposal.bodyJIds)       addBodyParts(bid, kColorBodyJ);
        for (int bid : proposal.warningBodyIds) addBodyParts(bid, kColorWarn);

        for (int i = 0; i < proposal.partNodeIds.size(); ++i)
        {
            hl[proposal.partNodeIds[i]] = (i == 0) ? kColorBodyI : kColorBodyJ;
            ++highlightedParts;
        }

        sess.selectionState.featurePreview.clear();
        if (proposal.hasAxisVector)
        {
            auto& fp = sess.selectionState.featurePreview;
            fp.active             = true;
            fp.booleanPreviewStyle= 1; // 红色高亮方向矢量
            fp.showDirectionArrow = true;
            fp.arrowOrigin        = proposal.axisOrigin;
            fp.arrowDirection     = proposal.axisDir.lengthSquared() > 1.0e-8f ? proposal.axisDir.normalized() : QVector3D(0, 0, 1);
            fp.arrowPositiveAxis  = fp.arrowDirection;
            fp.arrowLengthMm      = 42.0f;
            fp.handleLabel        = proposal.axisLabel.isEmpty() ? QStringLiteral("建议轴向") : proposal.axisLabel;
        }

        MxRender::MxBgfxContext::instance().requestFrame();
        if (outSummary)
        {
            *outSummary = QStringLiteral("已在 3D 视口高亮 %1 个关联零件%2")
                .arg(highlightedParts)
                .arg(proposal.hasAxisVector ? QStringLiteral("与方向轴矢量 %1").arg(proposal.axisLabel) : QString());
        }
        return true;
    }

    void MxXiaoMaiHitlCards::clearProposalHighlight(MxUi::MxMainWindow* mainWin)
    {
        if (!mainWin)
            return;
        auto& sess = mainWin->workspaceSession();
        sess.selectionState.partSurfaceHighlights.clear();
        sess.selectionState.featurePreview.clear();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    QWidget* MxXiaoMaiHitlCards::createProposalCardWidget(
        const HitlProposal& proposal,
        QWidget* parent,
        std::function<void()> onHighlight3D,
        std::function<void(HitlDecision)> onDecision)
    {
        auto* card = new QFrame(parent);
        card->setObjectName(QStringLiteral("mxXmHitlCard"));

        auto* vl = new QVBoxLayout(card);
        const int g = UiMetrics::rowGap();
        vl->setContentsMargins(g, g, g, g);
        vl->setSpacing(g);

        auto* hdrRow = new QHBoxLayout();
        auto* titleLbl = new QLabel(proposal.title, card);
        titleLbl->setObjectName(QStringLiteral("mxXmCardTitle"));
        titleLbl->setTextFormat(Qt::PlainText);
        titleLbl->setWordWrap(true);
        auto* statusLbl = new QLabel(QStringLiteral("待确认"), card);
        statusLbl->setObjectName(QStringLiteral("mxXmCardMuted"));
        hdrRow->addWidget(titleLbl, 1);
        hdrRow->addWidget(statusLbl);
        vl->addLayout(hdrRow);

        auto* bodyLbl = new QLabel(proposal.rationale, card);
        bodyLbl->setObjectName(QStringLiteral("mxXmCardMuted"));
        bodyLbl->setTextFormat(Qt::PlainText);
        bodyLbl->setWordWrap(true);
        bodyLbl->setMinimumWidth(0);
        bodyLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        vl->addWidget(bodyLbl);

        // 单项与整批确认分行，窄窗口和大字号也应完整显示两种确认范围。
        auto* btnRow = new QGridLayout();
        btnRow->setSpacing(UiMetrics::rowGap());
        auto* btnHl      = new QPushButton(QStringLiteral("定位高亮"), card);
        auto* btnOk      = new QPushButton(QStringLiteral("确认执行"), card);
        auto* btnOkAll   = new QPushButton(QStringLiteral("全部确认"), card);
        auto* btnReject  = new QPushButton(QStringLiteral("拒绝"), card);

        btnHl->setObjectName(QStringLiteral("mxXmHdrBtn"));
        btnOk->setObjectName(QStringLiteral("mxXmSendBtn"));
        btnOk->setProperty("primary", true);
        btnOkAll->setObjectName(QStringLiteral("mxXmUndoBtn"));
        btnReject->setObjectName(QStringLiteral("mxXmHdrBtn"));
        btnHl->setToolTip(QStringLiteral("在三维视口高亮定位本操作涉及的目标构件或几何特征"));
        btnOk->setToolTip(QStringLiteral("确认执行当前模型变更事务，执行后支持一键撤销"));
        btnOkAll->setToolTip(QStringLiteral("一次性确认执行本批次全部待审批操作"));
        btnReject->setToolTip(QStringLiteral("取消并跳过当前待审批的模型变更操作"));
        for (auto* b : {btnHl, btnOk, btnOkAll, btnReject})
        {
            b->setFixedHeight(UiMetrics::controlHeight());
            b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
            b->setCursor(Qt::PointingHandCursor);
        }

        btnRow->addWidget(btnHl, 0, 0);
        btnRow->addWidget(btnOk, 0, 1);
        btnRow->addWidget(btnOkAll, 1, 0);
        btnRow->addWidget(btnReject, 1, 1);
        vl->addLayout(btnRow);

        auto finalizeUi = [btnOk, btnOkAll, btnReject, statusLbl](const QString& txt, const QString& colorHex) {
            btnOk->setEnabled(false);
            btnOkAll->setEnabled(false);
            btnReject->setEnabled(false);
            statusLbl->setText(txt);
            statusLbl->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(colorHex));
        };

        QObject::connect(btnHl, &QPushButton::clicked, card, [onHighlight3D] {
            if (onHighlight3D) onHighlight3D();
        });
        QObject::connect(btnOk, &QPushButton::clicked, card, [onDecision, finalizeUi] {
            finalizeUi(QStringLiteral("已确认"), UiPalette::successHex());
            if (onDecision) onDecision(HitlDecision::Confirmed);
        });
        QObject::connect(btnOkAll, &QPushButton::clicked, card, [onDecision, finalizeUi] {
            finalizeUi(QStringLiteral("全部确认"), UiPalette::successHex());
            if (onDecision) onDecision(HitlDecision::ConfirmedAll);
        });
        QObject::connect(btnReject, &QPushButton::clicked, card, [onDecision, finalizeUi] {
            finalizeUi(QStringLiteral("已拒绝"), UiPalette::errorHex());
            if (onDecision) onDecision(HitlDecision::Rejected);
        });

        return card;
    }

    QWidget* MxXiaoMaiHitlCards::createAuditCardWidget(
        const AuditReport& report,
        QWidget* parent,
        std::function<void(const QJsonArray& entities)> onFocusEntities,
        std::function<void(const QJsonObject& fixPayload)> onApplyFix)
    {
        const bool allGreen = report.passed && report.icConverged;

        auto* card = new QFrame(parent);
        card->setObjectName(QStringLiteral("mxXmAuditCard"));
        card->setProperty("blocked", !allGreen);

        auto* vl = new QVBoxLayout(card);
        const int g = UiMetrics::rowGap();
        vl->setContentsMargins(g, g, g, g);
        vl->setSpacing(g);

        auto* hdrRow = new QHBoxLayout();
        auto* titleLbl = new QLabel(QStringLiteral("求解前模型检查"), card);
        titleLbl->setObjectName(QStringLiteral("mxXmCardTitle"));
        titleLbl->setTextFormat(Qt::PlainText);
        auto* badge = new QLabel(allGreen ? QStringLiteral("通过") : QStringLiteral("未通过 · 错误 %1 警告 %2").arg(report.errorCount).arg(report.warningCount), card);
        badge->setObjectName(QStringLiteral("mxXmCardTitle"));
        hdrRow->addWidget(titleLbl, 1);
        badge->setWordWrap(true);
        titleLbl->setWordWrap(true);
        hdrRow->addWidget(badge, 1);
        vl->addLayout(hdrRow);

        const QJsonObject& dof = report.dofSummary;
        auto* dofLbl = new QLabel(
            QStringLiteral("运动体 %1 · 运动副 %2 · 有效自由度 %3 · 冗余约束 %4 · 初始装配: %5")
                .arg(dof.value(QStringLiteral("totalBodies")).toInt())
                .arg(dof.value(QStringLiteral("activeJoints")).toInt())
                .arg(dof.value(QStringLiteral("effectiveDofs")).toInt())
                .arg(dof.value(QStringLiteral("redundantConstraints")).toInt())
                .arg(report.icConverged ? QStringLiteral("收敛") : QStringLiteral("失败")),
            card);
        dofLbl->setObjectName(QStringLiteral("mxXmCardMuted"));
        dofLbl->setWordWrap(true);
        vl->addWidget(dofLbl);

        if (report.issues.isEmpty())
        {
            auto* okLbl = new QLabel(QStringLiteral("物理属性、拓扑连通、坐标对齐及接触驱动检查全部通过，可安全启动求解。"), card);
            okLbl->setObjectName(QStringLiteral("mxXmCardBody"));
            okLbl->setWordWrap(true);
            vl->addWidget(okLbl);
        }
        else
        {
            for (const auto& iss : report.issues)
            {
                auto* rowFrame = new QFrame(card);
                rowFrame->setObjectName(QStringLiteral("mxXmIssueRow"));
                rowFrame->setProperty("isError", iss.severity == QLatin1String("error"));
                auto* rv = new QVBoxLayout(rowFrame);
                rv->setContentsMargins(7, 5, 7, 5);
                rv->setSpacing(4);

                auto* msgLbl = new QLabel(QStringLiteral("<b>%1</b> · %2").arg(iss.code, iss.message), rowFrame);
                msgLbl->setObjectName(QStringLiteral("mxXmCardBody"));
                msgLbl->setWordWrap(true);
                rv->addWidget(msgLbl);

                auto* sugLbl = new QLabel(QStringLiteral("建议：%1").arg(iss.suggestedFix), rowFrame);
                sugLbl->setObjectName(QStringLiteral("mxXmCardMuted"));
                sugLbl->setWordWrap(true);
                rv->addWidget(sugLbl);

                if (!iss.entities.isEmpty() || !iss.autoFix.isEmpty())
                {
                    auto* actRow = new QHBoxLayout();
                    actRow->setSpacing(6);
                    if (!iss.entities.isEmpty())
                    {
                        auto* btnLoc = new QPushButton(QStringLiteral("定位高亮"), rowFrame);
                        btnLoc->setObjectName(QStringLiteral("mxXmHdrBtn"));
                        btnLoc->setFixedHeight(UiMetrics::controlHeight());
                        btnLoc->setCursor(Qt::PointingHandCursor);
                        btnLoc->setToolTip(QStringLiteral("在三维视口居中定位并高亮显示该诊断异常关联的构件"));
                        const QJsonArray ents = iss.entities;
                        QObject::connect(btnLoc, &QPushButton::clicked, rowFrame, [onFocusEntities, ents] {
                            if (onFocusEntities) onFocusEntities(ents);
                        });
                        actRow->addWidget(btnLoc);
                    }
                    if (!iss.autoFix.isEmpty())
                    {
                        auto* btnFix = new QPushButton(QStringLiteral("修复并重检"), rowFrame);
                        btnFix->setObjectName(QStringLiteral("mxXmUndoBtn"));
                        btnFix->setFixedHeight(UiMetrics::controlHeight());
                        btnFix->setCursor(Qt::PointingHandCursor);
                        btnFix->setToolTip(QStringLiteral("自动执行推荐修复方案并重新运行模型完整性体检"));
                        const QJsonObject fixObj = iss.autoFix;
                        QObject::connect(btnFix, &QPushButton::clicked, rowFrame, [onApplyFix, fixObj, btnFix] {
                            btnFix->setEnabled(false);
                            btnFix->setText(QStringLiteral("已执行修复"));
                            if (onApplyFix) onApplyFix(fixObj);
                        });
                        actRow->addWidget(btnFix);
                    }
                    actRow->addStretch(1);
                    rv->addLayout(actRow);
                }
                vl->addWidget(rowFrame);
            }
        }
        return card;
    }

    QWidget* MxXiaoMaiHitlCards::createDiagnosticCardWidget(
        const SolverDiagnosticReport& report,
        QWidget* parent,
        std::function<void(const QJsonObject& fixPayload)> onApplyRepair)
    {
        auto* card = new QFrame(parent);
        card->setObjectName(QStringLiteral("mxXmDiagCard"));

        auto* vl = new QVBoxLayout(card);
        const int g = UiMetrics::rowGap();
        vl->setContentsMargins(g, g, g, g);
        vl->setSpacing(g);

        auto* titleLbl = new QLabel(QStringLiteral("求解诊断：%1").arg(report.rootCauseId), card);
        titleLbl->setObjectName(QStringLiteral("mxXmCardTitle"));
        titleLbl->setTextFormat(Qt::PlainText);
        titleLbl->setWordWrap(true);
        vl->addWidget(titleLbl);

        auto* sumLbl = new QLabel(report.summary, card);
        sumLbl->setObjectName(QStringLiteral("mxXmCardBody"));
        sumLbl->setWordWrap(true);
        vl->addWidget(sumLbl);

        if (!report.evidence.isEmpty())
        {
            auto* evLbl = new QLabel(report.evidence.join(QLatin1Char('\n')), card);
            evLbl->setObjectName(QStringLiteral("mxXmCardEvidence"));
            evLbl->setWordWrap(true);
            vl->addWidget(evLbl);
        }

        for (const auto& opt : report.repairOptions)
        {
            auto* btn = new QPushButton(opt.label, card);
            btn->setObjectName(QStringLiteral("mxXmUndoBtn"));
            btn->setFixedHeight(UiMetrics::controlHeight());
            btn->setMinimumWidth(0);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setToolTip(QStringLiteral("应用该工程修复方案：%1").arg(opt.label));
            const QJsonObject fixObj = opt.autoFix;
            QObject::connect(btn, &QPushButton::clicked, card, [onApplyRepair, fixObj, btn] {
                btn->setEnabled(false);
                if (onApplyRepair) onApplyRepair(fixObj);
            });
            vl->addWidget(btn);
        }

        return card;
    }
} // namespace MxXiaoMai
