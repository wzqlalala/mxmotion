#pragma execution_character_set("utf-8")

#include "mMotionBodyBatchPanel.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mGlobalSignals.h"
#include "mMotionRefMap.h"
#include "mMotionPartSurfaceHighlight.h"
#include "mPanelHostProvider.h"

#include "mGetSetTypeTemplate.h"
#include "mMechGlobalSignals.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

// Render
#include "PickCommonFunction.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/view/CCSMRendWidget.h"

// BasicData & Neutral CAD / Assembly / Material
#include "mAssemblyManager.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoNPDPart.h"
#include "mGeoPartManager.h"
#include "mMapRelationManager.h"
#include "mMaterialBase.h"
#include "mMaterialManager.h"
#include "mMeshData.h"
#include "mModelData.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"

// Qt
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QStringListModel>

#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <set>

using namespace MechPreData;
using namespace MechMotionData;
using namespace MxFunctions;
using namespace mxr;

namespace MechMainWindow
{
    namespace
    {
        double normalizeDensityKgMm3(double rawDensity, double fallback = 7.85e-6)
        {
            if (!std::isfinite(rawDensity) || rawDensity <= 0.0)
                return fallback;
            // kg/m³ (如 7850, 2780) -> kg/mm³
            if (rawDensity > 0.1)
                return rawDensity * 1e-9;
            // t/mm³ (如 7.85e-9) -> kg/mm³
            if (rawDensity < 1e-7)
                return rawDensity * 1e3;
            return rawDensity;
        }

        QString cleanCadName(const QString& rawName)
        {
            QString s = rawName.trimmed();
            if (s.isEmpty())
                return s;
            // 去除常见 STEP 实例导出冗余前缀/后缀，保留清晰工程件名
            s.replace(QRegularExpression(QStringLiteral("^NAUO\\d+_"), QRegularExpression::CaseInsensitiveOption), QString());
            s.replace(QRegularExpression(QStringLiteral("_(SOLID|BREP|BODY)$"), QRegularExpression::CaseInsensitiveOption), QString());
            return s.trimmed().isEmpty() ? rawName.trimmed() : s.trimmed();
        }

        bool isLikelyBaseFrameName(const QString& name)
        {
            const QString low = name.toLower();
            static const QStringList kKeywords = {
                QStringLiteral("底座"), QStringLiteral("机架"), QStringLiteral("基座"),
                QStringLiteral("地面"), QStringLiteral("跑道"), QStringLiteral("大地"),
                QStringLiteral("固定座"), QStringLiteral("支座底板"),
                QStringLiteral("ground"), QStringLiteral("base_frame"), QStringLiteral("baseframe"),
                QStringLiteral("runway"), QStringLiteral("floor")
            };
            for (const QString& kw : kKeywords)
            {
                if (low.contains(kw))
                    return true;
            }
            return (low == QStringLiteral("base") || low == QStringLiteral("frame"));
        }

        bool inferMaterialByKeywords(const QString& text, QString& outMatName, double& outDensityKgMm3)
        {
            const QString low = text.toLower();
            if (low.contains(QStringLiteral("橡胶")) || low.contains(QStringLiteral("轮胎"))
                || low.contains(QStringLiteral("缓冲垫")) || low.contains(QStringLiteral("rubber"))
                || low.contains(QStringLiteral("tire")) || low.contains(QStringLiteral("elastomer")))
            {
                outMatName = QStringLiteral("缓冲橡胶");
                outDensityKgMm3 = 1.15e-6;
                return true;
            }
            if (low.contains(QStringLiteral("铝")) || low.contains(QStringLiteral("7075"))
                || low.contains(QStringLiteral("2024")) || low.contains(QStringLiteral("6061"))
                || low.contains(QStringLiteral("aluminum")) || low.contains(QStringLiteral("aluminium")))
            {
                outMatName = QStringLiteral("铝合金");
                outDensityKgMm3 = 2.78e-6;
                return true;
            }
            if (low.contains(QStringLiteral("钛")) || low.contains(QStringLiteral("tc4"))
                || low.contains(QStringLiteral("ti6al4v")) || low.contains(QStringLiteral("titanium")))
            {
                outMatName = QStringLiteral("钛合金");
                outDensityKgMm3 = 4.43e-6;
                return true;
            }
            if (low.contains(QStringLiteral("铜")) || low.contains(QStringLiteral("brass"))
                || low.contains(QStringLiteral("bronze")) || low.contains(QStringLiteral("copper")))
            {
                outMatName = QStringLiteral("铜合金");
                outDensityKgMm3 = 8.50e-6;
                return true;
            }
            if (low.contains(QStringLiteral("尼龙")) || low.contains(QStringLiteral("塑料"))
                || low.contains(QStringLiteral("nylon")) || low.contains(QStringLiteral("pom")))
            {
                outMatName = QStringLiteral("工程塑料");
                outDensityKgMm3 = 1.20e-6;
                return true;
            }
            if (low.contains(QStringLiteral("钢")) || low.contains(QStringLiteral("300m"))
                || low.contains(QStringLiteral("40cr")) || low.contains(QStringLiteral("steel")))
            {
                outMatName = QStringLiteral("合金结构钢");
                outDensityKgMm3 = 7.85e-6;
                return true;
            }
            return false;
        }

        void buildPartAssemblyMap(ModelData::mModelData* model,
                                  std::map<int, QPair<QString, QString>>& outPartAsmMap)
        {
            outPartAsmMap.clear();
            if (!model)
                return;
            AssemblyData::mAssemblyManager& asmMgr = model->getAssemblyManager();
            const auto tops = asmMgr.topAssemblies();
            const bool singleRootWrapper = (tops.size() == 1);

            std::function<void(int, const QStringList&)> dfs = [&](int asmId, const QStringList& ancestors) {
                const QString asmName = cleanCadName(asmMgr.getAssemblyName(asmId));
                QStringList curChain = ancestors;
                if (!asmName.isEmpty())
                    curChain.push_back(asmName);

                for (int childAsm : asmMgr.childAssemblies(asmId))
                    dfs(childAsm, curChain);

                // 若顶层只是整机单一根装配包壳且下面有子装配，取直接归属的子装配名为分组名
                QString leafGroup = asmName;
                if (singleRootWrapper && curChain.size() >= 2)
                    leafGroup = curChain.back();
                const QString fullPath = curChain.join(QStringLiteral("/"));

                for (int pid : asmMgr.childParts(asmId))
                {
                    outPartAsmMap[pid] = qMakePair(leafGroup, fullPath);
                }
            };

            for (int topId : tops)
                dfs(topId, QStringList{});
        }
    } // namespace

    mMotionBodyBatchPanel::mMotionBodyBatchPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(4, 4, 4, 4);
        m_mainLayout->setSpacing(6);

        // ==================== 1. 选择部件 ====================
        FoldSection* foldParts = new FoldSection(QStringLiteral("选择部件"), this);
        QGridLayout* partsLayout = new QGridLayout();
        m_listPart = new QListWidget(this);
        m_listPart->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_listPart->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listPart->setMinimumWidth(80);
        m_listPart->setMaximumHeight(150);
        m_listPart->setStyleSheet(QStringLiteral(
            "QListWidget { border: 1.5px solid rgba(255, 140, 0, 215);"
            "background: rgba(255, 140, 0, 14); }"
            "QListWidget::item:selected { background: rgba(0, 150, 255, 65); color: %1;"
            "border-left: 3px solid rgb(0, 140, 235); }")
            .arg(MxFunctions::UiPalette::selectedTextHex()));
        this->installEventFilter(this);
        m_surfaceSyncTimer = new QTimer(this);
        m_surfaceSyncTimer->setSingleShot(true);
        m_surfaceSyncTimer->setInterval(0);
        connect(m_surfaceSyncTimer, &QTimer::timeout, this, [this]() {
            if (isEditing())
                refreshBatchSurfaceHighlight();
            });
        connect(m_listPart, &QListWidget::itemSelectionChanged, this, [this]() {
            if (isEditing())
                refreshBatchSurfaceHighlight();
            });

        m_btnAllPart = new QToolButton();
        m_btnAllPart->setIcon(QIcon(":/mMainWidgets/Icon/xuanzequanbu.png"));
        m_btnAllPart->setToolTip(QStringLiteral("全部有效几何部件（自动过滤空装配节点）"));
        m_btnAddPart = new QToolButton();
        m_btnAddPart->setIcon(QIcon(":/mMainWidgets/Icon/daoru3x.png"));
        m_btnAddPart->setToolTip(QStringLiteral("增加部件"));
        m_btnReducePart = new QToolButton();
        m_btnReducePart->setIcon(QIcon(":/mMainWidgets/Icon/minimize3x.png"));
        m_btnReducePart->setToolTip(QStringLiteral("减少部件"));
        m_btnClearPart = new QToolButton();
        m_btnClearPart->setIcon(QIcon(":/mMainWidgets/Icon/shanchu3x.png"));
        m_btnClearPart->setToolTip(QStringLiteral("清空部件"));

        partsLayout->addWidget(m_listPart, 0, 0, 8, 7);
        partsLayout->addWidget(m_btnAllPart, 0, 7);
        partsLayout->addWidget(m_btnAddPart, 1, 7);
        partsLayout->addWidget(m_btnReducePart, 2, 7);
        partsLayout->addWidget(m_btnClearPart, 3, 7);
        foldParts->addRow(partsLayout);

        m_lblInheritSummary = new QLabel(QStringLiteral("提示: 可点选部件或点击右侧全选图标一键继承建体"), foldParts);
        m_lblInheritSummary->setWordWrap(false);
        m_lblInheritSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblInheritSummary->setStyleSheet(QStringLiteral("font-size: 11px; color: %1;").arg(UiPalette::mutedHex()));
        foldParts->addRow(m_lblInheritSummary);

        m_mainLayout->addWidget(foldParts);
        m_foldWidgets.append(foldParts);

        // ==================== 2. CAD 属性与装配层级继承 ====================
        FoldSection* foldInherit = new FoldSection(QStringLiteral("CAD 属性与材料继承"), this);

        m_cmbGroupMode = new QComboBox(foldInherit);
        m_cmbGroupMode->addItem(QStringLiteral("按零件独立建刚体"), static_cast<int>(BodyBatchInheritOptions::GroupMode::PerPart));
        m_cmbGroupMode->addItem(QStringLiteral("按子装配体合并建刚体"), static_cast<int>(BodyBatchInheritOptions::GroupMode::PerSubAssembly));
        MxMotionExt::makeComboCompactShrinkable(m_cmbGroupMode, 4);
        foldInherit->addRow(new PanelLabel(QStringLiteral("建体粒度:")), m_cmbGroupMode);

        m_chkInheritMaterial = new QCheckBox(QStringLiteral("自动继承 CAD 绑定材料与密度"), foldInherit);
        m_chkInheritMaterial->setChecked(true);
        m_chkInheritMaterial->setToolTip(QStringLiteral("优先读取部件已关联的材料密度或名称材质，自动计算真实质量、质心与转动惯量"));
        foldInherit->addRow(m_chkInheritMaterial);

        m_chkAutoFixBase = new QCheckBox(QStringLiteral("自动固定底座/机架/地面零件"), foldInherit);
        m_chkAutoFixBase->setChecked(false);
        foldInherit->addRow(m_chkAutoFixBase);

        m_cmbFallbackMaterial = new QComboBox(foldInherit);
        m_cmbFallbackMaterial->addItem(QStringLiteral("结构钢"), 7.85e-6);
        m_cmbFallbackMaterial->addItem(QStringLiteral("航空铝合金"), 2.78e-6);
        m_cmbFallbackMaterial->addItem(QStringLiteral("钛合金"), 4.43e-6);
        m_cmbFallbackMaterial->addItem(QStringLiteral("缓冲橡胶"), 1.15e-6);
        m_cmbFallbackMaterial->addItem(QStringLiteral("自定义密度"), -1.0);
        MxMotionExt::makeComboCompactShrinkable(m_cmbFallbackMaterial, 4);
        foldInherit->addRow(new PanelLabel(QStringLiteral("缺省材质:")), m_cmbFallbackMaterial);

        m_spbFallbackDensity = new MxFunctions::mCalcLineEdit(
            QStringLiteral("7.85e-6"), MxFunctions::mCalcLineEdit::CalcMode::Positive, foldInherit);
        m_spbFallbackDensity->setMinimumWidth(52);
        m_spbFallbackDensity->setUnit(QStringLiteral("kg/mm³"));
        foldInherit->addRow(new PanelLabel(QStringLiteral("缺省密度:")), m_spbFallbackDensity);

        m_mainLayout->addWidget(foldInherit);
        m_foldWidgets.append(foldInherit);

        connect(m_btnAllPart, &QToolButton::clicked, this, &mMotionBodyBatchPanel::slot_allPartBtn);
        connect(m_btnAddPart, &QToolButton::clicked, this, &mMotionBodyBatchPanel::slot_addPartBtn);
        connect(m_btnReducePart, &QToolButton::clicked, this, &mMotionBodyBatchPanel::slot_reducePartBtn);
        connect(m_btnClearPart, &QToolButton::clicked, this, &mMotionBodyBatchPanel::slot_clearPartBtn);

        connect(m_cmbFallbackMaterial, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const double d = m_cmbFallbackMaterial->currentData().toDouble();
            if (d > 0.0 && m_spbFallbackDensity)
            {
                const QSignalBlocker b(m_spbFallbackDensity);
                m_spbFallbackDensity->setExpression(QString::number(d, 'g', 8));
            }
            updateInheritSummaryLabel();
        });
        connect(m_spbFallbackDensity, &QLineEdit::textEdited, this, [this](const QString&) {
            const QSignalBlocker b(m_cmbFallbackMaterial);
            const int idx = m_cmbFallbackMaterial->findData(-1.0);
            if (idx >= 0)
                m_cmbFallbackMaterial->setCurrentIndex(idx);
        });
        connect(m_cmbGroupMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            updateInheritSummaryLabel();
        });
        connect(m_chkInheritMaterial, &QCheckBox::toggled, this, [this](bool) {
            updateInheritSummaryLabel();
        });

        m_listPart->viewport()->installEventFilter(this);

        // ==================== 3. 确定/取消 ====================
        QWidget* btnWidget = new QWidget(this);
        QHBoxLayout* btnLayout = new QHBoxLayout(btnWidget);
        btnLayout->setContentsMargins(0, 0, 0, 0);
        btnLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        btnLayout->addStretch();
        m_btnOk = new QPushButton(QStringLiteral("确定"));
        m_btnCancel = new QPushButton(QStringLiteral("取消"));
        MxMotionExt::styleMotionPrimaryButton(m_btnOk);
        MxMotionExt::styleMotionSecondaryButton(m_btnCancel);
        m_btnOk->setMinimumWidth(48);
        m_btnCancel->setMinimumWidth(48);
        btnLayout->addWidget(m_btnOk);
        btnLayout->addWidget(m_btnCancel);
        m_mainLayout->addWidget(btnWidget);
        m_mainLayout->addStretch();

        connect(m_btnOk, &QPushButton::clicked, this, &mMotionBodyBatchPanel::slot_ok);
        connect(m_btnCancel, &QPushButton::clicked, this, &mMotionBodyBatchPanel::slot_cancel);
    }

    mMotionBodyBatchPanel::~mMotionBodyBatchPanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }
    }

    void mMotionBodyBatchPanel::newBatchPanel()
    {
        setEditing(true);
        connectSig();

        m_listPart->clear();
        updateInheritSummaryLabel();
        activatePartPick();
        scheduleBatchSurfaceHighlightSync();
    }

    void mMotionBodyBatchPanel::uneditBatchPanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        if (m_surfaceSyncTimer)
            m_surfaceSyncTimer->stop();
        disconnectSig();
        clearPartSelection();
        clearBatchSurfaceHighlight();
    }

    std::vector<int> mMotionBodyBatchPanel::collectAllValidCadPartIds(ModelData::mModelData* model)
    {
        std::vector<int> result;
        if (!model || !model->getMeshData())
            return result;

        auto* meshData = model->getMeshData();
        GeoServer::mGeoEngineHandle* geoEngine =
            model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;

        const std::vector<int> allIds = meshData->getAllPartIds();
        for (int pid : allIds)
        {
            if (pid <= 0)
                continue;
            bool validGeo = true;
            if (geoEngine)
            {
                try
                {
                    const auto gnPart = geoEngine->context().PartManager().getPartById(pid);
                    if (gnPart.isAuxiliary())
                        continue;
                    const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3);
                    const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2);
                    // 排除仅作为装配父容器而无实际实体/面片的空壳节点
                    if (solids.empty() && faces.empty())
                        validGeo = false;
                }
                catch (...)
                {
                }
            }
            if (validGeo)
                result.push_back(pid);
        }
        if (result.empty())
            return allIds;
        return result;
    }

    CadPartInheritedInfo mMotionBodyBatchPanel::inspectPartCadAttributes(ModelData::mModelData* model,
                                                                         int partId,
                                                                         double fallbackDensityKgMm3)
    {
        CadPartInheritedInfo info;
        info.partId = partId;
        info.densityKgMm3 = normalizeDensityKgMm3(fallbackDensityKgMm3);
        if (!model || partId <= 0)
            return info;

        if (auto* meshData = model->getMeshData())
            info.rawPartName = meshData->getPartNameByPartId(partId);

        GeoServer::mGeoEngineHandle* geoEngine =
            model->getGeoEngineDataMgr() ? &model->getGeoEngineDataMgr()->engine() : nullptr;
        if (geoEngine)
        {
            try
            {
                const auto gnPart = geoEngine->context().PartManager().getPartById(partId);
                if (info.rawPartName.isEmpty())
                    info.rawPartName = gnPart.getMetadata().name();
                if (gnPart.isAuxiliary())
                    info.hasValidGeometry = false;
                else
                {
                    const auto solids = geoEngine->geoCalculate().getAllGeoIDByPart(partId, 3);
                    const auto faces = geoEngine->geoCalculate().getAllGeoIDByPart(partId, 2);
                    if (solids.empty() && faces.empty())
                        info.hasValidGeometry = false;
                }
            }
            catch (...)
            {
            }
        }
        if (info.rawPartName.isEmpty())
            info.rawPartName = QStringLiteral("部件_%1").arg(partId);
        info.cleanPartName = cleanCadName(info.rawPartName);

        // 1. 解析所属装配树层级
        std::map<int, QPair<QString, QString>> asmMap;
        buildPartAssemblyMap(model, asmMap);
        const auto asmIt = asmMap.find(partId);
        if (asmIt != asmMap.end())
        {
            info.subAssemblyName = asmIt->second.first;
            info.assemblyPath = asmIt->second.second;
        }

        // 2. 解析已绑定的材料或属性截面材料密度
        auto proxy = MxMotionExt::mxMotionModel(model);
        auto& mapRel = proxy->getMapRelationManager();
        auto& matMgr = model->getManager<MaterialData::mMaterialManager>(Physical_Material);

        std::set<int> candidateMatIds = mapRel.getMapRelation<std::set<int>>(
            {Physical_Part, partId}, Physical_Material, MapRelation_None);
        if (candidateMatIds.empty())
        {
            const std::set<int> propIds = mapRel.getMapRelation<std::set<int>>(
                {Physical_Part, partId}, Physical_Property, MapRelation_None);
            for (int propId : propIds)
            {
                const std::set<int> pm = mapRel.getMapRelation<std::set<int>>(
                    {Physical_Property, propId}, Physical_Material, MapRelation_None);
                candidateMatIds.insert(pm.begin(), pm.end());
            }
        }

        auto tryExtractMaterial = [&](int matId) -> bool {
            auto mat = matMgr.getMaterialData(matId);
            if (!mat)
                return false;
            const QJsonObject mJson = MxMotionExt::writeBaseMaterial(*mat);
            const double rawRho = mJson.value(QStringLiteral("density")).toDouble(0.0);
            info.matchedMaterialId = matId;
            info.materialName = mat->getMaterialName().trimmed();
            if (rawRho > 0.0)
            {
                info.densityKgMm3 = normalizeDensityKgMm3(rawRho, info.densityKgMm3);
                return true;
            }
            return inferMaterialByKeywords(info.materialName, info.materialName, info.densityKgMm3);
        };

        bool resolved = false;
        for (int mid : candidateMatIds)
        {
            if (tryExtractMaterial(mid))
            {
                resolved = true;
                break;
            }
        }

        // 3. 若部件未显式挂接属性，按模型材料库名称匹配或工程材料关键字智能继承
        if (!resolved)
        {
            const QString combinedName = info.cleanPartName + QLatin1Char(' ') + info.subAssemblyName;
            for (int mid : matMgr.getAllMatID())
            {
                auto mat = matMgr.getMaterialData(mid);
                if (!mat)
                    continue;
                const QString mName = mat->getMaterialName().trimmed();
                if (!mName.isEmpty() && combinedName.contains(mName, Qt::CaseInsensitive))
                {
                    if (tryExtractMaterial(mid))
                    {
                        resolved = true;
                        break;
                    }
                }
            }
            if (!resolved)
            {
                inferMaterialByKeywords(combinedName, info.materialName, info.densityKgMm3);
            }
        }
        if (info.materialName.isEmpty())
            info.materialName = QStringLiteral("缺省结构材料");

        return info;
    }

    int mMotionBodyBatchPanel::batchCreateMotionBodies(const std::vector<int>& partIds, QStringList* skippedNames)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return 0;
        BodyBatchInheritOptions defaultOpts;
        defaultOpts.groupMode = BodyBatchInheritOptions::GroupMode::PerPart;
        defaultOpts.inheritCadMaterial = true;
        defaultOpts.inheritAssemblyTag = true;
        defaultOpts.skipEmptyAssemblyShell = true;
        defaultOpts.autoFixBaseFrame = false;
        defaultOpts.fallbackDensityKgMm3 = 7.85e-6;
        return batchCreateMotionBodiesEx(getCVM->getModelData(), partIds, defaultOpts, skippedNames, nullptr);
    }

    int mMotionBodyBatchPanel::batchCreateMotionBodiesEx(ModelData::mModelData* model,
                                                         const std::vector<int>& partIds,
                                                         const BodyBatchInheritOptions& options,
                                                         QStringList* skippedNames,
                                                         std::vector<int>* outCreatedBodyIds)
    {
        if (outCreatedBodyIds)
            outCreatedBodyIds->clear();
        if (!model)
            return 0;

        auto modelProxy = MxMotionExt::mxMotionModel(model);
        auto& manager = modelProxy->getManager<mMotionBodyManager>(Physical_MotionBody);
        auto& mapRelation = modelProxy->getMapRelationManager();
        auto* meshData = model->getMeshData();
        if (!meshData)
            return 0;

        auto& rec = MxMotionExt::MotionModelStore::instance().ensure(model);
        MxMotionExt::syncRecordToDocument(model, rec);

        // 收集已归属其它运动体的部件集 + 已占用运动体名
        QSet<int> ownedParts;
        QStringList usedNames;
        for (int bodyId : modelProxy->getAllPhyID(Physical_MotionBody))
        {
            usedNames << manager.getNameByID(bodyId);
            const auto owned = mMotionRefMap::getSet(Physical_MotionBody, bodyId, Physical_Part);
            for (int pid : owned)
                ownedParts.insert(pid);
        }

        struct PendingGroup
        {
            QString preferredName;
            QString subAssemblyName;
            QString assemblyPath;
            std::vector<CadPartInheritedInfo> parts;
        };

        std::vector<PendingGroup> groups;
        std::map<QString, std::size_t> subAsmIndex;

        for (int partId : partIds)
        {
            if (partId <= 0)
                continue;
            if (ownedParts.contains(partId))
            {
                if (skippedNames)
                    skippedNames->append(meshData->getPartNameByPartId(partId));
                continue;
            }

            CadPartInheritedInfo info = inspectPartCadAttributes(model, partId, options.fallbackDensityKgMm3);
            if (!options.inheritCadMaterial)
            {
                info.densityKgMm3 = normalizeDensityKgMm3(options.fallbackDensityKgMm3);
                info.materialName = QStringLiteral("统一设定密度");
            }
            if (options.skipEmptyAssemblyShell && !info.hasValidGeometry)
                continue;

            if (options.groupMode == BodyBatchInheritOptions::GroupMode::PerSubAssembly
                && !info.subAssemblyName.isEmpty())
            {
                const auto it = subAsmIndex.find(info.subAssemblyName);
                if (it != subAsmIndex.end())
                {
                    groups[it->second].parts.push_back(std::move(info));
                }
                else
                {
                    PendingGroup g;
                    g.preferredName = info.subAssemblyName;
                    g.subAssemblyName = info.subAssemblyName;
                    g.assemblyPath = info.assemblyPath;
                    g.parts.push_back(std::move(info));
                    subAsmIndex.emplace(g.subAssemblyName, groups.size());
                    groups.push_back(std::move(g));
                }
            }
            else
            {
                PendingGroup g;
                g.preferredName = info.cleanPartName;
                g.subAssemblyName = info.subAssemblyName;
                g.assemblyPath = info.assemblyPath;
                g.parts.push_back(std::move(info));
                groups.push_back(std::move(g));
            }
            ownedParts.insert(partId);
        }

        int created = 0;
        QVector<int> createdIds;
        auto* geoMgr = model->getGeoEngineDataMgr();

        for (const auto& grp : groups)
        {
            if (grp.parts.empty())
                continue;

            const QString base = grp.preferredName.isEmpty() ? QStringLiteral("运动体") : grp.preferredName;
            QString name = base;
            int suffix = 1;
            while (usedNames.contains(name))
                name = QStringLiteral("%1-%2").arg(base).arg(++suffix);
            usedNames << name;

            auto* body = new mMotionBody(manager.createID());
            body->setName(name);
            if (options.autoFixBaseFrame && isLikelyBaseFrameName(base))
                body->setIsFixed(true);

            modelProxy->addPhysicalField<mMotionBody>(body);

            QJsonArray cadPartNamesArr;
            int singleMatId = -1;
            for (std::size_t i = 0; i < grp.parts.size(); ++i)
            {
                const auto& pi = grp.parts[i];
                mapRelation.appendMapRelation({Physical_MotionBody, body->getId()}, {Physical_Part, pi.partId});
                cadPartNamesArr.append(pi.rawPartName);
                if (i == 0)
                    singleMatId = pi.matchedMaterialId;
                else if (singleMatId != pi.matchedMaterialId)
                    singleMatId = -1;
            }
            if (singleMatId >= 0)
                mMotionRefMap::set(Physical_MotionBody, body->getId(), Physical_Material, MapRelation_None, singleMatId);

            // 按各部件真实继承密度计算组合质心、总质量与平行轴定理合成惯量张量
            if (geoMgr)
            {
                struct PartMassItem
                {
                    GeoNeutralData::GeoSolidMass props;
                };
                std::vector<PartMassItem> partMasses;
                double totalMass = 0.0;
                double wx = 0.0, wy = 0.0, wz = 0.0;

                for (const auto& pi : grp.parts)
                {
                    try
                    {
                        const GeoNeutralData::GeoSolidMass gp =
                            geoMgr->engine().calcCalculatePartMass({pi.partId}, pi.densityKgMm3);
                        if (gp.mass > 1e-12 && std::isfinite(gp.mass))
                        {
                            partMasses.push_back({gp});
                            totalMass += gp.mass;
                            wx += gp.mass * gp.centroid.x();
                            wy += gp.mass * gp.centroid.y();
                            wz += gp.mass * gp.centroid.z();
                        }
                    }
                    catch (...)
                    {
                    }
                }

                if (totalMass > 1e-12 && !partMasses.empty())
                {
                    const double cx = wx / totalMass;
                    const double cy = wy / totalMass;
                    const double cz = wz / totalMass;
                    double Ixx = 0.0, Iyy = 0.0, Izz = 0.0;
                    double Ixy = 0.0, Ixz = 0.0, Iyz = 0.0;

                    for (const auto& pm : partMasses)
                    {
                        const double m = pm.props.mass;
                        const double dx = pm.props.centroid.x() - cx;
                        const double dy = pm.props.centroid.y() - cy;
                        const double dz = pm.props.centroid.z() - cz;
                        Ixx += pm.props.Ixx + m * (dy * dy + dz * dz);
                        Iyy += pm.props.Iyy + m * (dx * dx + dz * dz);
                        Izz += pm.props.Izz + m * (dx * dx + dy * dy);
                        Ixy += pm.props.Ixy - m * dx * dy;
                        Ixz += pm.props.Ixz - m * dx * dz;
                        Iyz += pm.props.Iyz - m * dy * dz;
                    }

                    body->setMass(totalMass);
                    body->setCenterOfMass(QVector3D(static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(cz)));
                    body->setInertia({Ixx, Iyy, Izz, Ixy, Ixz, Iyz});
                }
            }

            // 写入 CAD 装配分组与材料密度继承扩展属性，供树、快速向导与求解器追溯
            QJsonObject extFields;
            if (options.inheritAssemblyTag && !grp.subAssemblyName.isEmpty())
            {
                extFields.insert(QStringLiteral("assemblyGroup"), grp.subAssemblyName);
                extFields.insert(QStringLiteral("assemblyPath"), grp.assemblyPath);
            }
            extFields.insert(QStringLiteral("cadPartNames"), cadPartNamesArr);
            extFields.insert(QStringLiteral("inheritedMaterial"), grp.parts.front().materialName);
            extFields.insert(QStringLiteral("densityKgMm3"), grp.parts.front().densityKgMm3);
            MxMotionExt::setRecordExtensionFields(model, rec, QStringLiteral("bodies"), body->getId(), extFields);

            createdIds.push_back(body->getId());
            if (outCreatedBodyIds)
                outCreatedBodyIds->push_back(body->getId());
            ++created;
        }

        if (!createdIds.isEmpty())
            emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionBodyBatchSig(createdIds);
        return created;
    }

    BodyBatchInheritOptions mMotionBodyBatchPanel::currentOptionsFromUi() const
    {
        BodyBatchInheritOptions opts;
        if (m_cmbGroupMode)
            opts.groupMode = static_cast<BodyBatchInheritOptions::GroupMode>(m_cmbGroupMode->currentData().toInt());
        opts.inheritCadMaterial = !m_chkInheritMaterial || m_chkInheritMaterial->isChecked();
        opts.inheritAssemblyTag = true;
        opts.skipEmptyAssemblyShell = true;
        opts.autoFixBaseFrame = m_chkAutoFixBase && m_chkAutoFixBase->isChecked();
        opts.fallbackDensityKgMm3 = normalizeDensityKgMm3(
            MxMotionExt::evalMotionCalcOrDefault(m_spbFallbackDensity, 7.85e-6), 7.85e-6);
        return opts;
    }

    void mMotionBodyBatchPanel::updateInheritSummaryLabel()
    {
        if (!m_lblInheritSummary)
            return;
        const std::vector<int> pids = listPartIds();
        if (pids.empty() || !getCVM || !getCVM->getModelData())
        {
            const QString txt = QStringLiteral("已选 0 个部件（支持视口点选或右侧一键全选）");
            m_lblInheritSummary->setText(txt);
            m_lblInheritSummary->setToolTip(txt);
            return;
        }
        auto* model = getCVM->getModelData();
        QSet<QString> asmGroups;
        QSet<QString> matNames;
        const double fallbackRho = normalizeDensityKgMm3(
            MxMotionExt::evalMotionCalcOrDefault(m_spbFallbackDensity, 7.85e-6), 7.85e-6);
        for (int pid : pids)
        {
            const auto info = inspectPartCadAttributes(model, pid, fallbackRho);
            if (!info.subAssemblyName.isEmpty())
                asmGroups.insert(info.subAssemblyName);
            if (!info.materialName.isEmpty())
                matNames.insert(info.materialName);
        }
        const QString summary = QStringLiteral("已选 %1 件 | 子装配 %2 组 | 材质: %3")
                                    .arg(pids.size())
                                    .arg(asmGroups.size())
                                    .arg(QStringList(matNames.values()).join(QStringLiteral("/")));
        m_lblInheritSummary->setText(summary);
        m_lblInheritSummary->setToolTip(summary);
    }

    void mMotionBodyBatchPanel::slot_allPartBtn()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || !MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData())
            return;
        auto* model = getCVM->getModelData();
        auto* meshData = model->getMeshData();
        m_listPart->clear();
        for (int pid : collectAllValidCadPartIds(model))
        {
            const QString name = meshData->getPartNameByPartId(pid);
            if (!name.isEmpty())
                m_listPart->addItem(name);
        }
        syncPickSetToList();
        updateInheritSummaryLabel();
    }

    void mMotionBodyBatchPanel::slot_addPartBtn()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || !MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData())
            return;

        QStringListModel* tempModel = new QStringListModel(this);
        tempModel->setStringList(MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData()->getAllPartNames());

        QListWidgetItem* newItem = new QListWidgetItem();
        m_listPart->insertItem(0, newItem);

        QLineEdit* editor = new QLineEdit(m_listPart);
        m_listPart->setItemWidget(newItem, editor);
        editor->setFocus();

        QCompleter* completer = new QCompleter(tempModel, editor);
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setFilterMode(Qt::MatchContains);
        completer->setCompletionMode(QCompleter::PopupCompletion);
        editor->setCompleter(completer);
        completer->complete();

        QPointer<QLineEdit> editorGuard(editor);
        auto finishFlag = std::make_shared<bool>(false);
        auto nameInList = [this](const QString& text) {
            for (int i = 0; i < m_listPart->count(); ++i)
            {
                QListWidgetItem* other = m_listPart->item(i);
                if (other != nullptr && other->text() == text && m_listPart->itemWidget(other) == nullptr)
                    return true;
            }
            return false;
        };

        auto finishEditing = [=]() {
            if (*finishFlag) return;
            *finishFlag = true;

            const QString text = editorGuard ? editorGuard->text().trimmed() : QString();
            const int row = m_listPart->row(newItem);
            const bool valid = !text.isEmpty()
                && getCVM && MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData()
                && MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData()->getPartIdByPartName(text) != -1
                && !nameInList(text);
            if (valid)
            {
                newItem->setText(text);
                m_listPart->removeItemWidget(newItem);
                syncPickSetToList();
                updateInheritSummaryLabel();
            }
            else if (row >= 0)
            {
                m_listPart->takeItem(row);
                delete newItem;
            }
            if (editorGuard)
                editorGuard->deleteLater();
            tempModel->deleteLater();
        };
        connect(editor, &QLineEdit::editingFinished, this, finishEditing);
    }

    void mMotionBodyBatchPanel::slot_reducePartBtn()
    {
        for (QListWidgetItem* item : m_listPart->selectedItems())
        {
            m_listPart->takeItem(m_listPart->row(item));
            delete item;
        }
        syncPickSetToList();
        updateInheritSummaryLabel();
    }

    void mMotionBodyBatchPanel::slot_clearPartBtn()
    {
        m_listPart->clear();
        syncPickSetToList();
        updateInheritSummaryLabel();
    }

    void mMotionBodyBatchPanel::slot_ok()
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return;

        QStringList skipped;
        const BodyBatchInheritOptions opts = currentOptionsFromUi();
        std::vector<int> targetParts = listPartIds();
        if (targetParts.empty())
            targetParts = collectAllValidCadPartIds(getCVM->getModelData());

        const int created = batchCreateMotionBodiesEx(getCVM->getModelData(), targetParts, opts, &skipped, nullptr);

        QString msg = QStringLiteral("已继承 CAD 属性创建 %1 个运动体").arg(created);
        if (!skipped.isEmpty())
            msg += QStringLiteral("；跳过已归属部件：%1").arg(skipped.join(QStringLiteral(", ")));
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(msg);

        uneditBatchPanel();
        if (auto* host = MechCommon::panelHostRef())
            host->unEditInfoWindow();
    }

    void mMotionBodyBatchPanel::slot_cancel()
    {
        uneditBatchPanel();
        if (auto* host = MechCommon::panelHostRef())
            host->unEditInfoWindow();
    }

    std::vector<int> mMotionBodyBatchPanel::listPartIds() const
    {
        std::vector<int> ids;
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || !MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData())
            return ids;
        auto meshData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getMeshData();
        for (int i = 0; i < m_listPart->count(); ++i)
        {
            QListWidgetItem* item = m_listPart->item(i);
            if (item == nullptr || m_listPart->itemWidget(item) != nullptr)
                continue;
            const int partId = meshData->getPartIdByPartName(item->text());
            if (partId != -1)
                ids.push_back(partId);
        }
        return ids;
    }

    void mMotionBodyBatchPanel::syncPickSetToList()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        if (conn_geo)
            disconnect(conn_geo);

        MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
        const auto current = MechPreData::getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        const std::vector<int> want = listPartIds();
        QSet<int> currentSet;
        for (int id : current)
            currentSet.insert(id);
        QSet<int> wantSet;
        for (int id : want)
            wantSet.insert(id);

        std::vector<int> toRemove;
        for (int id : currentSet)
        {
            if (!wantSet.contains(id))
                toRemove.push_back(id);
        }
        std::vector<int> toAdd;
        for (int id : wantSet)
        {
            if (!currentSet.contains(id))
                toAdd.push_back(id);
        }
        if (!toRemove.empty())
            MechPreData::reducePreWidgetSelectPartID(getCVM->getPreRenderWidget(), toRemove);
        if (!toAdd.empty())
            MechPreData::addPreWidgetSelectPartID(getCVM->getPreRenderWidget(), toAdd);
        MechPreData::UpdatePreWidgetHighlight(getCVM->getPreRenderWidget());
        MxMotionExt::suppressDefaultPartBoxHighlight(getCVM->getPreRenderWidget());
        refreshBatchSurfaceHighlight();
        getCVM->getPreRenderWidget()->updatePaint();

        conn_geo = connect(getCVM->getPreRenderWidget()->getSelectionContainer(),
            &mxr::SelectionDataContainer::ReadyToReadContainer, this, &mMotionBodyBatchPanel::slot_finishedPick);
        m_lastPickPartData = MechPreData::getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
    }

    void mMotionBodyBatchPanel::slot_finishedPick()
    {
        if (!getCVM || !getCVM->getPreRenderWidget() || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || !isEditing())
            return;

        const auto partIds = MechPreData::getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        auto meshData = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getMeshData();
        if (!meshData)
            return;
        QSet<QString> prevSel;
        for (QListWidgetItem* it : m_listPart->selectedItems())
        {
            if (it)
                prevSel.insert(it->text().trimmed());
        }
        {
            const QSignalBlocker blocker(m_listPart);
            m_listPart->clear();
            for (int id : partIds)
            {
                const QString name = meshData->getPartNameByPartId(id);
                if (!name.isEmpty())
                {
                    auto* item = new QListWidgetItem(name, m_listPart);
                    if (prevSel.contains(name.trimmed()))
                        item->setSelected(true);
                }
            }
        }
        m_lastPickPartData = partIds;
        updateInheritSummaryLabel();
        MxMotionExt::suppressDefaultPartBoxHighlight(getCVM->getPreRenderWidget());
        refreshBatchSurfaceHighlight();
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionBodyBatchPanel::activatePartPick()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        syncPickSetToList();
        m_listPart->setToolTip(QStringLiteral("部件拾取已激活：视口点选/框选加入部件，右键取消移除；点击列表行可以青蓝色异色高亮该部件"));
    }

    void mMotionBodyBatchPanel::clearPartSelection()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* w = getCVM->getPreRenderWidget();
        const auto selIds = MechPreData::getPreWidgetSelectPartID(w);
        if (selIds.empty())
        {
            MxMotionExt::suppressDefaultPartBoxHighlight(w);
            m_lastPickPartData.clear();
            return;
        }
        if (conn_geo)
            disconnect(conn_geo);
        MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
        MechPreData::reducePreWidgetSelectPartID(w, selIds);
        MechPreData::UpdatePreWidgetHighlight(w);
        MxMotionExt::suppressDefaultPartBoxHighlight(w);
        w->updatePaint();
        m_lastPickPartData.clear();
    }

    void mMotionBodyBatchPanel::scheduleBatchSurfaceHighlightSync()
    {
        if (!isEditing())
            return;
        if (m_surfaceSyncTimer)
            m_surfaceSyncTimer->start(0);
        QTimer::singleShot(25, this, [this]() {
            if (isEditing())
                refreshBatchSurfaceHighlight();
            });
    }

    void mMotionBodyBatchPanel::refreshBatchSurfaceHighlight()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* widget = getCVM->getPreRenderWidget();
        if (!isEditing())
        {
            clearBatchSurfaceHighlight();
            return;
        }

        const std::vector<int> allIds = listPartIds();
        const std::set<int> allSet(allIds.begin(), allIds.end());
        std::set<int> selSet;
        if (m_listPart && getCVM->getModelData())
        {
            if (auto* meshData = MxMotionExt::mxMotionModel(getCVM->getModelData())->getMeshData())
            {
                for (QListWidgetItem* item : m_listPart->selectedItems())
                {
                    if (!item || m_listPart->itemWidget(item) != nullptr)
                        continue;
                    const int pid = meshData->getPartIdByPartName(item->text().trimmed());
                    if (pid != -1 && allSet.count(pid) > 0)
                        selSet.insert(pid);
                }
            }
        }
        std::vector<int> unselIds;
        std::vector<int> selIds(selSet.begin(), selSet.end());
        for (int pid : allIds)
        {
            if (selSet.count(pid) == 0)
                unselIds.push_back(pid);
        }
        MxMotionExt::clearPartSurfaceHighlightLayer(widget, "MotionBodyBatchAssignedSurface");
        MxMotionExt::renderNativePickedPartSurfaces(widget, unselIds);
        MxMotionExt::renderPartSurfaceHighlightLayer(
            widget, "MotionBodyBatchSelectedSurface", selIds, QColor(0, 150, 255), -2.0f);
        widget->updatePaint();
    }

    void mMotionBodyBatchPanel::clearBatchSurfaceHighlight()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto* widget = getCVM->getPreRenderWidget();
        MxMotionExt::suppressDefaultPartBoxHighlight(widget);
        MxMotionExt::clearPartSurfaceHighlightLayer(widget, "MotionBodyBatchAssignedSurface");
        MxMotionExt::clearPartSurfaceHighlightLayer(widget, "MotionBodyBatchSelectedSurface");
        widget->updatePaint();
    }

    void mMotionBodyBatchPanel::connectSig()
    {
        disconnectSig();
        connect(MechPreData::mViewportModelManager::getInstance(),
            &MechPreData::mViewportModelManager::currentViewportChanged,
            this, &mMotionBodyBatchPanel::slot_subWindowActivated);
    }

    void mMotionBodyBatchPanel::disconnectSig()
    {
        disconnect(MechPreData::mViewportModelManager::getInstance(),
            &MechPreData::mViewportModelManager::currentViewportChanged,
            this, &mMotionBodyBatchPanel::slot_subWindowActivated);
        if (conn_geo)
            disconnect(conn_geo);
    }

    bool mMotionBodyBatchPanel::eventFilter(QObject* obj, QEvent* ev)
    {
        if (obj == m_listPart->viewport() && ev->type() == QEvent::MouseButtonPress && isEditing())
            activatePartPick();
        else if (obj == this && ev->type() == QEvent::Show && isEditing())
            scheduleBatchSurfaceHighlightSync();
        return mPanelBase::eventFilter(obj, ev);
    }

    void mMotionBodyBatchPanel::slot_subWindowActivated(int viewportID)
    {
        Q_UNUSED(viewportID);
    }
}
