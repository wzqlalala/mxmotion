#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionOneDimModelBridge.h"
#include "mMotionElectroImport.h"
#include "mPanelBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QWidget>

namespace MotionParameterUi { class Picker; }

namespace MechMainWindow
{
    class MX_EXT_MOTION_EXPORT mMotionElectroImportPanel : public mPanelBase
    {
        Q_OBJECT
    public:
        explicit mMotionElectroImportPanel(QWidget* parent = nullptr);
        ~mMotionElectroImportPanel() override;

        void newElectroImportPanel();
        void editElectroImportPanel(int id = 0);
        void uneditElectroImportPanel();

        // 数据对象即将被删除前置空编辑指针，防止悬垂访问
        void onMotionElectroImportDataAboutToBeDestroyed(int id = -1);

        // 编程式与自动化测试接口：在三维面板内直接加载解析一维模型、修改参数并同步到三维机电模型
        bool loadModelFileAndParse(const QString& filePath, QString* outError = nullptr);
        bool setParameterOverrideValue(const QString& paramName, const QString& newValue, QString* outError = nullptr);
        int extractNativeMechatronicParameters();
        int writeBackOverridesToThreeDimModel(QStringList* outLogs = nullptr);
        const MxMotionExt::OneDimModelPackage& currentPackage() const { return m_package; }

    private:
        void connectSig();
        void disconnectSig();
        void setupParamTable(QTableWidget* table);
        void setupPortTable(QTableWidget* table);
        void refreshHeaderFileVisibility();
        void refreshSummaryLabel();
        MotionParameterUi::Picker* m_targetPicker=nullptr;
        void refreshTarget(int row);
        bool setParameterAt(int index,const QString& value,QString* error);
        void rebuildParamTable();
        void rebuildPortTables();
        void persistPackageToRecord();

    private slots:
        void slot_browseModelFile();
        void slot_browseHeaderFile();
        void slot_coSimTypeChanged(int index);
        void slot_parseCurrentModelFile();
        void slot_extractNativeParameters();
        void slot_autoBindParameters();
        void slot_paramCellChanged(int row, int column);
        void slot_paramCellDoubleClicked(int row, int column);
        void slot_resetSelectedParams();
        void slot_resetAllParams();
        void slot_addCustomParam();
        void slot_writeBackToThreeDim();
        void slot_exportParameters();
        void slot_openWideInspectorDialog();
        void slot_inputPortCellChanged(int row, int column);
        void slot_outputPortCellChanged(int row, int column);
        void slot_addPortRow();
        void slot_removePortRow();

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 1. 基础信息与模型源
        QComboBox* m_cmbCoSimType = nullptr;
        QLineEdit* m_edtPlatform = nullptr;
        QLineEdit* m_edtModelFile = nullptr;
        QToolButton* m_btnBrowseModel = nullptr;
        QPushButton* m_btnParseModel = nullptr;
        QWidget* m_rowHeaderWrap = nullptr;
        QLineEdit* m_edtHeaderFile = nullptr;
        QToolButton* m_btnBrowseHeader = nullptr;
        QPushButton* m_btnExtractNative = nullptr;
        QPushButton* m_btnAutoBind = nullptr;
        QCheckBox* m_chkAutoSync = nullptr;
        QLabel* m_lblSummary = nullptr;

        // 2. 一维模型参数审查与直编
        QLineEdit* m_edtParamSearch = nullptr;
        QComboBox* m_cmbCategoryFilter = nullptr;
        QCheckBox* m_chkModifiedOnly = nullptr;
        QTableWidget* m_tableParams = nullptr;
        QPushButton* m_btnResetSelected = nullptr;
        QPushButton* m_btnResetAll = nullptr;
        QPushButton* m_btnAddParam = nullptr;
        QPushButton* m_btnWriteBack3D = nullptr;
        QPushButton* m_btnExportParams = nullptr;
        QPushButton* m_btnPopoutInspector = nullptr;

        // 3. 输入/输出端口配置
        QTabWidget* m_tabPorts = nullptr;
        QTableWidget* m_tableInputPorts = nullptr;
        QTableWidget* m_tableOutputPorts = nullptr;
        QPushButton* m_btnAddPort = nullptr;
        QPushButton* m_btnRemovePort = nullptr;

        // 当前编辑的数据与一维模型包缓存
        int m_currentId = -1;
        MechMotionData::mMotionElectroImport* m_data = nullptr;
        MxMotionExt::OneDimModelPackage m_package;
        QVector<int> m_visibleParamIndices;
        bool m_updatingTables = false;
    };
}
