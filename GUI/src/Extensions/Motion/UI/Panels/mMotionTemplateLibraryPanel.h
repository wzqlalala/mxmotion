#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "mCalcLineEdit.h"
#include "mPanelBase.h"

#include <QComboBox>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <array>

namespace MechMainWindow
{
    /**
     * @brief 模块化参数化快速建模与标准机构/精密齿轮传动模型库复用面板（适配 <= 250 px 窄侧栏）
     */
    class MX_EXT_MOTION_EXPORT mMotionTemplateLibraryPanel final : public mPanelBase
    {
        Q_OBJECT
    public:
        enum class BuiltinTemplateKind : int
        {
            PlanarFourBar = 0,         ///< 平面四连杆机构
            SliderCrank = 1,           ///< 曲柄滑块机构
            PrecisionGearRackDrive = 2,///< 微特电机两级精密齿轮齿条传动
            PlanetaryGearReducer = 3   ///< 精密行星齿轮减速器
        };

        explicit mMotionTemplateLibraryPanel(QWidget* parent = nullptr);
        ~mMotionTemplateLibraryPanel() override;

        void openTemplatePanel(int preferredTemplateIndex = 0);
        void uneditTemplatePanel();

        // 根据参数生成标准多体模型 JSON（通过 NativeMotionDocument 强校验）并加载到当前活动模型
        static QJsonObject buildParametricTemplateJson(
            BuiltinTemplateKind kind,
            const std::array<double, 5>& params,
            QString* outSummary = nullptr,
            QString* outError = nullptr);

        bool instantiateBuiltinTemplate(
            BuiltinTemplateKind kind,
            const std::array<double, 5>& overrideParams = {{0.0, 0.0, 0.0, 0.0, 0.0}},
            bool useUiParams = true,
            QString* outError = nullptr);

        // 模型库保存与检索复用（默认目录 WorkingDir/ModelLibrary）
        static QString defaultModelLibraryDirectory();
        bool saveCurrentModelToLibrary(
            const QString& entryName,
            QString* outSavedFilePath = nullptr,
            QString* outError = nullptr);
        bool loadModelFromLibraryFile(
            const QString& jsonFilePath,
            QString* outError = nullptr);
        void refreshLibraryList();

    private:
        void setupUI();
        void refreshParameterFieldsForKind(BuiltinTemplateKind kind);
        std::array<double, 5> currentUiParams() const;

        QVBoxLayout* m_mainLayout = nullptr;
        QComboBox* m_comboTemplateKind = nullptr;
        std::array<PanelLabel*, 5> m_paramLabels{{nullptr, nullptr, nullptr, nullptr, nullptr}};
        std::array<MxFunctions::mCalcLineEdit*, 5> m_paramEdits{{nullptr, nullptr, nullptr, nullptr, nullptr}};
        QPushButton* m_btnInstantiate = nullptr;
        QLabel* m_lblTemplateHint = nullptr;

        QLineEdit* m_editLibrarySaveName = nullptr;
        QPushButton* m_btnSaveToLibrary = nullptr;
        QPushButton* m_btnRefreshLibrary = nullptr;
        QListWidget* m_listLibraryEntries = nullptr;
        QPushButton* m_btnLoadSelectedEntry = nullptr;
        QPushButton* m_btnImportExternalEntry = nullptr;
    };
} // namespace MechMainWindow
