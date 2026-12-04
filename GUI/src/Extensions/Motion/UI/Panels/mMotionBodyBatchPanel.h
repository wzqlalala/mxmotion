#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "mBasicEnum.h"
#include "mCalcLineEdit.h"

#include <vector>
#include <QString>
#include <QStringList>

//QT
#include <QWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QToolButton>
#include <QPushButton>
#include <QTimer>
#include <QMdiSubWindow>

#include "mPanelBase.h"

namespace ModelData
{
    class mModelData;
}

namespace MechMainWindow
{
    /**
     * @brief CAD 极简批量建体与属性继承配置项
     */
    struct MX_EXT_MOTION_EXPORT BodyBatchInheritOptions
    {
        enum class GroupMode : int
        {
            PerPart = 0,       ///< 按零件 1:1 独立建刚体（继承子装配体分组标签）
            PerSubAssembly = 1 ///< 按子装配体层级合并建刚体
        };

        GroupMode groupMode = GroupMode::PerPart;
        bool inheritCadMaterial = true;     ///< 自动继承已绑定材料/截面属性或名称材质的真实密度
        bool inheritAssemblyTag = true;     ///< 自动继承 CAD 装配树子装配体层级分组标签
        bool skipEmptyAssemblyShell = true; ///< 自动过滤无实体几何的空装配根节点壳部件
        bool autoFixBaseFrame = false;      ///< 自动识别底座/机架/地面/跑道零件并设为固定体
        double fallbackDensityKgMm3 = 7.85e-6; ///< 未绑定材料时的兜底密度 (kg/mm³，默认结构钢)
    };

    /**
     * @brief 单个部件解析得到的 CAD 属性继承摘要
     */
    struct MX_EXT_MOTION_EXPORT CadPartInheritedInfo
    {
        int partId = -1;
        QString rawPartName;
        QString cleanPartName;
        QString subAssemblyName;
        QString assemblyPath;
        int matchedMaterialId = -1;
        QString materialName;
        double densityKgMm3 = 7.85e-6;
        bool hasValidGeometry = true;
    };

    //批量定义运动体面板：部件列表 + CAD 属性/装配层级/材料密度自动继承 + 确定/取消
    class MX_EXT_MOTION_EXPORT mMotionBodyBatchPanel : public mPanelBase
    {
        Q_OBJECT

    public:
        mMotionBodyBatchPanel(QWidget* parent = Q_NULLPTR);
        ~mMotionBodyBatchPanel();

        void newBatchPanel();
        void uneditBatchPanel();

        /**
         * @brief 兼容既有入口：对传入部件 1:1 批量建刚体，并自动继承 CAD 零件名、装配树分组标签与材料密度
         */
        static int batchCreateMotionBodies(const std::vector<int>& partIds, QStringList* skippedNames = nullptr);

        /**
         * @brief 增强版批量建体（支持按零件独立建体 / 按子装配体合并建体、材料密度继承与机架自动固定）
         */
        static int batchCreateMotionBodiesEx(ModelData::mModelData* model,
                                             const std::vector<int>& partIds,
                                             const BodyBatchInheritOptions& options,
                                             QStringList* skippedNames = nullptr,
                                             std::vector<int>* outCreatedBodyIds = nullptr);

        /**
         * @brief 解析模型中某个 CAD 部件的名称、所属子装配体路径及材料密度
         */
        static CadPartInheritedInfo inspectPartCadAttributes(ModelData::mModelData* model,
                                                             int partId,
                                                             double fallbackDensityKgMm3 = 7.85e-6);

        /**
         * @brief 获取模型内全部具备有效几何实体的候选部件 ID（自动剔除空装配父节点壳）
         */
        static std::vector<int> collectAllValidCadPartIds(ModelData::mModelData* model);

    private:
        void slot_allPartBtn();
        void slot_addPartBtn();
        void slot_reducePartBtn();
        void slot_clearPartBtn();
        void slot_ok();
        void slot_cancel();

        void slot_finishedPick();
        void activatePartPick();
        void clearPartSelection();
        void syncPickSetToList();
        void refreshBatchSurfaceHighlight();
        void scheduleBatchSurfaceHighlightSync();
        void clearBatchSurfaceHighlight();
        std::vector<int> listPartIds() const;
        BodyBatchInheritOptions currentOptionsFromUi() const;
        void updateInheritSummaryLabel();

        void connectSig();
        void disconnectSig();

    private slots:
        void slot_subWindowActivated(int viewportID);

    protected:
        bool eventFilter(QObject* obj, QEvent* ev) override;

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 部件列表
        QListWidget* m_listPart = nullptr;
        QToolButton* m_btnAllPart = nullptr;
        QToolButton* m_btnAddPart = nullptr;
        QToolButton* m_btnReducePart = nullptr;
        QToolButton* m_btnClearPart = nullptr;
        QLabel* m_lblInheritSummary = nullptr;

        // CAD 属性与材料继承设置
        QComboBox* m_cmbGroupMode = nullptr;
        QCheckBox* m_chkInheritMaterial = nullptr;
        QCheckBox* m_chkAutoFixBase = nullptr;
        QComboBox* m_cmbFallbackMaterial = nullptr;
        MxFunctions::mCalcLineEdit* m_spbFallbackDensity = nullptr;

        // 确定/取消
        QPushButton* m_btnOk = nullptr;
        QPushButton* m_btnCancel = nullptr;

        QMetaObject::Connection conn_geo;
        QTimer* m_surfaceSyncTimer = nullptr;
        std::vector<int> m_lastPickPartData;
    };
}
