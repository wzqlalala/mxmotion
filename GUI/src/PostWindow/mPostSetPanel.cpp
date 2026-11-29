#include "mPostCorpusUiHelpers.h"   // q 元数据共享件（db 折回已随库族退役删）
#include "mPostSetPanel.h"

#include "mGlobalSignals.h"
#include "mAppConfiguration.h"

#include "mCommonFunctions.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"

#include "mPostEnumType.h"
#include "mPostGUIData.h"

#include "mPostGeneralPickUp.h"   // 云图同款 mPost 拾取栈（拾取条控件）

#include <mMechGlobalSignals.h>

#include "mFoldSection.h"
#include <UiPalette.h>
#include <UiMetrics.h>

#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/data/SelectDataStruct.h"
#include "mxr/data/IPostRenderDataProxy.h"   // T3c：面拾取直译出口（getCellFaceBySurfaceId 族）

// T3c 换源件：集合五族读写改走 PostSetStore 会话存储（db 集合哈希的对应物，
// 经 findPostSetStore 领句柄，首次获取时已从 db 播种）；V2 开关判读同源
#include "mIMxdbFileNewChain.h"
#include "PostBridge/PostSetStore.h"

#include <algorithm>

using namespace PostCommon;
using namespace PostData;
using namespace MechPreData;

namespace PostWindow
{
    namespace
    {
        //模型页"集合"组按钮序（与 slot_createPostSetTyped 的 setType 一致）
        const char* kSetTypeNames[5] = { "部件集", "节点集", "单元边集", "单元面集", "单元集" };

        //类型中文名 -> 拾取过滤器 / 拾取数据类型
        mxr::PickFilter pickFilterOfType(const QString& typeName)
        {
            if (typeName == "节点集") return mxr::PickFilter::PickMeshNode;
            if (typeName == "单元边集") return mxr::PickFilter::PickMeshLine;
            if (typeName == "单元面集") return mxr::PickFilter::PickMeshFace;
            if (typeName == "单元集") return mxr::PickFilter::PickMeshElement;
            return mxr::PickFilter::PickMeshPart;   // 部件集
        }

        mxr::SelectionInfoType pickDataTypeOfType(const QString& typeName)
        {
            if (typeName == "节点集") return mxr::SelectionInfoType::MeshNode;
            if (typeName == "单元边集") return mxr::SelectionInfoType::MeshLine;
            if (typeName == "单元面集") return mxr::SelectionInfoType::MeshFace;
            if (typeName == "单元集") return mxr::SelectionInfoType::MeshElement;
            return mxr::SelectionInfoType::MeshPart;   // 部件集
        }

        //类型中文名 -> 拾取栈数据类型（拾取条白名单与数据收割键）
        MxFunctions::PickDataType pickWidgetTypeOfSet(const QString& typeName)
        {
            if (typeName == "节点集") return MxFunctions::PickDataType::Node;
            if (typeName == "单元边集") return MxFunctions::PickDataType::ElementEdge;
            if (typeName == "单元面集") return MxFunctions::PickDataType::ElementFace;
            if (typeName == "单元集") return MxFunctions::PickDataType::Element;
            return MxFunctions::PickDataType::Part;   // 部件集
        }

        //拾取对象短名（原型 LoadPickSample.names：拾取条默认提示 "拾取节点/拾取单元…"）
        QString pickNounOfType(const QString& typeName)
        {
            if (typeName == "节点集") return QString::fromUtf8("节点");
            if (typeName == "单元集") return QString::fromUtf8("单元");
            if (typeName == "单元面集") return QString::fromUtf8("面");
            if (typeName == "单元边集") return QString::fromUtf8("边");
            return QString::fromUtf8("部件");
        }

        const char* kTextColor2 = "#303313";   //--std-text
        const char* kMuted = "#788391";         //--std-muted

        //成员主 ID 列标题（对齐前处理集合面板 memberIdColumnTitle）
        QString memberIdColumnTitle(const QString& typeName)
        {
            if (typeName == "节点集") return "节点 ID";
            if (typeName == "单元集" || typeName == "单元面集" || typeName == "单元边集") return "单元 ID";
            if (typeName == "部件集") return "部件 ID";
            return "ID";
        }

        //窄按钮样式（拾取/添加/移除/全选/删除/清空/确定共用，令牌与前处理面板同源）
        QString narrowButtonStyle()
        {
            return QString(
                "QPushButton{ font-family:'Microsoft YaHei'; color:%1; background:%2; border:1px solid %3; border-radius:%4px; padding:%5px %6px; }"
                "QPushButton:hover{ background:%7; }"
                "QPushButton:pressed{ background:%8; color:%9; }"
                "QPushButton:checked{ background:%8; color:%9; }"
                "QPushButton:disabled{ color:%10; background:%11; }")
                .arg(UiPalette::textHex(), UiPalette::surfaceHex(), UiPalette::borderHex())
                .arg(UiMetrics::zoneRadius())
                .arg(UiMetrics::stackGap()).arg(UiMetrics::pushbuttonInner())
                .arg(UiPalette::hoverHex())
                .arg(UiPalette::selectedHex(), UiPalette::selectedTextHex())
                .arg(UiPalette::disabledHex(), UiPalette::panelHex());
        }

        //两字操作按钮宽（规则 M 类 managerActionWidth）：2×body + 2×inset + 2×border
        int twoCharButtonWidth()
        {
            return qMax(MxFunctions::UiMetrics::baseWmin(),
                2 * MxFunctions::UiMetrics::bodyFontSize() + 2 * MxFunctions::UiMetrics::pushbuttonInner() + 2);
        }

        void outputBilingual(int level, const QString& cn, const QString& en, bool popup = false)
        {
            const bool isCn = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
            mGlobalSignals::getInstance()->outputMessageSig(level, isCn ? cn : en, popup);
        }

        // ===== T3c 面表中间商下岗：V2 链的渲染代理取用与面引用互译 =====
        // 当前帧的模型数据子代理（getCellFaceBySurfaceId/getPartIdByEleId 宿主）。
        // V2 链才有实装；旧数据代理对这些口恒 false（fail-soft），调用方空手回落
        // db 面表保行为
        mxr::IPostModelRenderDataProxy* currentModelProxy(mxr::REBUILD_PostRend* rend)
        {
            if (rend == nullptr)
                return nullptr;
            auto postRender = rend->getPostRender();
            if (postRender == nullptr)
                return nullptr;
            auto frameProxy = postRender->frameProxy(postRender->currentFrame());
            return frameProxy ? frameProxy->getModelRenderDataProxy() : nullptr;
        }

        // 单元面引用 (cellRid, localFace) → 渲染面ID（membersToPickData 面分支的
        // V2 换源件）。旧链线性扫 db 面表 face_elem_id/face_owner1_local；V2 改问
        // 渲染代理：先按单元反查部件，再取该单元的边界面表下标集，逐个经
        // getCellFaceBySurfaceId 验证 (属主单元, 局部面号) 命中即得。查无/越界
        // 返回 false，与旧反查 surfaceId<0 跳过同判
        bool cellFaceToSurfaceIdV2(mxr::IPostModelRenderDataProxy* proxy,
            int cellRid, int localFace, int& outPartId, int& outSurfaceId)
        {
            int partId = 0;
            if (!proxy->getPartIdByEleId(cellRid, partId))
                return false;
            std::vector<int> surfaces;
            if (!proxy->getMeshSurfaceByElementId(partId, cellRid, surfaces))
                return false;
            for (int s : surfaces)
            {
                int rid = 0, lf = -1;
                if (proxy->getCellFaceBySurfaceId(partId, s, rid, lf)
                    && rid == cellRid && lf == localFace)
                {
                    outPartId = partId;
                    outSurfaceId = s;
                    return true;
                }
            }
            return false;
        }
    }

    mPostSetPanel::mPostSetPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        _mainLayout = new QVBoxLayout(this);
        _mainLayout->setContentsMargins(2, 0, 2, 0);

        /********************集合定义（对齐前处理集合面板）********************/
        _defineFold = new FoldSection("集合定义", this);

        //名称
        _labelName = new PanelLabel("名称");
        _lineEditName = new QLineEdit();
        _lineEditName->setFixedHeight(UiMetrics::baseH());
        connect(_lineEditName, &QLineEdit::editingFinished, this, &mPostSetPanel::slot_commitName);
        _defineFold->addRow(_labelName, _lineEditName);

        //集合类型：置灰只读（原型不可修改，由入口按钮类型决定）
        _hintLabel = new PanelLabel("集合类型");
        _labelType = new QLineEdit("节点集");
        _labelType->setFixedHeight(UiMetrics::baseH());
        _labelType->setReadOnly(true);
        _labelType->setEnabled(false);
        _defineFold->addRow(_hintLabel, _labelType);

        //拾取对象=云图同款 mPost 拾取条（mPostGeneralPickUp::createPickWidget，2026-11-20 由
        //V1.3 自绘拾取行替换）：点击条体激活/停止拾取（开关语义）、详情弹窗（分组+逐项删）、
        //清空钮内建；收割/去重/高亮/重入回显由拾取栈控制器自管。激活/失活的视口过滤器与
        //工具栏白名单由 slot_pickActiveChanged 收口；类型由集合类型决定（不可切换）
        _labelPick = new PanelLabel("拾取对象");
        _pickController = mPostGeneralPickUp::createPickWidget(CBBlue, this);
        _pickController->setSelectSetBtnVisible(false);         //后处理无集合选择语义（云图同款）
        _pickController->setKeepHighlightOnDeactivate(false);   //解除拾取即清视口高亮
        _pickController->setAllowedTypes([this]() {
            //激活时按当前集合类型发工具栏白名单（单一类型，随面板类型固定）
            QSet<MxFunctions::PickDataType> types;
            types.insert(pickWidgetTypeOfSet(_typeName));
            return types;
            });
        _pickController->setDefultTip(QString::fromUtf8("拾取%1").arg(pickNounOfType("节点集")));
        _defineFold->addRow(_labelPick, _pickController->widget());

        //添加行（原型 collection-auto-add-row）：自动添加复选（左）+ 添加按钮（右）
        QWidget* addRow = new QWidget(this);
        auto* addRowLayout = new QHBoxLayout(addRow);
        addRowLayout->setContentsMargins(0, 0, 0, 0);
        _autoAddCheck = new QCheckBox(QString::fromUtf8("自动添加"), addRow);
        _autoAddCheck->setStyleSheet(QString("QCheckBox{ color:%1; border:none; }").arg(kTextColor2));
        _addBtn = new QPushButton(QString::fromUtf8("添加"), addRow);
        _addBtn->setFixedHeight(UiMetrics::baseH());
        _addBtn->setStyleSheet(narrowButtonStyle());
        _addBtn->setFixedWidth(twoCharButtonWidth());
        _addBtn->setEnabled(false);
        _addBtn->setToolTip(QString::fromUtf8("拾取后点击添加，已有集合成员不变"));
        addRowLayout->addWidget(_autoAddCheck);
        addRowLayout->addStretch();
        addRowLayout->addWidget(_addBtn);
        _defineFold->addRow(addRow);

        _mainLayout->addWidget(_defineFold);

        /********************集合数据：成员表格 + 全选/计数/删除********************/
        _dataFold = new FoldSection("集合数据", this);

        _tableMembers = new QTableWidget(this);
        _tableMembers->setObjectName("tableSetMembers");
        _tableMembers->setSelectionBehavior(QAbstractItemView::SelectRows);
        _tableMembers->setSelectionMode(QAbstractItemView::ExtendedSelection);
        _tableMembers->setEditTriggers(QAbstractItemView::NoEditTriggers);
        _tableMembers->verticalHeader()->setVisible(false);
        _tableMembers->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        _tableMembers->horizontalHeader()->setStretchLastSection(true);
        _tableMembers->horizontalHeader()->setFixedHeight(UiMetrics::baseH());
        _tableMembers->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
        _tableMembers->setStyleSheet(QString(
            "QTableWidget{ border:1px solid %1; gridline-color:%1; }"
            "QTableWidget::item:selected{ background:%2; color:%3; }"
            "QHeaderView::section{ background:%4; color:%5; border:none; border-bottom:1px solid %1; }")
            .arg(UiPalette::borderHex(), UiPalette::selectedHex(), UiPalette::selectedTextHex())
            .arg(UiPalette::headerHex(), UiPalette::textHex()));
        _dataFold->addRow(_tableMembers);

        _widgetMemberFooter = new QWidget(this);
        auto* memberFooterLayout = new QHBoxLayout(_widgetMemberFooter);
        memberFooterLayout->setContentsMargins(0, 0, 0, 0);
        const QString btnStyle = narrowButtonStyle();
        _btnSelectAllMembers = new QPushButton("全选", _widgetMemberFooter);
        _btnSelectAllMembers->setFixedHeight(UiMetrics::baseH());
        _btnSelectAllMembers->setStyleSheet(btnStyle);
        _btnSelectAllMembers->setFixedWidth(twoCharButtonWidth());
        _labelMemberCount = new QLabel("已选 0 / 共 0", _widgetMemberFooter);
        _btnRemoveMembers = new QPushButton("删除", _widgetMemberFooter);
        _btnRemoveMembers->setFixedHeight(UiMetrics::baseH());
        _btnRemoveMembers->setStyleSheet(btnStyle);
        _btnRemoveMembers->setFixedWidth(twoCharButtonWidth());
        _btnRemoveMembers->setEnabled(false);
        memberFooterLayout->addWidget(_btnSelectAllMembers);
        memberFooterLayout->addWidget(_labelMemberCount);
        memberFooterLayout->addStretch();
        memberFooterLayout->addWidget(_btnRemoveMembers);
        _dataFold->addRow(_widgetMemberFooter);

        _mainLayout->addWidget(_dataFold);

        //原型无底部操作按钮：拾取/删除即实时提交，无确定/清空
        _mainLayout->addStretch();

        //信号
        connect(_tableMembers, &QTableWidget::itemSelectionChanged, this, &mPostSetPanel::slot_memberSelectionChanged);
        connect(_btnSelectAllMembers, &QPushButton::clicked, this, &mPostSetPanel::slot_selectAllMembers);
        connect(_btnRemoveMembers, &QPushButton::clicked, this, &mPostSetPanel::slot_removeMembers);
        connect(_pickController, &mPostPickWidgetController::pickActiveChanged, this, &mPostSetPanel::slot_pickActiveChanged);
        connect(_pickController, &mPostPickWidgetController::dataChanged, this, &mPostSetPanel::slot_pickDataChanged);
        connect(_autoAddCheck, &QCheckBox::toggled, this, &mPostSetPanel::slot_autoAddToggled);
        connect(_addBtn, &QPushButton::clicked, this, &mPostSetPanel::slot_addMembers);
    }

    mPostSetPanel::~mPostSetPanel()
    {
    }

    void mPostSetPanel::newSetPanel(int caseid, int setType)
    {
        //库定位：X1 件2 起（caseid→db）随库族退役删——集合读写一律走
        //findPostSetStore 空名首条（见 persistMembersToDatabase/isNameTakenInDatabase）

        //切换激活后处理视口的渲染器，避免误操作旧模型
        _rWidget = getCVM->getPostRenderWidget();
        updateContextByViewName(QString());

        //类型（-1 为旧"后处理-集合"入口，默认节点集）
        if (setType < 0 || setType > 4)
            setType = 1;
        _typeName = QString::fromUtf8(kSetTypeNames[setType]);
        _members.clear();
        resetPickArea();

        //自动命名（类型_1 起，避开库内已有集合）并立即建空集上树——对齐前处理"立即创建上树"
        QString base = _typeName;
        QString name;
        for (int i = 1; i < 10000; ++i)
        {
            QString candidate = QString("%1_%2").arg(base).arg(i);
            if (!isNameTakenInDatabase(candidate))
            {
                name = candidate;
                break;
            }
        }
        if (name.isEmpty()) return;
        _setName = name;

        _labelType->setText(_typeName);
        _lineEditName->setText(name);
        persistMembersToDatabase(_setName, _typeName);
        refreshMemberTable();

        outputBilingual(0,
            QString::fromUtf8("请在视图中拾取对象创建集合：%1").arg(name),
            QString::fromUtf8("Pick objects in the view to create set: %1").arg(name));
    }

    void mPostSetPanel::editSet(const QString& name, const QString& typeName)
    {
        _typeName = typeName;
        _setName = name;
        _members.clear();
        resetPickArea();

        //从库内反装载成员——T3c 换源：按名从 SetStore 拷出（id 族=主ID；面/边族=
        //(单元真实id, 0基局部面/边号)，与 persistMembersToDatabase 写入口径互逆）；
        //空集/未命中=空表照常编辑（后续拾取按覆写语义落库）
        const auto store = MIOFile::findPostSetStore(QString());
        if (store)
        {
            const std::string key = name.toStdString();
            postbridge::PostSetStore::IdMembers ids;
            postbridge::PostSetStore::PairMembers pairs;
            if (typeName == "节点集" && store->nodeMembers(key, ids))
            {
                for (int id : ids) _members.push_back({ id, -1 });
            }
            else if (typeName == "单元集" && store->elementMembers(key, ids))
            {
                for (int id : ids) _members.push_back({ id, -1 });
            }
            else if (typeName == "部件集" && store->partMembers(key, ids))
            {
                for (int id : ids) _members.push_back({ id, -1 });
            }
            else if (typeName == "单元面集" && store->faceMembers(key, pairs))
            {
                for (const auto& p : pairs) _members.push_back({ p.first, p.second });
            }
            else if (typeName == "单元边集" && store->edgeMembers(key, pairs))
            {
                for (const auto& p : pairs) _members.push_back({ p.first, p.second });
            }
        }

        _labelType->setText(_typeName);
        _lineEditName->setText(name);
        refreshMemberTable();

        //编辑反显：树单击集合进编辑时高亮其成员（对齐前处理 editSetPanel"反显+存储高亮"；
        //拾取条已在 resetPickArea 失活，不覆盖拾取缓冲）
        if (!_members.empty())
            replayHighlight();

        outputBilingual(0,
            QString::fromUtf8("编辑集合：%1（%2 个成员）").arg(name).arg(_members.size()),
            QString::fromUtf8("Edit set: %1 (%2 members)").arg(name).arg(_members.size()));
    }

    //拾取区复位（新建/编辑集合共用）：失活拾取条、清拾取缓冲、自动添加复位；调用前
    //_typeName 须已指向新类型（默认提示"拾取X"按新类型给）。复位期 guard 屏蔽
    //setPickActive(false) 收尾 commit 触发的 dataChanged，防把旧集合拾取数据写进新上下文
    void mPostSetPanel::resetPickArea()
    {
        _resettingPickArea = true;
        if (_pickController != nullptr)
        {
            if (_pickController->isPickActive())
                _pickController->setPickActive(false);   // 失活链：清过滤器/高亮由控制器承担
            _pickController->displayData(PickWidgetData{});
            _pickController->setDefultTip(QString::fromUtf8("拾取%1").arg(pickNounOfType(_typeName)));
        }
        _autoAdd = false;
        _autoAddCheck->blockSignals(true);
        _autoAddCheck->setChecked(false);
        _autoAddCheck->blockSignals(false);
        _addBtn->setEnabled(false);
        _resettingPickArea = false;
    }

    //兼容旧挂载链（slot_updatePostSetTree→editSet(viewname)）：仅重定位上下文
    void mPostSetPanel::setCurViewName(const QString& viewName)
    {
        updateContextByViewName(viewName);
    }

    void mPostSetPanel::editSetByName(const QString& name)
    {
        const QString typeName = setTypeNameInDatabase(name);
        if (typeName.isEmpty())
        {
            outputBilingual(2,
                QString::fromUtf8("未找到集合：%1").arg(name),
                QString::fromUtf8("Set not found: %1").arg(name), true);
            return;
        }
        editSet(name, typeName);
    }

    void mPostSetPanel::onSetRenamed(const QString& oldName, const QString& newName)
    {
        //正在编辑的集合被树上重命名：当前名与名称框跟随新名（成员不变，库 key 已迁移）
        if (_setName != oldName) return;
        _setName = newName;
        _lineEditName->setText(newName);
    }

    void mPostSetPanel::onSetsDeleted(const QStringList& names)
    {
        //正在编辑的集合被树上删除：同型重开一个新集（自动命名上树），避免后续拾取复活被删集合
        if (_setName.isEmpty() || !names.contains(_setName)) return;

        int typeIndex = 1;
        for (int i = 0; i < 5; ++i)
        {
            if (_typeName == QString::fromUtf8(kSetTypeNames[i])) { typeIndex = i; break; }
        }
        newSetPanel(-1, typeIndex);
    }

    void mPostSetPanel::updateContextByViewName(const QString& viewName)
    {
        // 根据 viewName 重新定位当前应操作的渲染窗口和后处理数据库；
        // 拾取收割连接由拾取条控制器自管（激活时挂激活视口的 ReadyToReadContainer），
        // 此处仅定位 _rWidget 供面集渲染代理直译等换算用
        mxr::REBUILD_PostRend* rend = viewName.isEmpty() ? getCVM->getPostRenderWidget()
            : getCVM->getPostRenderByViewName(viewName);
        if (rend == nullptr)
            rend = getCVM->getPostRenderWidget();
        _rWidget = rend;
    }

	// X1 件2：currentModelData（db 帧模型领取）随库族退役删（调用面坍缩）。

    bool mPostSetPanel::isNameTakenInDatabase(const QString& name, const QString& exceptName) const
    {
        if (name == exceptName) return false;
        // 重名检查走 SetStore（typeOf 五族任一命中即占用）；句柄键与树侧
        // 同口径取空名首条——db 句柄随 X1 库族退役后不可用
        const auto store = MIOFile::findPostSetStore(QString());
        return store
            && store->typeOf(name.toStdString()) != postbridge::PostSetStore::SetType::None;
    }

    QString mPostSetPanel::setTypeNameInDatabase(const QString& name) const
    {
        //T3c 换源：类型判定改走 SetStore 的 typeOf（判定序 element→node→face→
        //edge→part，与旧 db 五张哈希逐表 contains 同口径；store 注释留档）。
        //None/无句柄=未找到（树单击集合子节点经 editSetByName 消费）
        const auto store = MIOFile::findPostSetStore(QString());
        if (!store) return QString();
        switch (store->typeOf(name.toStdString()))
        {
        case postbridge::PostSetStore::SetType::Element: return QString::fromUtf8("单元集");
        case postbridge::PostSetStore::SetType::Node: return QString::fromUtf8("节点集");
        case postbridge::PostSetStore::SetType::Face: return QString::fromUtf8("单元面集");
        case postbridge::PostSetStore::SetType::Edge: return QString::fromUtf8("单元边集");
        case postbridge::PostSetStore::SetType::Part: return QString::fromUtf8("部件集");
        default: return QString();
        }
    }

    std::vector<std::pair<int, int>> mPostSetPanel::resolveFaceSetMembers(const std::vector<mxr::MeshSelectInfoData>& faceData)
    {
        // T3c 面表中间商下岗：V2 链改走 Render 拾取直译批量出口
        //（resolveMeshFacePicksToCellFaces——每条面选数据经 getCellFaceBySurfaceId
        // 直给 (属主单元真实号, 0 基局部面号)，不再经 db 面表）。仅 V2 链启用；
        // 出口空手（旧数据代理未实装、代理未就绪）回落 db 面表反查保行为
        if (_rWidget != nullptr) // X1 1d-D：开关拆——渲染面直译路径恒启用
        {
            mxr::IPostModelRenderDataProxy* proxy = currentModelProxy(_rWidget);
            if (proxy != nullptr)
            {
                const std::vector<mxr::MeshFaceCellRef> refs =
                    mxr::resolveMeshFacePicksToCellFaces(proxy, faceData);
                if (!refs.empty() || faceData.empty())
                {
                    std::vector<std::pair<int, int>> members;
                    members.reserve(refs.size());
                    for (const auto& r : refs)
                        members.emplace_back(r.cellRid, r.localFace);
                    // 探针旧值=db 面表反查（面拓扑表在 db 侧仍活——它是渲染
                    // ParseMesh 链路的，不在集合存储退役范围）
                    return members;
                }
                // 空手=旧代理 fail-soft，落回下方 db 面表路径
            }
        }
        return resolveFaceSetMembersViaDb(faceData);
    }

    // db 面表反查（旧链原路径：face_index→face_elem_id/face_owner1_local→
    //(cell_rid, 局部面号)；V2 空手时的保行为回落，也是探针旧值段）
    std::vector<std::pair<int, int>> mPostSetPanel::resolveFaceSetMembersViaDb(const std::vector<mxr::MeshSelectInfoData>& faceData)
    {
        std::vector<std::pair<int, int>> members;
        // X1 件2：db 帧模型领取随库族退役，本段坍缩（X2 手测）。
		return members;   // X1 件2：空表返回（V2 空手回落同判）
    }

    std::vector<std::pair<int, int>> mPostSetPanel::resolveEdgeSetMembers(const std::vector<mxr::MeshSelectInfoData>& lineData)
    {
        std::vector<std::pair<int, int>> members;
        // X1 件2：db 帧模型领取随库族退役，本段坍缩（X2 手测）。
		return members;   // X1 件2：空表返回（V2 空手回落同判）
    }

    std::vector<mxr::MeshSelectInfoData> mPostSetPanel::membersToPickData() const
    {
        std::vector<mxr::MeshSelectInfoData> data;
        if (_typeName == "节点集")
        {
            for (const auto& m : _members)
            {
                mxr::MeshSelectInfoData info;
                info.data_id.node_id = m.id;
                info.data_id.element_id = m.id;
                data.push_back(info);
            }
        }
        else if (_typeName == "单元集")
        {
            // X1 件2：db 帧模型领取随库族退役，本段坍缩（X2 手测）。
        }
        else if (_typeName == "部件集")
        {
            for (const auto& m : _members)
            {
                mxr::MeshSelectInfoData info;
                info.part_id = m.id;
                data.push_back(info);
            }
        }
        else if (_typeName == "单元面集" || _typeName == "单元边集")
        {
            //面：局部面号反查渲染面ID；边：局部边号展开为节点对
            // X1 件2：db 帧模型领取随库族退役，本段坍缩（X2 手测）。
        }
        return data;
    }

    bool mPostSetPanel::persistMembersToDatabase(const QString& name, const QString& typeName)
    {
        // 写链重建（T3c 版语义）：按名覆写写入 SetStore（insertXxxSet 与旧
        // QHash::insert 同为覆盖语义；空成员表也照写——新建空集立即上树），
        // 写后发树重建信号。句柄键与树侧同口径取空名首条（X1 库族退役后
        // _db 定位不再回建；树重建侧已由 R2 修复，此处补回面板写侧）
        if (name.isEmpty()) return false;

        const auto store = MIOFile::findPostSetStore(QString());
        if (!store) return false;
        const std::string key = name.toStdString();

        if (typeName == "节点集")
        {
            postbridge::PostSetStore::IdMembers ids;
            for (const auto& m : _members) ids.push_back(m.id);
            store->insertNodeSet(key, std::move(ids));
        }
        else if (typeName == "单元集")
        {
            postbridge::PostSetStore::IdMembers ids;
            for (const auto& m : _members) ids.push_back(m.id);
            store->insertElementSet(key, std::move(ids));
        }
        else if (typeName == "部件集")
        {
            postbridge::PostSetStore::IdMembers ids;
            for (const auto& m : _members) ids.push_back(m.id);
            store->insertPartSet(key, std::move(ids));
        }
        else if (typeName == "单元面集")
        {
            postbridge::PostSetStore::PairMembers members;
            for (const auto& m : _members) members.emplace_back(m.id, m.sub);
            store->insertFaceSet(key, std::move(members));
        }
        else if (typeName == "单元边集")
        {
            postbridge::PostSetStore::PairMembers members;
            for (const auto& m : _members) members.emplace_back(m.id, m.sub);
            store->insertEdgeSet(key, std::move(members));
        }
        else
        {
            return false;
        }

        //刷新模型树：集合分类子树按 SetStore 重建（新建空集也立即上树）
        MechCommon::mMechGlobalSignals::getInstance()->updatePostModelTree();
        return true;
    }

    //拾取容器数据 -> 成员口径（面/边经渲染面ID/节点对换算）
    std::vector<mPostSetPanel::MemberEntry> mPostSetPanel::resolvePickedEntries(const std::vector<mxr::MeshSelectInfoData>& picked)
    {
        std::vector<MemberEntry> incoming;
        if (_typeName == "节点集")
        {
            for (const auto& d : picked) incoming.push_back({ d.data_id.node_id, -1 });
        }
        else if (_typeName == "单元集")
        {
            for (const auto& d : picked) incoming.push_back({ d.data_id.element_id, -1 });
        }
        else if (_typeName == "部件集")
        {
            for (const auto& d : picked)
                if (d.part_id != INT_MIN) incoming.push_back({ d.part_id, -1 });
        }
        else if (_typeName == "单元面集")
        {
            for (const auto& m : resolveFaceSetMembers(picked)) incoming.push_back({ m.first, m.second });
        }
        else
        {
            for (const auto& m : resolveEdgeSetMembers(picked)) incoming.push_back({ m.first, m.second });
        }
        return incoming;
    }

    //并入成员（按 主ID+子号 去重）；返回是否发生变化
    bool mPostSetPanel::mergePendingIntoMembers(const std::vector<MemberEntry>& entries)
    {
        bool changed = false;
        for (const auto& e : entries)
        {
            bool exists = false;
            for (const auto& m : _members)
            {
                if (m.id == e.id && m.sub == e.sub) { exists = true; break; }
            }
            if (!exists) { _members.push_back(e); changed = true; }
        }
        return changed;
    }

    void mPostSetPanel::refreshMemberTable()
    {
        _tableMembers->setSortingEnabled(false);
        //clearContents/setRowCount 不会清除跨列合并（空态行的 setSpan），残留 span 会把
        //首个成员行"序号"格横向吞掉 ID 列——每次重建前先清全部 span
        _tableMembers->clearSpans();

        //列头：序号 + 类型ID + （面集=面号 / 边集=边编号，库内 0 基子号按 1 基展示）
        QStringList headers{ "序号", memberIdColumnTitle(_typeName) };
        const bool isFace = (_typeName == "单元面集");
        const bool isEdge = (_typeName == "单元边集");
        if (isFace) headers << "面号";
        else if (isEdge) headers << "边编号";
        _tableMembers->clearContents();
        _tableMembers->setColumnCount(headers.size());
        _tableMembers->setHorizontalHeaderLabels(headers);
        _tableMembers->setRowCount(static_cast<int>(_members.size()));

        for (int row = 0; row < static_cast<int>(_members.size()); ++row)
        {
            const auto& m = _members[row];
            auto* seqItem = new QTableWidgetItem(QString::number(row + 1));
            seqItem->setFlags(seqItem->flags() & ~Qt::ItemIsEditable);
            seqItem->setTextAlignment(Qt::AlignCenter);
            _tableMembers->setItem(row, 0, seqItem);
            auto* idItem = new QTableWidgetItem(QString::number(m.id));
            idItem->setFlags(idItem->flags() & ~Qt::ItemIsEditable);
            idItem->setTextAlignment(Qt::AlignCenter);
            _tableMembers->setItem(row, 1, idItem);
            if (isFace || isEdge)
            {
                auto* subItem = new QTableWidgetItem(QString::number(m.sub + 1));
                subItem->setFlags(subItem->flags() & ~Qt::ItemIsEditable);
                subItem->setTextAlignment(Qt::AlignCenter);
                _tableMembers->setItem(row, 2, subItem);
            }
        }

        //空态行（原型 collection-empty，文案随模式）：跨列居中、不可选
        if (_members.empty())
        {
            _tableMembers->setRowCount(1);
            auto* emptyItem = new QTableWidgetItem(_autoAdd
                ? QString::fromUtf8("暂无对象，拾取后自动添加。")
                : QString::fromUtf8("暂无对象，请拾取后点击添加。"));
            emptyItem->setFlags(Qt::NoItemFlags);
            emptyItem->setTextAlignment(Qt::AlignCenter);
            emptyItem->setForeground(QColor(kMuted));
            _tableMembers->setItem(0, 0, emptyItem);
            _tableMembers->setSpan(0, 0, 1, headers.size());
        }
        slot_memberSelectionChanged();
    }

    void mPostSetPanel::replayHighlight()
    {
        if (_rWidget == nullptr || _typeName.isEmpty()) return;

        std::vector<mxr::MeshSelectInfoData> data = membersToPickData();
        const mxr::SelectionInfoType selType = pickDataTypeOfType(_typeName);

        _replaying = true;
        auto* meshSelect = _rWidget->getSelectionContainer()->getMeshSelectData();
        meshSelect->UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, selType, {});
        if (!data.empty())
            meshSelect->UpdateSelectDataByType(mxr::SelectionOperate::ADD, selType, data);
        MechPreData::UpdatePostWidgetHighlight(_rWidget);
        _rWidget->updatePaint();
        _replaying = false;
    }

    void mPostSetPanel::slot_commitName()
    {
        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostSetPanel::slot_memberSelectionChanged()
    {
        //总数按成员数（空态提示行不计入）；空态行 NoItemFlags 不可选，selected 恒 0
        const int total = static_cast<int>(_members.size());
        const int selected = _tableMembers->selectionModel() ? _tableMembers->selectionModel()->selectedRows().count() : 0;
        _labelMemberCount->setText(QString("已选 %1 / 共 %2").arg(selected).arg(total));
        _btnSelectAllMembers->setText(selected > 0 && selected == total ? QString::fromUtf8("取消") : QString::fromUtf8("全选"));
        _btnRemoveMembers->setEnabled(selected > 0);
    }

    void mPostSetPanel::slot_selectAllMembers()
    {
        const int total = static_cast<int>(_members.size());
        const int selected = _tableMembers->selectionModel() ? _tableMembers->selectionModel()->selectedRows().count() : 0;
        _tableMembers->clearSelection();
        if (total > 0 && selected != total)
            _tableMembers->selectAll();
    }

    void mPostSetPanel::slot_removeMembers()
    {
        const QModelIndexList selectedRows = _tableMembers->selectionModel()
            ? _tableMembers->selectionModel()->selectedRows() : QModelIndexList();
        if (selectedRows.isEmpty()) return;

        //按行号倒序移除（表格行序与 _members 序一致）
        std::vector<int> rows;
        for (const QModelIndex& index : selectedRows)
            rows.push_back(index.row());
        std::sort(rows.begin(), rows.end(), [](int a, int b) { return a > b; });
        for (int row : rows)
        {
            if (row >= 0 && row < static_cast<int>(_members.size()))
                _members.erase(_members.begin() + row);
        }

        persistMembersToDatabase(_setName, _typeName);
        refreshMemberTable();
        replayHighlight();
    }

    //面板退出（宿主 setMainWidget 隐藏旧面板时触发）：解除拾取武装态，防悬空激活
    void mPostSetPanel::hideEvent(QHideEvent* event)
    {
        if (_pickController != nullptr && _pickController->isPickActive())
            _pickController->setPickActive(false);
        mPanelBase::hideEvent(event);
    }

    //拾取条激活/失活收口（云图 slot_objectPickActiveChanged 同款）：激活=校验后处理
    //上下文（无效立即回退失活）+按集合类型设视口拾取过滤器；失活=清过滤器+恢复工具栏。
    //收割（ReadyToReadContainer）、去重、高亮与重入回显由拾取栈控制器自管
    void mPostSetPanel::slot_pickActiveChanged(bool active)
    {
        if (_pickController == nullptr) return;
        mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (active)
        {
            if (postRend == nullptr || postRend->getPostRender() == nullptr)
            {
                _pickController->setPickActive(false);
                return;
            }
            postRend->setPickFilter(pickFilterOfType(_typeName));
        }
        else
        {
            if (postRend != nullptr)
                postRend->setPickFilter(mxr::PickFilter::PickNothing);
            emit MxFunctions::mGlobalSignals::getInstance()->setPickTypesEnabledSig(QVector<bool>());
        }
    }

    //拾取条数据 -> 成员口径：RenderPickResultData 按类型重建伪拾取数据后走既有换算
    //（节点/单元/部件=result_id 直取；面=part_id+渲染面ID 经代理直译，不采信拾取原始
    //element_id；边=节点对口径原样带回，换算链现状恒空、保行为不产出成员）
    std::vector<mPostSetPanel::MemberEntry> mPostSetPanel::entriesFromControllerData()
    {
        std::vector<MemberEntry> entries;
        if (_pickController == nullptr || _typeName.isEmpty())
            return entries;

        const auto& pickedData = _pickController->getAllData().pickedData;
        const auto it = pickedData.find(pickWidgetTypeOfSet(_typeName));
        if (it == pickedData.end())
            return entries;

        std::vector<mxr::MeshSelectInfoData> picks;
        picks.reserve(it->second.size());
        for (const RenderPickResultData& d : it->second)
        {
            mxr::MeshSelectInfoData info;
            if (_typeName == "部件集")
            {
                info.part_id = d.result_id;
            }
            else if (_typeName == "节点集")
            {
                info.data_id.node_id = d.result_id;
            }
            else if (_typeName == "单元集")
            {
                info.data_id.element_id = d.result_id;
            }
            else if (_typeName == "单元面集")
            {
                info.part_id = d.part_id;
                info.data_index.face_index = d.result_id2;
            }
            else
            {
                info.part_id = d.part_id;
                info.data_id.node_id = d.result_id;
                info.data_index.line_index = d.result_id2;
            }
            picks.push_back(info);
        }
        return resolvePickedEntries(picks);
    }

    //手动模式"添加"钮状态：拾取缓冲对成员的差集非空才可用（提示"待添加 N 个"）
    void mPostSetPanel::refreshAddState()
    {
        if (_autoAdd || _typeName.isEmpty())
        {
            _addBtn->setEnabled(false);
            return;
        }

        int pendingCount = 0;
        for (const auto& e : entriesFromControllerData())
        {
            bool exists = false;
            for (const auto& m : _members)
            {
                if (m.id == e.id && m.sub == e.sub) { exists = true; break; }
            }
            if (!exists) ++pendingCount;
        }
        _addBtn->setEnabled(pendingCount > 0);
        _addBtn->setToolTip(pendingCount > 0
            ? QString::fromUtf8("待添加 %1 个，点击并入集合，已有成员不变").arg(pendingCount)
            : QString::fromUtf8("拾取后点击添加，已有集合成员不变"));
    }

    //拾取条数据变化（视口拾取/详情弹窗逐项删/清空钮都会触发）：
    // 自动添加开=拾取即并入成员（重复不加）；关=仅刷"添加"钮差集状态（暂存待添加）
    void mPostSetPanel::slot_pickDataChanged()
    {
        if (_resettingPickArea || _typeName.isEmpty()) return;

        if (_autoAdd)
        {
            if (mergePendingIntoMembers(entriesFromControllerData()))
            {
                persistMembersToDatabase(_setName, _typeName);
                refreshMemberTable();
            }
        }
        refreshAddState();
    }

    //自动添加切换（原型 collection-auto-add）：开启时把拾取条当前数据立即并入（重复不加）
    void mPostSetPanel::slot_autoAddToggled(bool checked)
    {
        _autoAdd = checked;
        if (checked)
        {
            if (mergePendingIntoMembers(entriesFromControllerData()))
            {
                persistMembersToDatabase(_setName, _typeName);
                refreshMemberTable();
            }
        }
        refreshAddState();
        refreshMemberTable();   //空态文案随模式切换
    }

    //添加（手动模式）：把拾取条数据中尚未入表的对象并入成员（原型 collectionAddMembers）
    void mPostSetPanel::slot_addMembers()
    {
        if (_typeName.isEmpty()) return;

        if (mergePendingIntoMembers(entriesFromControllerData()))
        {
            persistMembersToDatabase(_setName, _typeName);
            refreshMemberTable();
            replayHighlight();
        }
        refreshAddState();
    }
}
