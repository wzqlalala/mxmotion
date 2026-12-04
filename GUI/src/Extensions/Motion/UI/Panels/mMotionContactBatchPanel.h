#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionContactBatchBuilder.h"
#include "mCalcLineEdit.h"
#include "mPanelBase.h"

#include <QColor>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTableWidget;
class QVBoxLayout;

namespace MechMainWindow
{
    /**
     * @brief 一键批量多体接触搜寻与创建面板（窄停靠栏 <= 250 px 自适应）
     */
    class MX_EXT_MOTION_EXPORT mMotionContactBatchPanel : public mPanelBase
    {
        Q_OBJECT

    public:
        explicit mMotionContactBatchPanel(QWidget* parent = nullptr);
        ~mMotionContactBatchPanel() override;

        void openBatchContactPanel();
        void closeBatchContactPanel();

        // 供快速向导与无头自检直接驱动的公开方法
        int runAutoSearch(double overrideGapThresholdMm = -1.0);
        int applyCheckedContacts(std::vector<int>* outCreatedIds = nullptr);
        void selectPreset(MxMotionExt::ContactMaterialPresetId preset);
        void setSkipJointConnectedPairs(bool skip);
        int candidateCount() const { return static_cast<int>(m_candidates.size()); }
        int checkedCandidateCount() const;

    signals:
        void batchContactsCreated(int createdCount);

    private:
        void refreshScopeBodyList();
        void rebuildCandidateTable();
        void updateSummaryLabel();
        void applyPresetToEditors(MxMotionExt::ContactMaterialPresetId preset);
        MxMotionExt::ContactBatchParams collectParamsFromUi() const;
        void highlightCandidatePair(int row);
        void clearPairHighlights();

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 1. 近邻搜寻设置
        QComboBox* m_cmbScope = nullptr;
        QListWidget* m_listScopeBodies = nullptr;
        MxFunctions::mCalcLineEdit* m_spbGapThreshold = nullptr;
        QCheckBox* m_chkSkipJointed = nullptr;
        QPushButton* m_btnSearch = nullptr;

        // 2. 候选接触对列表
        QLabel* m_lblSummary = nullptr;
        QTableWidget* m_tablePairs = nullptr;
        QPushButton* m_btnSelectAll = nullptr;
        QPushButton* m_btnInvertSelect = nullptr;
        QPushButton* m_btnClearSelect = nullptr;

        // 3. 材料接触预设与物理参数
        QComboBox* m_cmbPreset = nullptr;
        MxFunctions::mCalcLineEdit* m_spbStiffness = nullptr;
        MxFunctions::mCalcLineEdit* m_spbDamping = nullptr;
        MxFunctions::mCalcLineEdit* m_spbRestitution = nullptr;
        MxFunctions::mCalcLineEdit* m_spbExponent = nullptr;
        MxFunctions::mCalcLineEdit* m_spbPenetration = nullptr;
        QCheckBox* m_chkFriction = nullptr;
        MxFunctions::mCalcLineEdit* m_spbStaticMu = nullptr;
        MxFunctions::mCalcLineEdit* m_spbDynamicMu = nullptr;

        // 4. 底部操作按钮
        QPushButton* m_btnCreate = nullptr;
        QPushButton* m_btnClose = nullptr;

        std::vector<MxMotionExt::ContactBatchCandidatePair> m_candidates;
        bool m_updatingUi = false;
    };
} // namespace MechMainWindow
