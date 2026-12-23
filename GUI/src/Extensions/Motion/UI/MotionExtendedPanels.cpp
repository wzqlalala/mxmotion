#pragma execution_character_set("utf-8")

#include "MotionExtendedPanels.h"
#include "NativeMnfSelection.h"
#include "MotionOutputSchedule.h"
#include "MotionImportDialog.h"
#include "MotionMeasurementPanels.h"
#include "MotionCurveTable.h"
#include <QToolTip>
#include "MotionFeaMeshExchange.h"
#include "MotionJsonBridge.h"
#include "MotionModeInspectorDialog.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "BaseMotionPrepare.h"
#include "NativeMnfPreview.h"
#include "NativeMotionCables.h"
#include "NativeFlexContact.h"
#include "NativeMotionLoadExport.h"
#include "MotionLoadPage.h"
#include "MotionStructuralPages.h"
#include "NativeMotionTypedPanels.h"
#include "NativePhysicalInput.h"
#include "mMotionFlexBridge.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionPickerActivate.h"
#include "mMotionRefMap.h"

#include "PickCommonFunction.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mBasicEnum.h"
#include "mCalcLineEdit.h"
#include "mDirectionSelectorWidget.h"
#include "mFoldSection.h"
#include "mGetSetTypeTemplate.h"
#include "mPanelHostProvider.h"
#include "mPointPickerWidget.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include "MotionCableScene.h"
#include "MotionCableEditors.h"
#include "MotionViewportPixels.h"
#include "MotionExtentFit.h"
#include "NativeCableSectionUse.h"
#include "NativeCableInspection.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "mModelData.h"
#include "NativeCableBend.h"
#include "NativeCableDefaults.h"

#include "mMotionJointBase.h"
#include "mMotionJointManager.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mMotionSpringBase.h"
#include "mMotionSpringManager.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

using MechMainWindow::FoldSection;

namespace MxMotionExt
{
    namespace
    {
        bool evalCalcLineEdit(QLineEdit* edit, double& outVal, bool requirePositive = false)
        {
            return evalMotionCalcEdit(edit, outVal, requirePositive);
        }

        QString ensureUniqueExtendedName(const MotionOcc::NativeMotionDocument& doc,
                                         const QString& collection,
                                         const QString& preferredName,
                                         int excludeId = -1)
        {
            QSet<QString> used;
            for (const auto& v : doc.collection(collection))
            {
                const QJsonObject o = v.toObject();
                if (o.value("id").toInt(-1) == excludeId)
                    continue;
                const QString n = o.value("name").toString().trimmed();
                if (!n.isEmpty())
                    used.insert(n);
            }
            const QString base = preferredName.trimmed().isEmpty()
                ? (extendedCollectionLabel(collection) + QStringLiteral("-1"))
                : preferredName.trimmed();
            if (!used.contains(base))
                return base;
            for (int idx = 2; idx < 10000; ++idx)
            {
                const QString cand = QStringLiteral("%1_%2").arg(base).arg(idx);
                if (!used.contains(cand))
                    return cand;
            }
            return base + QStringLiteral("_new");
        }

        bool hasDuplicateExtendedName(const MotionOcc::NativeMotionDocument& doc,
                                      const QString& collection,
                                      const QString& candidateName,
                                      int excludeId)
        {
            const QString target = candidateName.trimmed();
            if (target.isEmpty())
                return false;
            for (const auto& v : doc.collection(collection))
            {
                const QJsonObject o = v.toObject();
                if (o.value("id").toInt(-1) == excludeId)
                    continue;
                if (o.value("name").toString().trimmed() == target)
                    return true;
            }
            return false;
        }

        ModelData::mModelData* currentBaseModel(int* outModelId = nullptr)
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
            if (outModelId)
                *outModelId = md ? md->getModelDataID() : 0;
            return md;
        }

        MotionModelRecord* currentRecordNoSync(ModelData::mModelData** outModel = nullptr)
        {
            int modelId = 0;
            ModelData::mModelData* md = currentBaseModel(&modelId);
            if (outModel)
                *outModel = md;
            if (!md)
                return nullptr;
            return &MotionModelStore::instance().ensure(modelId);
        }

        MotionModelRecord* currentSyncedRecord(ModelData::mModelData** outModel = nullptr)
        {
            int modelId = 0;
            ModelData::mModelData* md = currentBaseModel(&modelId);
            if (outModel)
                *outModel = md;
            if (!md)
                return nullptr;
            auto& rec = MotionModelStore::instance().ensure(modelId);
            syncRecordToDocument(md, rec);
            return &rec;
        }

        QJsonObject makeVecJson(double x = 0.0, double y = 0.0, double z = 0.0)
        {
            return QJsonObject{{"x", x}, {"y", y}, {"z", z}};
        }

        QJsonObject makeQuatJson()
        {
            return QJsonObject{{"w", 1.0}, {"x", 0.0}, {"y", 0.0}, {"z", 0.0}};
        }

        QVector3D readVec3Json(const QJsonValue& v, const QVector3D& fallback = QVector3D(0, 0, 0))
        {
            if (v.isArray())
            {
                const auto a = v.toArray();
                if (a.size() >= 3)
                    return QVector3D(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
            }
            if (v.isObject())
            {
                const auto o = v.toObject();
                return QVector3D(float(o.value("x").toDouble(fallback.x())),
                                 float(o.value("y").toDouble(fallback.y())),
                                 float(o.value("z").toDouble(fallback.z())));
            }
            return fallback;
        }

        int firstEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection, int fallback = -1)
        {
            const auto arr = doc.collection(collection);
            if (arr.isEmpty())
                return fallback;
            return arr.first().toObject().value("id").toInt(fallback);
        }

        QStringList enumChoicesForKey(const QString& key)
        {
            static const QMap<QString, QStringList> values{
                {"bodyDriveMode", {"LinearPosition", "LinearSpeed", "RotationAngle", "RotationSpeed", "Pose"}},
                {"mountMode", {"Points", "Joint"}},
                {"extensionDirection", {"AlongAxis","AgainstAxis"}},
                {"supplyMode", {"DirectionalValve", "FlowCommand", "ClosedPort", "ExternalCircuit"}},
                {"nodeType", {"Tank", "PressureSource", "Chamber"}},
                {"componentType", {"Pump", "FlowSource", "DirectionalValve", "ServoValve", "ReliefValve",
                                   "PressureReducingValve", "SequenceValve", "CheckValve", "ThrottleValve",
                                   "Pipe", "Filter", "Accumulator", "PortConnection"}},
                {"centerMode", {"ClosedCenter", "TandemUnload", "FloatAB"}},
                {"actuatorType", {"Cylinder", "Motor"}},
                {"actuatorPort", {"A", "B"}},
                {"preloadMode", {"FreeLength", "PreloadForce"}},
                {"formulation", {"CorotationalBeam", "ANCFCable"}},
                {"routeMode", {"Straight", "Arch", "Waypoints"}},
                {"sectionMode", {"Circular", "Rectangular", "DirectRigidity"}},
                {"stressFreeState", {"Assembled", "Straight"}},
                {"endConditionI", {"Clamped", "Pinned"}},
                {"endConditionJ", {"Clamped", "Pinned", "Free"}},
                {"tensionMode", {"EqualTension", "CapstanFriction"}}
            };
            return values.value(key);
        }

        FoldSection* addExtensionSection(QWidget* container, const QString& title)
        {
            auto* fold = new FoldSection(title, container);
            if (auto* layout = qobject_cast<QVBoxLayout*>(container->layout()))
            {
                layout->addWidget(fold);
                fold->refreshLayout();
            }
            return fold;
        }

        MxFunctions::mCalcLineEdit* addExtNumber(FoldSection* fold,
                                                 const QString& collection,
                                                 int id,
                                                 const QString& key,
                                                 const QString& label,
                                                 double fallback,
                                                 bool positive = false,
                                                 const QString& unit = {},
                                                 const QString& group = {})
        {
            // 调用方 appendMotionEngineExtensions 入口已完成一次 syncRecordToDocument，
            // 此处初始化控件直接读取已同步文档，避免每增一个控件重复全量同步。
            MotionModelRecord* rec = currentRecordNoSync(nullptr);
            const auto row=rec?rec->extDoc.entity(collection,id):QJsonObject{};
            const double value=(group.isEmpty()?row:row[group].toObject()).value(key).toDouble(fallback);
            auto* edit = new MxFunctions::mCalcLineEdit(
                QString::number(value, 'g', 15),
                positive ? MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive
                         : MxFunctions::mCalcLineEdit::CalcMode::Standard,
                fold);
            edit->setObjectName(QStringLiteral("engine_") + key);
            edit->setMinimumWidth(56);
            if (!unit.isEmpty())
                setMotionQuantityUnit(edit,unit);
            fold->addRow(label, edit);
            QObject::connect(edit, &QLineEdit::editingFinished, fold, [=] {
                double numVal = 0.0;
                if (!evalCalcLineEdit(edit, numVal, positive))
                    return;
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                {
                    QJsonObject patch{{key,numVal}};
                    if (!group.isEmpty()) {
                        auto settings=liveRec->extDoc.entity(collection,id)[group].toObject();
                        if (settings.isEmpty()) return;
                        if (key=="ratePerS" && numVal<0) {
                            edit->setText(QString::number(settings[key].toDouble(),'g',15));
                            edit->selectAll();
                            QToolTip::showText(edit->mapToGlobal(QPoint(0,edit->height())),QStringLiteral("回归速率不能为负"),edit);
                            return;
                        }
                        settings.insert(key,numVal);
                        patch=QJsonObject{{group,settings}};
                    }
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, patch);
                    emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
                }
            });
            return edit;
        }

        QComboBox* addExtChoice(FoldSection* fold,
                                const QString& collection,
                                int id,
                                const QString& key,
                                const QString& title,
                                const std::initializer_list<std::pair<const char*, const char*>>& items,
                                const QString& fallback)
        {
            MotionModelRecord* rec = currentRecordNoSync(nullptr);
            const QString currentVal = (rec && id >= 0)
                                           ? rec->extDoc.entity(collection, id).value(key).toString(fallback)
                                           : fallback;
            auto* combo = new QComboBox(fold);
            combo->setObjectName(QStringLiteral("engine_") + key);
            for (const auto& item : items)
                combo->addItem(QString::fromUtf8(item.first), QLatin1String(item.second));
            combo->setCurrentIndex(std::max(0, combo->findData(currentVal)));
            combo->setMinimumWidth(qMin(50, qMax(combo->minimumWidth(), combo->minimumSizeHint().width())));
            fold->addRow(title, combo);
            QObject::connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), fold, [=] {
                if (id < 0 || (collection == "autoFlexBodies" && (key == "interfaceMode" || key == "modalAnalysisMode")))
                    return;
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                {
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{key, combo->currentData().toString()}});
                    emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
                }
            });
            return combo;
        }
    } // namespace

    void editAutoFlexInterfaceGroupsDialog(QWidget* parent, int flexId)
    {
        ModelData::mModelData* md = nullptr;
        auto* rec = currentSyncedRecord(&md);
        if (!rec)
            return;
        const auto flex = rec->extDoc.entity("autoFlexBodies", flexId);
        const int bodyId = flex.value("targetBodyId").toInt(-1);

        MechMainWindow::mFramelessDialog dialog(motionDialogParent(parent));
        dialog.setWindowTitle(QStringLiteral("独立接口的运动副分组"));
        dialog.resize(480, 360);
        auto* layout = new QVBoxLayout();
        const QString groupTip = QStringLiteral("为连接此柔性体的运动副指定接口组（正整数）。同组运动副共用同一刚性接口片；不同组之间通过共回转四面体网格真实传递弹性变形。留空或取消保持自动按作用点分组。");

        auto* autoChk = new QCheckBox(QStringLiteral("按各运动副作用点自动建立独立接口组"), &dialog);
        autoChk->setToolTip(groupTip);
        const auto existing = flex.value("interfaceJointGroups").toArray();
        autoChk->setChecked(existing.isEmpty());
        layout->addWidget(autoChk);

        auto* table = new QTableWidget(0, 2, &dialog);
        table->setToolTip(groupTip);
        table->setHorizontalHeaderLabels({QStringLiteral("关联运动副"), QStringLiteral("接口组编号")});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        layout->addWidget(table, 1);

        QMap<int, int> groups;
        for (int i = 0; i < existing.size(); ++i)
            for (const auto& v : existing[i].toArray())
                groups[v.toInt()] = i + 1;

        for (const auto& v : rec->extDoc.collection("joints"))
        {
            const auto j = v.toObject();
            if (j.value("actionBodyId").toInt(-1) != bodyId && j.value("baseBodyId").toInt(-1) != bodyId)
                continue;
            const int r = table->rowCount();
            const int jid = j.value("id").toInt();
            table->insertRow(r);
            auto* nameItem = new QTableWidgetItem(j.value("name").toString());
            nameItem->setData(Qt::UserRole, jid);
            nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, 0, nameItem);
            table->setItem(r, 1, new QTableWidgetItem(QString::number(groups.value(jid, r + 1))));
        }
        table->setEnabled(!autoChk->isChecked());
        QObject::connect(autoChk, &QCheckBox::toggled, table, [table](bool checked) { table->setEnabled(!checked); });

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        localizeDialogButtonBox(buttons);
        layout->addWidget(buttons);
        dialog.setExternalLayout(layout, true);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            QJsonArray result;
            if (!autoChk->isChecked())
            {
                QMap<int, QJsonArray> grouped;
                for (int r = 0; r < table->rowCount(); ++r)
                {
                    bool ok = false;
                    const int g = table->item(r, 1) ? table->item(r, 1)->text().toInt(&ok) : 0;
                    if (!ok || g <= 0)
                    {
                        MechMainWindow::mFramelessMessageBox::warning(&dialog, QStringLiteral("接口分组"), QStringLiteral("接口组编号需为正整数。"));
                        return;
                    }
                    grouped[g].append(table->item(r, 0)->data(Qt::UserRole).toInt());
                }
                if (grouped.size() < 2)
                {
                    MechMainWindow::mFramelessMessageBox::warning(&dialog, QStringLiteral("接口分组"), QStringLiteral("独立接口至少需要 2 个不同接口组，或勾选自动分组。"));
                    return;
                }
                for (const auto& ids : grouped)
                    result.append(ids);
            }
            ModelData::mModelData* liveMd = nullptr;
            if (auto* liveRec = currentSyncedRecord(&liveMd))
            {
                setRecordExtensionFields(liveMd, *liveRec, QStringLiteral("autoFlexBodies"), flexId,
                                         QJsonObject{{"interfaceJointGroups", result}});
                emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
            }
            dialog.accept();
        });
        dialog.exec();
    }

    namespace
    {
        void editSpringLookupTableDialog(QWidget* parent, int springId)
        {
            ModelData::mModelData* md = nullptr;
            auto* rec = currentSyncedRecord(&md);
            if (!rec)
                return;
            const auto row = rec->extDoc.entity("springs", springId);
            const bool torsion = row.value("springType").toString() == QLatin1String("Torsional");
            const auto xArr = row.value("tableX").toArray();
            const auto yArr = row.value("tableY").toArray();

            MechMainWindow::mFramelessDialog dialog(motionDialogParent(parent));
            dialog.setWindowTitle(QStringLiteral("编辑弹簧非线性刚度查表"));
            dialog.resize(500, 380);
            auto* layout = new QVBoxLayout();

            const int nRows = std::max(xArr.size(), yArr.size());
            const QString col0Title = torsion ? QStringLiteral("扭转变形角 x (°)") : QStringLiteral("伸缩变形量 x (mm)");
            const QString col1Title = torsion ? QStringLiteral("弹簧力矩 T (N·mm)") : QStringLiteral("弹簧力 F (N)");
            auto* table = new QTableWidget(nRows, 2, &dialog);
            table->setToolTip(QStringLiteral("配置至少 2 组严格递增的变形量 x = L - L₀ 与作用力 F 采样点（压缩推开 > 0、拉伸拉回 < 0）。支持从 Excel/CSV 粘贴多行；清空全部行恢复线性刚度。"));
            setCurveHeaders(table,torsion?"扭转角 / °":"伸缩量 / mm",torsion?"弹簧力矩 / N·mm":"弹簧力 / N");
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            table->setSelectionBehavior(QAbstractItemView::SelectRows);
            for (int r = 0; r < nRows; ++r)
            {
                table->setItem(r, 0, new QTableWidgetItem(r < xArr.size() ? QString::number(xArr[r].toDouble(), 'g', 15) : QStringLiteral("0")));
                table->setItem(r, 1, new QTableWidgetItem(r < yArr.size() ? QString::number(yArr[r].toDouble(), 'g', 15) : QStringLiteral("0")));
            }
            layout->addWidget(table, 1);

            if (auto* rowBtns = attachMotionTwoColumnTableTools(table, &dialog, {}, col0Title, col1Title, true))
                layout->addLayout(rowBtns);

            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            localizeDialogButtonBox(buttons);
            layout->addWidget(buttons);
            dialog.setExternalLayout(layout, true);
            QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
                QVector<double> tx, ty;
                if (table->rowCount() == 1)
                {
                    MechMainWindow::mFramelessMessageBox::warning(&dialog, QStringLiteral("非线性刚度查表"), QStringLiteral("查表至少需要 2 个采样点，或清空全部行恢复线性刚度。"));
                    return;
                }
                for (int r = 0; r < table->rowCount(); ++r)
                {
                    double vx = NAN, vy = NAN;
                    const bool okX = table->item(r, 0) && evalMotionCalcText(table->item(r, 0)->text(), vx);
                    const bool okY = table->item(r, 1) && evalMotionCalcText(table->item(r, 1)->text(), vy);
                    if (!okX || !okY || !std::isfinite(vx) || !std::isfinite(vy))
                    {
                        MechMainWindow::mFramelessMessageBox::warning(&dialog, QStringLiteral("非线性刚度查表"), QStringLiteral("第 %1 行包含无效数值。").arg(r + 1));
                        return;
                    }
                    if (r > 0 && vx <= tx.back())
                    {
                        MechMainWindow::mFramelessMessageBox::warning(&dialog, QStringLiteral("非线性刚度查表"), QStringLiteral("变形量列必须严格递增（第 %1 行）。").arg(r + 1));
                        return;
                    }
                    tx.append(vx);
                    ty.append(vy);
                }
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                {
                    if (auto* spring = liveRec->springs.getData(springId))
                    {
                        spring->setTable(tx, ty);
                        syncRecordToDocument(liveMd, *liveRec);
                        emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
                    }
                }
                dialog.accept();
            });
            dialog.exec();
        }

        std::array<QDoubleSpinBox*, 3> makeSpinVec3Row(QFormLayout* form,
                                                       QWidget* parent,
                                                       const QString& label,
                                                       const QString& prefix,
                                                       const QJsonObject& vecObj,
                                                       double fallbackVal = 0.0,
                                                       double minVal = -1e9)
        {
            auto* wrap = new QWidget(parent);
            auto* h = new QHBoxLayout(wrap);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(4);
            std::array<QDoubleSpinBox*, 3> out{};
            const char* keys[3] = {"x", "y", "z"};
            for (int i = 0; i < 3; ++i)
            {
                auto* sp = new QDoubleSpinBox(wrap);
                sp->setObjectName(prefix + QLatin1Char(static_cast<char>('X' + i)));
                sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
                sp->setDecimals(4);
                sp->setRange(minVal, 1e9);
                sp->setKeyboardTracking(false);
                sp->setValue(vecObj.value(QLatin1String(keys[i])).toDouble(fallbackVal));
                h->addWidget(sp);
                out[i] = sp;
            }
            form->addRow(new PanelLabel(label), wrap);
            return out;
        }
    } // namespace

    QString extendedCollectionLabel(const QString& collection)
    {
        static const QMap<QString, QString> names{
            {"bodies", QStringLiteral("运动体")},
            {"autoFlexBodies", QStringLiteral("自动柔性体")},
            {"importedMnfBodies", QStringLiteral("MNF柔性体")},
            {"joints", QStringLiteral("运动副")},
            {"couplings", QStringLiteral("耦合副")},
            {"drives", QStringLiteral("关节驱动")},
            {"bodyDrives", QStringLiteral("运动体驱动")},
            {"springs", QStringLiteral("弹簧")},
            {"tensionCables", QStringLiteral("只拉绳索")},
            {"flexibleCables", QStringLiteral("柔性线缆")},
            {"pulleyCables", QStringLiteral("滑轮拉索")},
            {"softStops", QStringLiteral("单边止挡")},
            {"vectorForces", QStringLiteral("矢量力")},
            {"contacts", QStringLiteral("接触力")},
            {"markers", QStringLiteral("标记点")},
            {"sensors", QStringLiteral("传感器")},
            {"controllers", QStringLiteral("控制器")},
            {"controlInputs", QStringLiteral("控制输入")},
            {"scenarios", QStringLiteral("求解方案")},
            {"hydraulicCylinders", QStringLiteral("液压缸")},
            {"hydraulicMotors", QStringLiteral("液压马达")},
            {"hydraulicNodes", QStringLiteral("液压节点")},
            {"hydraulicComponents", QStringLiteral("液压元件")},
            {"electricMotors", QStringLiteral("伺服电机")},
            {"powerSupplies", QStringLiteral("直流电源")},
            {"inverters", QStringLiteral("伺服逆变器")},
            {"ehaActuators", QStringLiteral("电液作动器EHA")},
            {"emaActuators", QStringLiteral("机电作动器EMA")}
        };
        return names.value(collection, collection);
    }

    QString extendedEnumLabel(const QString& token)
    {
        static const QMap<QString, QString> labels{
            {"LinearPosition", QStringLiteral("平移位移")},
            {"LinearSpeed", QStringLiteral("线速度")},
            {"RotationAngle", QStringLiteral("转角")},
            {"RotationSpeed", QStringLiteral("角速度")},
            {"Pose", QStringLiteral("六自由度位姿")},
            {"Points", QStringLiteral("两点连接")},
            {"AlongAxis",QStringLiteral("沿运动副正轴")},
            {"AgainstAxis",QStringLiteral("沿运动副负轴")},
            {"Joint", QStringLiteral("关联运动副")},
            {"DirectionalValve", QStringLiteral("比例换向阀")},
            {"FlowCommand", QStringLiteral("流量指令")},
            {"ClosedPort", QStringLiteral("封闭油口")},
            {"ExternalCircuit", QStringLiteral("外部液压回路节点")},
            {"Tank", QStringLiteral("油箱")},
            {"PressureSource", QStringLiteral("恒压/变压力源")},
            {"Chamber", QStringLiteral("液压容腔")},
            {"Pump", QStringLiteral("定量/变量液压泵")},
            {"FlowSource", QStringLiteral("流量源")},
            {"ServoValve", QStringLiteral("电液伺服阀")},
            {"ReliefValve", QStringLiteral("溢流阀")},
            {"PressureReducingValve", QStringLiteral("减压阀")},
            {"SequenceValve", QStringLiteral("顺序阀")},
            {"CheckValve", QStringLiteral("单向阀")},
            {"ThrottleValve", QStringLiteral("节流阀")},
            {"Pipe", QStringLiteral("液压管路")},
            {"Filter", QStringLiteral("过滤器")},
            {"Accumulator", QStringLiteral("蓄能器")},
            {"PortConnection", QStringLiteral("执行器油口连接")},
            {"ClosedCenter", QStringLiteral("O型封闭中位")},
            {"TandemUnload", QStringLiteral("M型卸荷中位")},
            {"FloatAB", QStringLiteral("Y型浮动中位")},
            {"Cylinder", QStringLiteral("液压缸")},
            {"Motor", QStringLiteral("液压马达")},
            {"A", QStringLiteral("A口")},
            {"B", QStringLiteral("B口")},
            {"SpeedClosedLoop", QStringLiteral("速度闭环")},
            {"PositionClosedLoop", QStringLiteral("位置闭环")},
            {"CurrentClosedLoop", QStringLiteral("电流闭环")},
            {"DutyCommand", QStringLiteral("占空比调制")},
            {"VoltageCommand", QStringLiteral("端电压指令")},
            {"SpeedCommand", QStringLiteral("转速指令")},
            {"PositionServo", QStringLiteral("位置伺服")},
            {"VelocityServo", QStringLiteral("速度伺服")},
            {"ExternalInverter", QStringLiteral("外部伺服逆变器")},
            {"FreeLength", QStringLiteral("按自由长度")},
            {"PreloadForce", QStringLiteral("按初始预张力")},
            {"CorotationalBeam", QStringLiteral("共旋抗弯扭梁")},
            {"ANCFCable", QStringLiteral("绝对节点坐标索")},
            {"Straight", QStringLiteral("直索构型")},
            {"Arch", QStringLiteral("跨铰拱形路径")},
            {"Waypoints", QStringLiteral("多途经点路径")},
            {"Assembled", QStringLiteral("装配零弯矩")},
            {"Circular", QStringLiteral("圆/圆环截面")},
            {"Rectangular", QStringLiteral("矩形扁平排线")},
            {"DirectRigidity", QStringLiteral("直接输入等效刚度")},
            {"Clamped", QStringLiteral("固支夹持")},
            {"Pinned", QStringLiteral("球铰连接")},
            {"Free", QStringLiteral("自由悬臂端")},
            {"EqualTension", QStringLiteral("等张力无摩擦")},
            {"CapstanFriction", QStringLiteral("欧拉绕绳摩擦")}
        };
        return labels.value(token, token);
    }

    bool isMultiphysicsCircuitCollection(const QString& col)
    {
        return col == QLatin1String("hydraulicCylinders")
            || col == QLatin1String("hydraulicMotors")
            || col == QLatin1String("hydraulicNodes")
            || col == QLatin1String("hydraulicComponents")
            || col == QLatin1String("electricMotors")
            || col == QLatin1String("powerSupplies")
            || col == QLatin1String("inverters")
            || col == QLatin1String("ehaActuators")
            || col == QLatin1String("emaActuators");
    }

    QString multiphysicsConnectionSummary(const MotionOcc::NativeMotionDocument& doc,
                                          const QString& col,
                                          const QJsonObject& row)
    {
        const auto entityName = [&](const QString& targetCol, int targetId, const QString& emptyText) -> QString {
            if (targetId < 0)
                return emptyText;
            const auto obj = doc.entity(targetCol, targetId);
            if (obj.isEmpty())
                return QStringLiteral("缺失引用");
            return obj.value("name").toString(QStringLiteral("未命名"));
        };
        const auto nodeName = [&](int nid) {
            return entityName(QStringLiteral("hydraulicNodes"), nid, QStringLiteral("未接节点"));
        };
        const auto actuatorPortBoundSummary = [&](const QString& actType, int actId, const QString& portLetter, int directNid) {
            QStringList connected;
            if (directNid >= 0)
                connected.append(nodeName(directNid));
            for (const auto& v : doc.collection("hydraulicComponents"))
            {
                const auto pc = v.toObject();
                if (!pc.value("enabled").toBool(true) || pc.value("componentType").toString() != QLatin1String("PortConnection"))
                    continue;
                if (pc.value("actuatorType").toString("Cylinder") == actType
                    && pc.value("actuatorId").toInt(-1) == actId
                    && pc.value("actuatorPort").toString("A") == portLetter)
                {
                    const int tn = pc.value("targetNodeId").toInt(-1);
                    if (tn >= 0)
                        connected.append(QStringLiteral("%1(经%2)").arg(nodeName(tn), pc.value("name").toString()));
                }
            }
            return connected.isEmpty() ? QStringLiteral("未接节点") : connected.join(QStringLiteral("+"));
        };

        if (col == QLatin1String("hydraulicNodes"))
        {
            const int nid = row.value("id").toInt(-1);
            const QString ntype = row.value("nodeType").toString("Chamber");
            QStringList peers;
            for (const auto& v : doc.collection("hydraulicComponents"))
            {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true))
                    continue;
                for (const char* k : {"suctionNodeId", "deliveryNodeId", "portPNodeId", "portTNodeId",
                                      "portANodeId", "portBNodeId", "targetNodeId", "inletNodeId", "outletNodeId"})
                {
                    if (o.contains(QLatin1String(k)) && o.value(QLatin1String(k)).toInt(-1) == nid)
                    {
                        peers.append(o.value("name").toString());
                        break;
                    }
                }
            }
            for (const char* ac : {"hydraulicCylinders", "hydraulicMotors"})
            {
                for (const auto& v : doc.collection(QLatin1String(ac)))
                {
                    const auto o = v.toObject();
                    if (!o.value("enabled").toBool(true) || o.value("supplyMode").toString() != QLatin1String("ExternalCircuit"))
                        continue;
                    if (o.value("portANodeId").toInt(-1) == nid)
                        peers.append(o.value("name").toString() + QStringLiteral(".A"));
                    if (o.value("portBNodeId").toInt(-1) == nid)
                        peers.append(o.value("name").toString() + QStringLiteral(".B"));
                }
            }
            const QString typeStr = extendedEnumLabel(ntype);
            return peers.isEmpty()
                ? QStringLiteral("二维回路：%1（尚未连接元件端口）").arg(typeStr)
                : QStringLiteral("二维回路：%1 · 已连接 %2").arg(typeStr, peers.join(QStringLiteral("、")));
        }
        if (col == QLatin1String("hydraulicComponents"))
        {
            const QString ctype = row.value("componentType").toString("ReliefValve");
            if (ctype == QLatin1String("PortConnection"))
            {
                const QString nStr = nodeName(row.value("targetNodeId").toInt(-1));
                const QString atype = row.value("actuatorType").toString("Cylinder");
                const QString acol = atype == QLatin1String("Motor") ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders");
                const QString aStr = entityName(acol, row.value("actuatorId").toInt(-1), QStringLiteral("未选执行器"));
                const QString portStr = row.value("actuatorPort").toString("A");
                return QStringLiteral("端口连接：%1 ⇄ %2 · %3口").arg(nStr, aStr, portStr);
            }
            if (ctype == QLatin1String("Pump"))
                return QStringLiteral("二维回路：吸油口→%1，压油口→%2")
                    .arg(nodeName(row.value("suctionNodeId").toInt(-1)), nodeName(row.value("deliveryNodeId").toInt(-1)));
            if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
                return QStringLiteral("二维回路：P→%1，T→%2，A→%3，B→%4")
                    .arg(nodeName(row.value("portPNodeId").toInt(-1)), nodeName(row.value("portTNodeId").toInt(-1)),
                         nodeName(row.value("portANodeId").toInt(-1)), nodeName(row.value("portBNodeId").toInt(-1)));
            if (ctype == QLatin1String("Accumulator"))
                return QStringLiteral("二维回路：挂载节点→%1").arg(nodeName(row.value("targetNodeId").toInt(-1)));
            return QStringLiteral("二维回路：入口→%1，出口→%2")
                .arg(nodeName(row.value("inletNodeId").toInt(-1)), nodeName(row.value("outletNodeId").toInt(-1)));
        }
        if (col == QLatin1String("hydraulicCylinders") || col == QLatin1String("hydraulicMotors"))
        {
            const QString sm = row.value("supplyMode").toString("DirectionalValve");
            const QString actType = col == QLatin1String("hydraulicMotors") ? QStringLiteral("Motor") : QStringLiteral("Cylinder");
            const int aid = row.value("id").toInt(-1);
            if (sm == QLatin1String("ExternalCircuit"))
                return QStringLiteral("外部回路油口：A口→%1，B口→%2")
                    .arg(actuatorPortBoundSummary(actType, aid, QStringLiteral("A"), row.value("portANodeId").toInt(-1)),
                         actuatorPortBoundSummary(actType, aid, QStringLiteral("B"), row.value("portBNodeId").toInt(-1)));
            return QStringLiteral("控制模式：%1，切换为外部液压回路节点可接入二维管网").arg(extendedEnumLabel(sm));
        }
        if (col == QLatin1String("powerSupplies"))
        {
            const int sid = row.value("id").toInt(-1);
            QStringList invs;
            for (const auto& v : doc.collection("inverters"))
            {
                const auto o = v.toObject();
                if (o.value("enabled").toBool(true) && o.value("supplyId").toInt(-1) == sid)
                    invs.append(o.value("name").toString());
            }
            return invs.isEmpty()
                ? QStringLiteral("直流母线：%1 V（尚未挂载伺服逆变器）").arg(row.value("nominalVoltage").toDouble(270.0), 0, 'g', 4)
                : QStringLiteral("直流母线：%1 V · 供电逆变器：%2").arg(row.value("nominalVoltage").toDouble(270.0), 0, 'g', 4).arg(invs.join(QStringLiteral("、")));
        }
        if (col == QLatin1String("inverters"))
        {
            return QStringLiteral("供电电源：%1 · 控制模式：%2")
                .arg(entityName(QStringLiteral("powerSupplies"), row.value("supplyId").toInt(-1), QStringLiteral("独立母线")),
                     extendedEnumLabel(row.value("controlMode").toString("SpeedClosedLoop")));
        }
        if (col == QLatin1String("electricMotors") || col == QLatin1String("ehaActuators") || col == QLatin1String("emaActuators"))
        {
            const QString cm = row.value("controlMode").toString();
            const QString jStr = entityName(QStringLiteral("joints"), row.value("targetJointId").toInt(-1), QStringLiteral("两点安装/未选副"));
            if (cm == QLatin1String("ExternalInverter"))
                return QStringLiteral("电驱回路：逆变器→%1 · 机械端→%2")
                    .arg(entityName(QStringLiteral("inverters"), row.value("inverterId").toInt(-1), QStringLiteral("未选逆变器")), jStr);
            return QStringLiteral("机械连接：%1 · 本地驱动：%2").arg(jStr, extendedEnumLabel(cm));
        }
        return {};
    }

    QJsonObject createDefaultExtendedEntity(const MotionOcc::NativeMotionDocument& doc,
                                            const QString& collection,
                                            const QString& subType)
    {
        const int key = nextExtendedEntityId(doc, collection);
        const int body = firstEntityId(doc, QStringLiteral("bodies"), -1);
        const int joint = firstEntityId(doc, QStringLiteral("joints"), -1);
        QJsonObject row{
            {"id", key},
            {"name", extendedCollectionLabel(collection) + QStringLiteral("-%1").arg(key)}
        };
        auto merge = [&](const QJsonObject& values) {
            for (auto it = values.begin(); it != values.end(); ++it)
                row.insert(it.key(), it.value());
        };
        const QJsonObject pair{
            {"bodyIId", body},
            {"bodyJId", -1},
            {"localI", makeVecJson(0, 0, 0)},
            {"localJ", makeVecJson(0, 0, -100)}
        };

        if (collection == QLatin1String("bodyDrives"))
        {
            const QString mode = subType.isEmpty() ? QStringLiteral("LinearPosition") : subType;
            int movable = -1;
            for (const auto& item : doc.collection("bodies"))
            {
                const auto cand = item.toObject();
                if (!cand.value("isFixed").toBool())
                {
                    movable = cand.value("id").toInt(-1);
                    break;
                }
            }
            merge({
                {"bodyDriveMode", mode},
                {"targetBodyId", movable},
                {"referenceBodyId", -1},
                {"origin", makeVecJson()},
                {"enabled", true}
            });
            const bool pose = (mode == QLatin1String("Pose"));
            if (pose)
                row.insert("frameAngles", makeVecJson());
            else
            {
                row.insert("guide", true);
                row.insert("axis", mode.startsWith(QLatin1String("Rotation")) ? makeVecJson(0, 0, 1) : makeVecJson(1, 0, 0));
            }
            QJsonObject channels;
            const QString axes = pose ? QStringLiteral("XYZABC") : QStringLiteral("X");
            for (const QChar c : axes)
                channels.insert(QString(c), QJsonObject{{"expression", "0"}, {"driveTableX", QJsonArray{}}, {"driveTableY", QJsonArray{}}});
            row.insert("channels", channels);
        }
        else if (collection=="tensionCables" || collection=="flexibleCables" || collection=="pulleyCables")
        {
            int anchor=body;
            for (const auto& entry:doc.collection("bodies")) {
                const auto b=entry.toObject();
                if (!b.value("isFixed").toBool()) {anchor=b.value("id").toInt(body);break;}
            }
            merge(MotionOcc::newCableGeometry(collection,anchor));
        }
        else if (collection == QLatin1String("softStops"))
        {
            merge(pair);
            merge({
                {"enabled", true},
                {"direction", makeVecJson(0, 0, 1)},
                {"directionMode", 1},
                {"side", 1},
                {"stopPosition", 110.0},
                {"stiffness", 100.0},
                {"exponent", 1.0},
                {"damping", 1.0},
                {"dampingDepth", 0.1},
                {"hasTable", false},
                {"tableX", QJsonArray{}},
                {"tableY", QJsonArray{}}
            });
        }
        else if (collection == QLatin1String("hydraulicCylinders"))
        {
            int movable = body;
            for (const auto& item : doc.collection("bodies"))
            {
                const auto cand = item.toObject();
                if (!cand.value("isFixed").toBool())
                {
                    movable = cand.value("id").toInt(-1);
                    break;
                }
            }
            int linearJoint = -1;
            for (const auto& item : doc.collection("joints"))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value("jointType").toString();
                if (jt == QLatin1String("Translational") || jt == QLatin1String("Cylindrical"))
                {
                    linearJoint = cand.value("id").toInt(-1);
                    break;
                }
            }
            merge({
                {"enabled", true},
                {"mountMode", linearJoint >= 0 ? "Joint" : "Points"},
                {"targetJointId", linearJoint >= 0 ? linearJoint : joint},
                {"bodyIId", movable},
                {"bodyJId", -1},
                {"localI", makeVecJson(0, 0, 200)},
                {"localJ", makeVecJson(0, 0, 0)},
                {"pistonDiameter", 80.0},
                {"rodDiameter", 45.0},
                {"stroke", 400.0},
                {"initialStroke", 200.0},
                {"deadVolumeA", 50000.0},
                {"deadVolumeB", 50000.0},
                {"viscousFriction", 1.0},
                {"internalLeakage", 0.0},
                {"supplyMode", "DirectionalValve"},
                {"portANodeId", -1},
                {"portBNodeId", -1},
                {"ratedFlowLpm", 40.0},
                {"ratedPressureDrop", 3.5},
                {"commandExpression", "0"},
                {"commandTableX", QJsonArray{}},
                {"commandTableY", QJsonArray{}},
                {"initialPressureA", 1.0},
                {"initialPressureB", 1.0}
            });
        }
        else if (collection == QLatin1String("hydraulicMotors"))
        {
            int rotaryJoint = joint;
            for (const auto& item : doc.collection("joints"))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value("jointType").toString();
                if (jt == QLatin1String("Revolute") || jt == QLatin1String("Cylindrical"))
                {
                    rotaryJoint = cand.value("id").toInt(-1);
                    break;
                }
            }
            merge({
                {"enabled", true},
                {"targetJointId", rotaryJoint},
                {"displacementCcRev", 50.0},
                {"mechanicalEfficiency", 0.95},
                {"chamberVolumeA", 50000.0},
                {"chamberVolumeB", 50000.0},
                {"viscousDamping", 100.0},
                {"internalLeakage", 0.0},
                {"supplyMode", "DirectionalValve"},
                {"portANodeId", -1},
                {"portBNodeId", -1},
                {"ratedFlowLpm", 40.0},
                {"ratedPressureDrop", 3.5},
                {"commandExpression", "0"},
                {"commandTableX", QJsonArray{}},
                {"commandTableY", QJsonArray{}},
                {"initialPressureA", 1.0},
                {"initialPressureB", 1.0}
            });
        }
        else if (collection == QLatin1String("hydraulicNodes"))
        {
            const QString ntype = subType.isEmpty() ? QStringLiteral("Chamber") : subType;
            const auto fluid = doc.root.value("motionData").toObject().value("hydraulicFluid").toObject();
            row.insert("name", extendedEnumLabel(ntype) + QStringLiteral("-%1").arg(key));
            merge({{"enabled", true}, {"nodeType", ntype}});
            if (ntype == QLatin1String("Tank"))
                row.insert("pressureMPa", fluid.value("tankPressure").toDouble(0.1));
            else if (ntype == QLatin1String("PressureSource"))
            {
                const double ps = fluid.value("supplyPressure").toDouble(21.0);
                merge({{"pressureMPa", ps}, {"pressureExpression", QString::number(ps, 'g', 12)},
                       {"pressureTableX", QJsonArray{}}, {"pressureTableY", QJsonArray{}}});
            }
            else
                merge({{"volumeMl", 100.0}, {"initialPressureMPa", 1.0}});
        }
        else if (collection == QLatin1String("hydraulicComponents"))
        {
            const QString ctype = subType.isEmpty() ? QStringLiteral("ReliefValve") : subType;
            row.insert("name", extendedEnumLabel(ctype) + QStringLiteral("-%1").arg(key));
            int tankNode = -1, supplyNode = -1, firstNode = firstEntityId(doc, QStringLiteral("hydraulicNodes"), -1);
            for (const auto& item : doc.collection("hydraulicNodes"))
            {
                const auto n = item.toObject();
                const QString nt = n.value("nodeType").toString();
                if (nt == QLatin1String("Tank") && tankNode < 0)
                    tankNode = n.value("id").toInt(-1);
                if ((nt == QLatin1String("PressureSource") || nt == QLatin1String("Chamber")) && supplyNode < 0)
                    supplyNode = n.value("id").toInt(-1);
            }
            merge({{"enabled", true}, {"componentType", ctype}, {"commandTableX", QJsonArray{}}, {"commandTableY", QJsonArray{}}});
            if (ctype == QLatin1String("Pump"))
                merge({{"suctionNodeId", tankNode >= 0 ? tankNode : firstNode},
                       {"deliveryNodeId", supplyNode >= 0 ? supplyNode : -1},
                       {"displacementCcRev", 25.0}, {"speedExpression", "1500"},
                       {"volumetricEfficiency", 0.95}, {"mechanicalEfficiency", 0.90}, {"ratedPressureMPa", 21.0}});
            else if (ctype == QLatin1String("FlowSource"))
                merge({{"inletNodeId", tankNode >= 0 ? tankNode : firstNode},
                       {"outletNodeId", supplyNode >= 0 ? supplyNode : -1}, {"flowExpression", "20"}});
            else if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
                merge({{"portPNodeId", supplyNode >= 0 ? supplyNode : firstNode},
                       {"portTNodeId", tankNode >= 0 ? tankNode : -1},
                       {"portANodeId", -1}, {"portBNodeId", -1},
                       {"ratedFlowLpm", 40.0}, {"ratedPressureDropMPa", 3.5},
                       {"centerMode", "ClosedCenter"},
                       {"responseTimeMs", ctype == QLatin1String("ServoValve") ? 15.0 : 0.0},
                       {"underlap", 0.0}, {"commandExpression", "0"}});
            else if (ctype == QLatin1String("ReliefValve"))
                merge({{"inletNodeId", supplyNode >= 0 ? supplyNode : firstNode},
                       {"outletNodeId", tankNode >= 0 ? tankNode : -1},
                       {"crackingPressureMPa", 21.0}, {"pressureOverrideMPa", 1.0}, {"ratedFlowLpm", 60.0}});
            else if (ctype == QLatin1String("PressureReducingValve"))
                merge({{"inletNodeId", supplyNode >= 0 ? supplyNode : firstNode},
                       {"outletNodeId", -1}, {"regulatedPressureMPa", 10.0},
                       {"pressureBandMPa", 0.5}, {"ratedFlowLpm", 50.0}, {"ratedPressureDropMPa", 1.0}});
            else if (ctype == QLatin1String("SequenceValve"))
                merge({{"inletNodeId", supplyNode >= 0 ? supplyNode : firstNode},
                       {"outletNodeId", -1}, {"sequencePressureMPa", 15.0},
                       {"pressureBandMPa", 0.5}, {"ratedFlowLpm", 50.0}, {"ratedPressureDropMPa", 1.0}});
            else if (ctype == QLatin1String("CheckValve"))
                merge({{"inletNodeId", firstNode}, {"outletNodeId", -1},
                       {"crackingPressureMPa", 0.05}, {"ratedFlowLpm", 60.0}, {"ratedPressureDropMPa", 0.5}});
            else if (ctype == QLatin1String("ThrottleValve"))
                merge({{"inletNodeId", firstNode}, {"outletNodeId", -1},
                       {"ratedFlowLpm", 40.0}, {"ratedPressureDropMPa", 1.0}, {"commandExpression", "1"}});
            else if (ctype == QLatin1String("Pipe"))
                merge({{"inletNodeId", firstNode}, {"outletNodeId", -1},
                       {"lengthMm", 1000.0}, {"diameterMm", 12.0}, {"localLossCoeff", 0.5}});
            else if (ctype == QLatin1String("Filter"))
                merge({{"inletNodeId", firstNode}, {"outletNodeId", -1},
                       {"ratedFlowLpm", 80.0}, {"cleanPressureDropMPa", 0.15}, {"foulingFactor", 1.0}});
            else if (ctype == QLatin1String("Accumulator"))
                merge({{"targetNodeId", supplyNode >= 0 ? supplyNode : firstNode},
                       {"prechargePressureMPa", 10.0}, {"gasVolumeL", 1.0}, {"polytropicGamma", 1.3}});
            else if (ctype == QLatin1String("PortConnection"))
            {
                const int firstCyl = firstEntityId(doc, QStringLiteral("hydraulicCylinders"), -1);
                const int firstMot = firstEntityId(doc, QStringLiteral("hydraulicMotors"), -1);
                const bool useMotor = firstCyl < 0 && firstMot >= 0;
                merge({{"targetNodeId", firstNode},
                       {"actuatorType", useMotor ? "Motor" : "Cylinder"},
                       {"actuatorId", useMotor ? firstMot : firstCyl},
                       {"actuatorPort", "A"}, {"conductanceLpm", 200.0}});
            }
        }
        else if (collection == QLatin1String("powerSupplies"))
        {
            merge({{"enabled", true}, {"nominalVoltage", 270.0}, {"voltageExpression", "270"},
                   {"voltageTableX", QJsonArray{}}, {"voltageTableY", QJsonArray{}},
                   {"internalResistance", 0.05}, {"capacitanceMf", 4.7},
                   {"maxCurrent", 120.0}, {"chopperVoltage", 310.0}, {"chopperResistance", 8.0}});
        }
        else if (collection == QLatin1String("inverters"))
        {
            merge({{"enabled", true}, {"supplyId", firstEntityId(doc, QStringLiteral("powerSupplies"), -1)},
                   {"nominalBusVoltage", 270.0}, {"controlMode", "SpeedClosedLoop"},
                   {"efficiency", 0.96}, {"maxCurrent", 60.0},
                   {"kpPosition", 8.0}, {"kpSpeed", 0.30}, {"kiSpeed", 2.5}, {"kpCurrent", 5.0},
                   {"commandExpression", "0"}, {"commandTableX", QJsonArray{}}, {"commandTableY", QJsonArray{}}});
        }
        else if (collection == QLatin1String("electricMotors"))
        {
            int rotaryJoint = joint;
            for (const auto& item : doc.collection("joints"))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value("jointType").toString();
                if (jt == QLatin1String("Revolute") || jt == QLatin1String("Cylindrical"))
                {
                    rotaryJoint = cand.value("id").toInt(-1);
                    break;
                }
            }
            merge({{"enabled", true}, {"targetJointId", rotaryJoint},
                   {"resistance", 0.45}, {"inductanceMh", 3.0},
                   {"torqueConstant", 0.85}, {"backEmfConstant", 0.85},
                   {"gearRatio", 1.0}, {"gearEfficiency", 0.96}, {"viscousDamping", 10.0},
                   {"busVoltage", 48.0}, {"maxCurrent", 60.0},
                   {"controlMode", "SpeedClosedLoop"}, {"inverterId", -1},
                   {"kpPosition", 8.0}, {"kpSpeed", 0.25}, {"kiSpeed", 2.5}, {"kpCurrent", 6.0},
                   {"commandExpression", "0"}, {"commandTableX", QJsonArray{}}, {"commandTableY", QJsonArray{}}});
        }
        else if (collection == QLatin1String("ehaActuators") || collection == QLatin1String("emaActuators"))
        {
            int transJoint = joint;
            for (const auto& item : doc.collection("joints"))
            {
                const auto cand = item.toObject();
                const auto jt = cand.value("jointType").toString();
                if (jt == QLatin1String("Translational") || jt == QLatin1String("Cylindrical"))
                {
                    transJoint = cand.value("id").toInt(-1);
                    break;
                }
            }
            merge(pair);
            row.insert("localJ", makeVecJson(0, 0, -200));
            merge({{"enabled", true}, {"mountMode", "Points"}, {"targetJointId", transJoint},
                   {"stroke", 300.0}, {"initialStroke", 150.0},
                   {"busVoltage", 270.0}, {"viscousFriction", 2.5},
                   {"controlMode", "PositionServo"}, {"inverterId", -1},
                   {"commandExpression", ""}, {"commandTableX", QJsonArray{}}, {"commandTableY", QJsonArray{}}});
            if (collection == QLatin1String("ehaActuators"))
            {
                merge({{"pistonDiameter", 70.0}, {"rodDiameter", 40.0}, {"deadVolume", 50000.0},
                       {"pumpDisplacementCcRev", 4.5}, {"boostPressureMPa", 1.5}, {"maxReliefPressureMPa", 28.0},
                       {"internalLeakage", 0.02}, {"pumpEfficiency", 0.92},
                       {"resistance", 0.35}, {"torqueConstant", 0.55}, {"backEmfConstant", 0.55},
                       {"rotorInertia", 800.0}, {"maxCurrent", 55.0},
                       {"kpPosition", 60.0}, {"kpSpeed", 0.25}, {"kiSpeed", 3.0}, {"kpCurrent", 5.0}});
            }
            else
            {
                merge({{"screwLead", 10.0}, {"gearRatio", 2.0}, {"mechanicalEfficiency", 0.90},
                       {"resistance", 0.40}, {"inductanceMh", 2.5},
                       {"torqueConstant", 0.65}, {"backEmfConstant", 0.65}, {"maxCurrent", 45.0},
                       {"kpPosition", 12.0}, {"kpSpeed", 0.35}, {"kiSpeed", 2.0}, {"kpCurrent", 5.0}});
            }
        }
        return row;
    }

    namespace {
    // 表达式不交给普通数值框计算；聚焦和移出时保持原有符号及单位。
    class CommandEdit final : public MxFunctions::mCalcLineEdit {
        QString last;
        std::shared_ptr<QString> unit;
        bool timeOnly;
    public:
        CommandEdit(const QString& initial,std::shared_ptr<QString> display,bool target,QWidget* parent,bool optional=false):
            mCalcLineEdit(CalcMode::Standard,parent),unit(std::move(display)),timeOnly(target),allowBlank(optional) {
            // 这里接受带单位和测量变量的函数，提交时由函数解析器校验。
            setValidator(nullptr);
            setMaxLength(2*1024*1024);
            setExpression(initial);
        }
        void setExpression(const QString& value){last=value;setText(value);}
        QString storedText() const {return last;}
    protected:
        void focusInEvent(QFocusEvent* event) override {QLineEdit::focusInEvent(event);}
        void focusOutEvent(QFocusEvent* event) override {check();QLineEdit::focusOutEvent(event);}
        void keyPressEvent(QKeyEvent* event) override {
            if(event->key()==Qt::Key_Enter || event->key()==Qt::Key_Return) check();
            QLineEdit::keyPressEvent(event);
        }
    private:
        bool allowBlank;
        void check() {
            if(isReadOnly() || text()==last) return;
            if(allowBlank && text().trimmed().isEmpty()){last.clear();clear();return;}
            QString error;
            if(checkModelFormula(text(),unit->isEmpty()?QString("1"):*unit,false,timeOnly,error)) last=text();
            else {QToolTip::showText(mapToGlobal(QPoint(0,height())),error,this);setText(last);}
        }
    };
    }
    static bool editCommandDialog(QWidget* parent,
                                      QString& inOutExpression,
                                      QJsonArray& inOutTableX,
                                      QJsonArray& inOutTableY,
                                      const QString& unitLabel,
                                      double durationSec, bool timeOnly, bool allowBlank)
    {
        MechMainWindow::mFramelessDialog dlg(motionDialogParent(parent));
        const auto quantity=unitLabel.isEmpty()?QString("1"):unitLabel;
        dlg.setWindowTitle(QStringLiteral("编辑函数与采样表   ·   输出 %1").arg(quantity));
        dlg.resize(540, 440);
        auto* layout = new QVBoxLayout();

        auto* exprForm = new QFormLayout;
        auto* exprEdit = new QLineEdit(inOutExpression,&dlg);
        exprEdit->setMaxLength(2*1024*1024);
        auto* modelFn=new QPushButton("函数编辑器…",&dlg);
        modelFn->setObjectName("mxModelFunctionEditor");
        styleMotionSecondaryButton(modelFn);
        QObject::connect(modelFn,&QPushButton::clicked,&dlg,[&]{
            auto text=exprEdit->text();
            if(editModelFormula(&dlg,text,quantity,false,timeOnly)) exprEdit->setText(text);
        });
        const QString funcTip = QStringLiteral("当下方采样表非空（≥2 行且时间严格递增）时优先按表插值；清空表格则使用表达式 f(t)（t 单位：s，参考时长 %1 s）。例如：100*sin(2*pi*t) 或 STEP(t, 0, 0, 1, 50)")
                                    .arg(durationSec, 0, 'g', 4);
        exprEdit->setPlaceholderText(QStringLiteral("例如 100*sin(2*pi*t)"));
        exprEdit->setToolTip(funcTip);
        auto* functions=new QHBoxLayout;
        functions->addWidget(exprEdit,1);functions->addWidget(modelFn);
        exprForm->addRow(new PanelLabel(QStringLiteral("表达式:")), functions);
        layout->addLayout(exprForm);

        const int nRows = std::max(inOutTableX.size(), inOutTableY.size());
        const QString col0Title = QStringLiteral("时间 t (s)");
        const QString col1Title = unitLabel.isEmpty() ? QStringLiteral("幅值") : QStringLiteral("幅值 (%1)").arg(unitLabel);
        auto* table = new QTableWidget(nRows, 2, &dlg);
        table->setToolTip(funcTip);
        setCurveHeaders(table,"时间 / s","幅值 / "+quantity);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        for (int r = 0; r < nRows; ++r)
        {
            table->setItem(r, 0, new QTableWidgetItem(r < inOutTableX.size() ? QString::number(inOutTableX[r].toDouble(), 'g', 14) : QStringLiteral("0")));
            table->setItem(r, 1, new QTableWidgetItem(r < inOutTableY.size() ? QString::number(inOutTableY[r].toDouble(), 'g', 14) : QStringLiteral("0")));
        }
        layout->addWidget(table, 1);

        if (auto* btnRow = attachMotionTwoColumnTableTools(table, &dlg, {}, col0Title, col1Title, true))
        {
            auto* clrBtn = new QPushButton(QStringLiteral("清空表格"), &dlg);
            styleMotionSecondaryButton(clrBtn);
            btnRow->insertWidget(std::max(0, btnRow->count() - 1), clrBtn);
            QObject::connect(clrBtn, &QPushButton::clicked, &dlg, [table] { table->setRowCount(0); });
            layout->addLayout(btnRow);
        }

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        localizeDialogButtonBox(buttons);
        layout->addWidget(buttons);
        dlg.setExternalLayout(layout, true);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
            if (table->rowCount() == 1)
            {
                MechMainWindow::mFramelessMessageBox::warning(&dlg, QStringLiteral("时间采样表"), QStringLiteral("时间表至少需要 2 行采样点，清空表格可改用表达式。"));
                return;
            }
            QJsonArray tx, ty;
            QVector<double> x,y;
            QString error;
            const auto text=exprEdit->text().trimmed().isEmpty()?QString("0"):exprEdit->text().trimmed();
            if (table->rowCount()==0 && !checkModelFormula(text,quantity,false,timeOnly,error)) {
                MechMainWindow::mFramelessMessageBox::warning(&dlg,QStringLiteral("表达式无效"),error);
                return;
            }
            if (table->rowCount()>0 && !readCurveCells(table,x,y,error)) {
                MechMainWindow::mFramelessMessageBox::warning(&dlg,QStringLiteral("时间采样表"),error);
                return;
            }
            for(double v:x) tx.append(v);
            for(double v:y) ty.append(v);
            inOutExpression = allowBlank ? exprEdit->text() : text;
            inOutTableX = tx;
            inOutTableY = ty;
            dlg.accept();
        });
        return dlg.exec() == QDialog::Accepted;
    }

    bool editExpressionAndTableDialog(QWidget* parent, QString& expr, QJsonArray& tx, QJsonArray& ty,
                                      const QString& unit, double durationSec, bool timeOnly)
    {
        return editCommandDialog(parent, expr, tx, ty, unit, durationSec, timeOnly, false);
    }

    void appendMotionEngineExtensions(QWidget* panel, const QString& collection, int id)
    {
        if (!panel)
            return;
        auto* panelLayout = qobject_cast<QVBoxLayout*>(panel->layout());
        if (!panelLayout)
            return;

        if (auto* old = panel->findChild<QWidget*>(QStringLiteral("mxMotionEngineExtContainer"), Qt::FindDirectChildrenOnly))
        {
            panelLayout->removeWidget(old);
            delete old;
        }
        if (collection == QLatin1String("joints")) return;
        if (id < 0 && collection != QLatin1String("autoFlexBodies"))
            return;

        ModelData::mModelData* initMd = nullptr;
        auto* initRec = currentSyncedRecord(&initMd);
        if (!initRec)
            return;

        auto* container = new QWidget(panel);
        container->setObjectName(QStringLiteral("mxMotionEngineExtContainer"));
        auto* extLayout = new QVBoxLayout(container);
        extLayout->setContentsMargins(0, 0, 0, 0);
        extLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        int insertPos = std::max(0, panelLayout->count() - 1);
        if (auto* actionRow = panel->findChild<QWidget*>(QStringLiteral("mxAutoFlexActionRow"), Qt::FindDirectChildrenOnly))
        {
            const int actIdx = panelLayout->indexOf(actionRow);
            if (actIdx >= 0)
                insertPos = actIdx;
        }
        panelLayout->insertWidget(insertPos, container);

        auto* bus = MotionWorkbenchSignals::instance();

        if (collection == QLatin1String("scenarios"))
        {
            auto* fold = addExtensionSection(container, QStringLiteral("静力平衡与预载"));
            QComboBox* mode = nullptr;
            if (panel && panel->findChild<QComboBox*>(QStringLiteral("mxScenarioAnalysisTypeCmb")))
            {
                // 顶部已有“分析类型 → 求解模式”，此处创建隐藏同步桥接控件，避免同一面板出现两行重复的分析类型下拉框
                mode = new QComboBox(container);
                mode->setObjectName(QStringLiteral("engine_analysisType"));
                mode->addItem(QStringLiteral("动力学"), QStringLiteral("Dynamic"));
                mode->addItem(QStringLiteral("运动学分析"), QStringLiteral("Kinematic"));
                mode->addItem(QStringLiteral("准静态分析"), QStringLiteral("QuasiStatic"));
                mode->addItem(QStringLiteral("静力平衡"), QStringLiteral("Static"));
                mode->addItem(QStringLiteral("预载后动力学"), QStringLiteral("PreloadedDynamics"));
                const QString initAT = initRec->extDoc.entity(collection, id)
                                           .value(QStringLiteral("analysisType"))
                                           .toString(QStringLiteral("Dynamic"));
                const int atIdx = mode->findData(initAT);
                mode->setCurrentIndex(atIdx >= 0 ? atIdx : 0);
                mode->hide();
            }
            else
            {
                mode = addExtChoice(fold, collection, id, QStringLiteral("analysisType"), QStringLiteral("分析类型:"),
                                    {{"动力学", "Dynamic"}, {"运动学分析", "Kinematic"}, {"准静态分析", "QuasiStatic"}, {"静力平衡", "Static"}, {"预载后动力学", "PreloadedDynamics"}},
                                    QStringLiteral("Dynamic"));
                mode->setToolTip(QStringLiteral("运动学分析直接求解几何约束与逆动力学反力；准静态分析逐步求解静平衡序列；预载后动力学先建立预载静平衡构型再启动瞬态积分。"));
            }
            QList<QWidget*> fields;
            fields << addExtNumber(fold, collection, id, QStringLiteral("staticMaxIterations"), QStringLiteral("最大迭代数:"), 100, true);
            fields << addExtNumber(fold, collection, id, QStringLiteral("staticTolerance"), QStringLiteral("平衡容差:"), 1e-8, true);
            fields << addExtNumber(fold, collection, id, QStringLiteral("staticConstraintTolerance"), QStringLiteral("约束容差:"), 1e-7, true);
            fields << addExtNumber(fold, collection, id, QStringLiteral("staticStepDamping"), QStringLiteral("步长系数:"), 1.0, true);
            const auto updateMode = [panel, mode, fields] {
                const QString curType = mode->currentData().toString();
                for (auto* f : fields)
                    f->setEnabled(curType != QLatin1String("Dynamic"));
                if (panel)
                {
                    if (auto* topCmb = panel->findChild<QComboBox*>(QStringLiteral("mxScenarioAnalysisTypeCmb")))
                    {
                        const int topIdx = topCmb->findData(curType);
                        if (topIdx >= 0 && topCmb->currentIndex() != topIdx)
                            topCmb->setCurrentIndex(topIdx);
                    }
                }
            };
            QObject::connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), container, updateMode);
            updateMode();

            auto* projFold = addExtensionSection(container, QStringLiteral("时间步长与位置投影"));
            const auto scEntity = initRec->extDoc.entity(collection, id);
            auto* schedule=new QPushButton(outputScheduleLabel(scEntity),projFold);
            schedule->setObjectName("mxEditOutputSchedule");
            schedule->setToolTip("在指定的全局时刻更改采样间隔。动力学积分步长可以比采样间隔更短。");
            projFold->addRow(QStringLiteral("分段输出:"),schedule);
            QObject::connect(schedule,&QPushButton::clicked,projFold,[schedule,collection,id]{
                ModelData::mModelData* md=nullptr;
                auto* record=currentSyncedRecord(&md);
                if (!record || !md) return;
                const auto original=record->extDoc.entity(collection,id);
                if (original.isEmpty()) return;
                QJsonObject patch;
                if (!editOutputSchedule(schedule,original,patch)) return;
                ModelData::mModelData* after=nullptr;
                auto* rec=currentSyncedRecord(&after);
                if (!rec || after!=md || rec->extDoc.entity(collection,id)!=original) return;
                const auto previous=rec->extDoc;
                setRecordExtensionFields(md,*rec,collection,id,patch);
                const auto edited=rec->extDoc.entity(collection,id);
                if (edited==original) return;
                rec->undoEdits.push_back({previous,rec->extDoc,QStringLiteral("调整分段输出")});
                rec->redoEdits.clear();
                schedule->setText(outputScheduleLabel(edited));
                emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
            });
            auto* projCheck = new QCheckBox(QStringLiteral("每步执行约束位置投影校正"), projFold);
            projCheck->setChecked(scEntity.value("positionAssemblyPerStep").toBool(true));
            projFold->addRow(projCheck);
            auto* projIter = new QSpinBox(projFold);
            projIter->setButtonSymbols(QAbstractSpinBox::NoButtons);
            projIter->setRange(1, 50);
            projIter->setValue(std::clamp(scEntity.value("positionAssemblyIterations").toInt(50), 1, 50));
            projIter->setEnabled(projCheck->isChecked());
            projFold->addRow(QStringLiteral("投影迭代数:"), projIter);
            QObject::connect(projCheck, &QCheckBox::toggled, projFold, [=](bool checked) {
                projIter->setEnabled(checked);
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"positionAssemblyPerStep", checked}});
            });
            QObject::connect(projIter, qOverload<int>(&QSpinBox::valueChanged), projFold, [=](int v) {
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"positionAssemblyIterations", v}});
            });
            auto* substeps = new QSpinBox(projFold);
            substeps->setObjectName("mxLinearizedSubsteps");
            substeps->setButtonSymbols(QAbstractSpinBox::NoButtons);
            substeps->setRange(0, 64);
            substeps->setSpecialValueText(QStringLiteral("自动"));
            substeps->setValue(scEntity.value("linearizedSubsteps").toInt());
            substeps->setToolTip(QStringLiteral("线性化隐式欧拉在每个输出间隔内使用的最少积分步数。填 0 恢复自动设置。大转角、动作触发与收敛检查仍可加密。其他积分器不使用此项。"));
            projFold->addRow(QStringLiteral("欧拉细分数:"), substeps);
            QObject::connect(substeps, qOverload<int>(&QSpinBox::valueChanged), projFold, [=](int v) {
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"linearizedSubsteps", v}});
            });
            auto* mnfIntCmb = addExtChoice(projFold, collection, id, QStringLiteral("mnfIntegratorType"), QStringLiteral("柔体积分器:"),
                                           {{"HHT 自适应积分", "HHT"}, {"Radau IIA 五阶", "RADAU_IIA5"}, {"线性化隐式欧拉", "EULER_IMPLICIT_LINEARIZED"}}, QStringLiteral("HHT"));
            mnfIntCmb->setToolTip(QStringLiteral("独立接口自动柔性体和导入 MNF 可选用 Radau IIA 五阶，计算光滑双边约束机构的柔性瞬态。"));
            auto* mnfStep = addExtNumber(projFold, collection, id, QStringLiteral("mnfMaxInternalStep"),
                                         QStringLiteral("柔体内部步长上限:"), 0.002, true, QStringLiteral("s"));
            mnfStep->setToolTip(QStringLiteral("每个结果输出间隔内的积分步长上限。高频响应可用步长减半复核同一节点的幅值和相位。"));
            const auto updateMnfStep = [mnfIntCmb, mnfStep, collection, id](bool needSync) {
                const auto method = mnfIntCmb->currentData().toString();
                mnfStep->setEnabled(method != QLatin1String("EULER_IMPLICIT_LINEARIZED"));
                if (const auto* rec = needSync ? currentSyncedRecord(nullptr) : currentRecordNoSync(nullptr)) {
                    if (!rec->extDoc.entity(collection, id).contains("mnfMaxInternalStep"))
                        mnfStep->setText(QString::number(method == QLatin1String("RADAU_IIA5") ?
                            MotionOcc::NativeModalRadauDefaultStep : 0.002, 'g', 15));
                }
            };
            QObject::connect(mnfIntCmb, qOverload<int>(&QComboBox::currentIndexChanged), mnfStep, [updateMnfStep] { updateMnfStep(true); });
            updateMnfStep(false);
            addExtChoice(projFold, collection, id, QStringLiteral("independentPositionProjection"), QStringLiteral("接口投影权重:"),
                         {{"质量加权", "MASS"}, {"质量 + 刚度加权", "MASS_STIFFNESS"}}, QStringLiteral("MASS"));

            auto* hydFold = addExtensionSection(container, QStringLiteral("机电液耦合初始化"));
            auto* steadyCheck = new QCheckBox(QStringLiteral("按初始静载平衡液压执行器腔压"), hydFold);
            steadyCheck->setToolTip(QStringLiteral("启用后在 t=0 自动反算平衡重力与外载所需的液压缸/液压马达 A、B 腔初始压力，并同步关联容腔初压。"));
            steadyCheck->setChecked(scEntity.value("hydraulicSteadyInit").toBool(false));
            hydFold->addRow(steadyCheck);
            QObject::connect(steadyCheck, &QCheckBox::toggled, hydFold, [=](bool checked) {
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"hydraulicSteadyInit", checked}});
            });
        }
        else if (collection == QLatin1String("couplings"))
        {
            auto* fold = addExtensionSection(container, QStringLiteral("三维啮合与相位"));
            const QString meshTip = QStringLiteral("非零压力角与螺旋角会在三维斜齿轮/齿条啮合点真实产生径向分力与轴向推力反力。");
            auto* alphaEdit = addExtNumber(fold, collection, id, QStringLiteral("pressureAngleDeg"), QStringLiteral("压力角 α:"), 0.0, false, QStringLiteral("°"));
            auto* betaEdit = addExtNumber(fold, collection, id, QStringLiteral("helixAngleDeg"), QStringLiteral("螺旋角 β:"), 0.0, false, QStringLiteral("°"));
            auto* phaseEdit = addExtNumber(fold, collection, id, QStringLiteral("phaseDeg"), QStringLiteral("啮合相位:"), 0.0, false, QStringLiteral("°"));
            alphaEdit->setToolTip(meshTip);
            betaEdit->setToolTip(meshTip);
            auto* checkPhase = new QCheckBox(QStringLiteral("强制保持啮合相位"), fold);
            checkPhase->setToolTip(QStringLiteral("强制保持齿轮/齿条初始啮合相位，消除长时间积分跳齿漂移。"));
            checkPhase->setChecked(initRec->extDoc.entity(collection, id).value("checkPhase").toBool(false));
            fold->addRow(checkPhase);
            QObject::connect(checkPhase, &QCheckBox::toggled, fold, [=](bool checked) {
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"checkPhase", checked}});
            });
            const auto syncCoupling = [=](bool needSync) {
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = needSync ? currentSyncedRecord(&liveMd) : currentRecordNoSync(&liveMd);
                if (!liveRec)
                    return;
                const QString cType = liveRec->extDoc.entity(collection, id).value("couplingType").toString();
                const bool gearLike = cType == QLatin1String("Gear") || cType == QLatin1String("GearRack");
                fold->setVisible(gearLike);
                alphaEdit->setEnabled(gearLike);
                betaEdit->setEnabled(gearLike);
                phaseEdit->setEnabled(gearLike);
                checkPhase->setEnabled(gearLike);
                if (gearLike)
                    fold->refreshLayout();
            };
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionCouplingSig, container, [=](bool, int) { syncCoupling(true); });
            syncCoupling(false);
        }
        else if (collection == QLatin1String("springs"))
        {
            const auto function=initRec->extDoc.entity(collection,id)["tableFunction"].toObject();
            if (!function.isEmpty()) {
                const auto key=function["tableId"].toInt(-1);
                const auto name=initRec->extDoc.entity("splineTables",key)["name"].toString();
                auto* fold=addExtensionSection(container,QStringLiteral("两点曲线力"));
                auto* edit=new QPushButton(QStringLiteral("编辑曲线…"),fold);
                edit->setObjectName("mxAxialTableEdit");edit->setToolTip(name.toHtmlEscaped());
                styleMotionSecondaryButton(edit);
                fold->addRow(edit);
                QObject::connect(edit,&QPushButton::clicked,fold,[=]{Migration::editImportedDesign(edit->window(),key);});
                fold->refreshLayout();
                return;
            }
            if (initRec->extDoc.entity(collection,id)["axialState"].isObject()) {
                auto* state=addExtensionSection(container,QStringLiteral("轴向状态反馈"));
                state->setObjectName("mxAxialFeedback");
                const bool force=initRec->extDoc.entity(collection,id)["axialState"].toObject()["quantity"]=="Force";
                const auto unit=force?"N":"mm";
                auto* initial=addExtNumber(state,collection,id,force?"initialN":"initialMm",force?"初始反馈力":"初始状态",0,false,unit,"axialState");
                auto* rate=addExtNumber(state,collection,id,"ratePerS","回归速率",0,false,"1/s","axialState");
                auto* center=addExtNumber(state,collection,id,force?"equilibriumN":"equilibriumMm",force?"平衡反馈力":"平衡状态",0,false,unit,"axialState");
                initial->setToolTip(force?"独立积分的力状态，按原方程的符号与弹簧力叠加。":"独立积分的初始长度。初始力由该值、自由长度、预载和两端速度共同决定。");
                rate->setToolTip(force?"反馈力以此速率趋近平衡值。回归速率须大于零。":"状态变化率为两端分离速度减去回归速率与状态偏差的乘积。设为零时只积分分离速度。");
                center->setToolTip(force?"反馈力长期趋近的数值。":"两端静止时状态逐渐趋近的长度，回归速率为零时无效。");
                state->refreshLayout();
                return;
            }
            auto* fold = addExtensionSection(container, QStringLiteral("非线性刚度查表"));
            auto* btnRow = new QWidget(fold);
            auto* btnLayout = new QHBoxLayout(btnRow);
            btnLayout->setContentsMargins(0, 0, 0, 0);
            btnLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
            auto* editBtn = new QPushButton(QStringLiteral("编辑查表…"), btnRow);
            auto* clearBtn = new QPushButton(QStringLiteral("清空"), btnRow);
            styleMotionSecondaryButton(editBtn);
            styleMotionSecondaryButton(clearBtn);
            btnLayout->addWidget(editBtn, 1);
            btnLayout->addWidget(clearBtn);
            fold->addRow(btnRow);

            const auto syncSpringTable = [=](bool needSync) {
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = needSync ? currentSyncedRecord(&liveMd) : currentRecordNoSync(&liveMd);
                if (!liveRec)
                    return;
                const auto sObj = liveRec->extDoc.entity(collection, id);
                const auto tx = sObj.value("tableX").toArray();
                const bool torsion = sObj.value("springType").toString() == QLatin1String("Torsional");
                clearBtn->setEnabled(!tx.isEmpty());
                editBtn->setText(tx.isEmpty()
                    ? QStringLiteral("编辑查表…")
                    : QStringLiteral("编辑查表 (%1 点)…").arg(tx.size()));
                editBtn->setToolTip(tx.isEmpty()
                    ? QStringLiteral("当前未配置查表，使用上方线性刚度或力函数表达式。")
                    : QStringLiteral("已启用非线性查表：共 %1 组（%2）采样点，优先于常数刚度生效。")
                          .arg(tx.size()).arg(torsion ? QStringLiteral("°, N·mm") : QStringLiteral("mm, N")));
                fold->refreshLayout();
            };
            QObject::connect(editBtn, &QPushButton::clicked, container, [=] {
                editSpringLookupTableDialog(panel, id);
                syncSpringTable(true);
            });
            QObject::connect(clearBtn, &QPushButton::clicked, container, [=] {
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd))
                {
                    if (auto* sp = liveRec->springs.getData(id))
                    {
                        sp->setTable({}, {});
                        syncRecordToDocument(liveMd, *liveRec);
                        syncSpringTable(false);
                    }
                }
            });
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionSpringSig, container, [=](bool, int) { syncSpringTable(true); });
            syncSpringTable(false);
        }
        else if (collection == QLatin1String("contacts"))
        {
            auto* fold = addExtensionSection(container, QStringLiteral("解析几何接触"));
            const auto cRow = initRec->extDoc.entity(collection, id);
            const bool hasAnalytic = cRow.contains("analyticContact");
            fold->setObjectName(QStringLiteral("MotionContactAnalytic"));
            fold->setVisible(hasAnalytic || !MotionOcc::isFlexContact(initRec->extDoc, cRow));
            const auto cfg = cRow.value("analyticContact").toObject();
            const auto actShape = cfg.value("actionShape").toObject();
            const auto basShape = cfg.value("baseShape").toObject();
            const auto actBodyCom = initRec->extDoc.entity("bodies", cRow.value("actionBodyId").toInt(-1)).value("centerOfMass").toObject();
            const auto basBodyCom = initRec->extDoc.entity("bodies", cRow.value("baseBodyId").toInt(-1)).value("centerOfMass").toObject();

            auto* enableChk = new QCheckBox(QStringLiteral("启用解析球/盒接触"), fold);
            enableChk->setToolTip(QStringLiteral("使用解析球体/长方体几何执行高速精确 SMC 碰撞计算"));
            enableChk->setObjectName(QStringLiteral("MotionContactAnalyticEnabled"));
            enableChk->setChecked(hasAnalytic);
            fold->addRow(enableChk);

            auto* detail = new QWidget(fold);
            auto* form = new QFormLayout(detail);
            form->setContentsMargins(0, 0, 0, 0);
            form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            form->setHorizontalSpacing(MxFunctions::UiMetrics::columnGap());
            form->setVerticalSpacing(MxFunctions::UiMetrics::rowGap());

            auto* actKind = new QComboBox(detail);
            actKind->addItem(QStringLiteral("球体"), QStringLiteral("Sphere"));
            actKind->addItem(QStringLiteral("长方体"), QStringLiteral("Box"));
            actKind->setCurrentIndex(std::max(0, actKind->findData(actShape.value("kind").toString("Sphere"))));
            actKind->setMinimumWidth(qMin(50, qMax(actKind->minimumWidth(), actKind->minimumSizeHint().width())));
            form->addRow(new PanelLabel(QStringLiteral("动作体形状:")), actKind);
            const auto actCenter = makeSpinVec3Row(form, detail, QStringLiteral("动作中心(mm):"), QStringLiteral("engine_actCtr"),
                                                   actShape.contains("center") ? actShape.value("center").toObject() : actBodyCom, 0.0);
            auto* actRad = new QDoubleSpinBox(detail);
            actRad->setButtonSymbols(QAbstractSpinBox::NoButtons);
            actRad->setDecimals(4); actRad->setRange(1e-3, 1e8); actRad->setKeyboardTracking(false);
            actRad->setValue(actShape.value("radius").toDouble(25.0));
            auto* actRadLbl = new PanelLabel(QStringLiteral("动作球半径:"), detail);
            form->addRow(actRadLbl, actRad);

            auto* actSizeLbl = new PanelLabel(QStringLiteral("动作盒尺寸:"), detail);
            auto* actSizeWrap = new QWidget(detail);
            std::array<QDoubleSpinBox*, 3> actSize{};
            {
                auto* h = new QHBoxLayout(actSizeWrap); h->setContentsMargins(0, 0, 0, 0); h->setSpacing(4);
                const auto sz = actShape.value("size").toObject();
                const char* ks[3] = {"x", "y", "z"};
                for (int i = 0; i < 3; ++i)
                {
                    auto* sp = new QDoubleSpinBox(actSizeWrap);
                    sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
                    sp->setDecimals(4); sp->setRange(1e-3, 1e8); sp->setKeyboardTracking(false);
                    sp->setValue(sz.value(QLatin1String(ks[i])).toDouble(50.0));
                    h->addWidget(sp);
                    actSize[i] = sp;
                }
                form->addRow(actSizeLbl, actSizeWrap);
            }

            auto* basKind = new QComboBox(detail);
            basKind->addItem(QStringLiteral("球体"), QStringLiteral("Sphere"));
            basKind->addItem(QStringLiteral("长方体"), QStringLiteral("Box"));
            basKind->setCurrentIndex(std::max(0, basKind->findData(basShape.value("kind").toString("Box"))));
            basKind->setMinimumWidth(qMin(50, qMax(basKind->minimumWidth(), basKind->minimumSizeHint().width())));
            form->addRow(new PanelLabel(QStringLiteral("基本体形状:")), basKind);
            const auto basCenter = makeSpinVec3Row(form, detail, QStringLiteral("基本中心(mm):"), QStringLiteral("engine_basCtr"),
                                                   basShape.contains("center") ? basShape.value("center").toObject() : basBodyCom, 0.0);
            auto* basRad = new QDoubleSpinBox(detail);
            basRad->setButtonSymbols(QAbstractSpinBox::NoButtons);
            basRad->setDecimals(4); basRad->setRange(1e-3, 1e8); basRad->setKeyboardTracking(false);
            basRad->setValue(basShape.value("radius").toDouble(25.0));
            auto* basRadLbl = new PanelLabel(QStringLiteral("基本球半径:"), detail);
            form->addRow(basRadLbl, basRad);

            auto* basSizeLbl = new PanelLabel(QStringLiteral("基本盒尺寸:"), detail);
            auto* basSizeWrap = new QWidget(detail);
            std::array<QDoubleSpinBox*, 3> basSize{};
            {
                auto* h = new QHBoxLayout(basSizeWrap); h->setContentsMargins(0, 0, 0, 0); h->setSpacing(4);
                const auto sz = basShape.value("size").toObject();
                const char* ks[3] = {"x", "y", "z"};
                for (int i = 0; i < 3; ++i)
                {
                    auto* sp = new QDoubleSpinBox(basSizeWrap);
                    sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
                    sp->setDecimals(4); sp->setRange(1e-3, 1e8); sp->setKeyboardTracking(false);
                    sp->setValue(sz.value(QLatin1String(ks[i])).toDouble(100.0));
                    h->addWidget(sp);
                    basSize[i] = sp;
                }
                form->addRow(basSizeLbl, basSizeWrap);
            }

            const auto makeParam = [&](const QString& name, const QString& title, double defVal) {
                auto* sp = new QDoubleSpinBox(detail);
                sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
                sp->setDecimals(4); sp->setRange(0.0, 1e9); sp->setKeyboardTracking(false);
                sp->setValue(cfg.value(name).toDouble(defVal));
                form->addRow(new PanelLabel(title), sp);
                return sp;
            };
            auto* ktSpin = makeParam(QStringLiteral("tangentialStiffness"), QStringLiteral("切向刚度:"), 50.0);
            auto* gnSpin = makeParam(QStringLiteral("normalDampingRate"), QStringLiteral("法向阻尼率:"), 20.0);
            auto* gtSpin = makeParam(QStringLiteral("tangentialDampingRate"), QStringLiteral("切向阻尼率:"), 20.0);
            auto* marginSpin = makeParam(QStringLiteral("collisionMargin"), QStringLiteral("碰撞裕度:"), 1.0);
            fold->addRow(detail);

            const auto syncVis = [=] {
                const bool on = enableChk->isChecked();
                detail->setVisible(on);
                const bool actSphere = actKind->currentData().toString() == QLatin1String("Sphere");
                actRadLbl->setVisible(actSphere); actRad->setVisible(actSphere);
                actSizeLbl->setVisible(!actSphere); actSizeWrap->setVisible(!actSphere);
                const bool basSphere = basKind->currentData().toString() == QLatin1String("Sphere");
                basRadLbl->setVisible(basSphere); basRad->setVisible(basSphere);
                basSizeLbl->setVisible(!basSphere); basSizeWrap->setVisible(!basSphere);
                fold->refreshLayout();
            };
            const auto commitAnalytic = [=] {
                syncVis();
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = currentSyncedRecord(&liveMd);
                if (!liveRec)
                    return;
                if (!enableChk->isChecked())
                {
                    setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"analyticContact", QJsonValue::Null}});
                    fold->setVisible(!MotionOcc::isFlexContact(liveRec->extDoc, liveRec->extDoc.entity(collection, id)));
                    return;
                }
                const auto buildShape = [](QComboBox* kind, const std::array<QDoubleSpinBox*, 3>& ctr,
                                           QDoubleSpinBox* rad, const std::array<QDoubleSpinBox*, 3>& sz) {
                    QJsonObject s{
                        {"kind", kind->currentData().toString()},
                        {"center", QJsonObject{{"x", ctr[0]->value()}, {"y", ctr[1]->value()}, {"z", ctr[2]->value()}}}
                    };
                    if (kind->currentData().toString() == QLatin1String("Sphere"))
                        s.insert("radius", rad->value());
                    else
                        s.insert("size", QJsonObject{{"x", sz[0]->value()}, {"y", sz[1]->value()}, {"z", sz[2]->value()}});
                    return s;
                };
                QJsonObject nextCfg{
                    {"actionShape", buildShape(actKind, actCenter, actRad, actSize)},
                    {"baseShape", buildShape(basKind, basCenter, basRad, basSize)},
                    {"tangentialStiffness", ktSpin->value()},
                    {"normalDampingRate", gnSpin->value()},
                    {"tangentialDampingRate", gtSpin->value()},
                    {"collisionMargin", marginSpin->value()}
                };
                setRecordExtensionFields(liveMd, *liveRec, collection, id, QJsonObject{{"analyticContact", nextCfg}});
            };
            QObject::connect(enableChk, &QCheckBox::toggled, fold, [=](bool) { commitAnalytic(); });
            QObject::connect(actKind, qOverload<int>(&QComboBox::currentIndexChanged), fold, [=](int) { commitAnalytic(); });
            QObject::connect(basKind, qOverload<int>(&QComboBox::currentIndexChanged), fold, [=](int) { commitAnalytic(); });
            for (auto* sp : {actCenter[0], actCenter[1], actCenter[2], actRad, actSize[0], actSize[1], actSize[2],
                             basCenter[0], basCenter[1], basCenter[2], basRad, basSize[0], basSize[1], basSize[2],
                             ktSpin, gnSpin, gtSpin, marginSpin})
            {
                QObject::connect(sp, qOverload<double>(&QDoubleSpinBox::valueChanged), fold, [=](double) { commitAnalytic(); });
            }
            syncVis();
        }
        else if (collection == QLatin1String("drives"))
        {
            auto* fold = addExtensionSection(container, QStringLiteral("执行器限制"));
            auto* effort = addExtNumber(fold, collection, id, QStringLiteral("effortLimit"), QStringLiteral("额定输出:"), 0.0);
            auto* power = addExtNumber(fold, collection, id, QStringLiteral("powerLimit"), QStringLiteral("功率限制:"), 0.0, false, QStringLiteral("W"));
            auto* speed = addExtNumber(fold, collection, id, QStringLiteral("noLoadSpeed"), QStringLiteral("空载速度:"), 0.0);
            const auto updateDriveExt = [=] {
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = currentSyncedRecord(&liveMd);
                if (!liveRec)
                    return;
                const auto drive = liveRec->extDoc.entity(collection, id);
                const auto mode = drive.value("controlMode").toString();
                const bool enabled = (mode == QLatin1String("Force") || mode == QLatin1String("Torque"));
                const bool isForce = (mode == QLatin1String("Force"));
                effort->setEnabled(enabled);
                power->setEnabled(enabled);
                speed->setEnabled(enabled);
                setMotionQuantityUnit(effort,enabled ? (isForce ? QStringLiteral("N") : QStringLiteral("N·mm")) : QString());
                setMotionQuantityUnit(speed,enabled ? (isForce ? QStringLiteral("mm/s") : QStringLiteral("°/s")) : QString());
                const QString tipText = enabled
                    ? QStringLiteral("额定输出单位 %1，空载速度单位 %2；0 表示不限制。")
                          .arg(isForce ? QStringLiteral("N") : QStringLiteral("N·mm"),
                               isForce ? QStringLiteral("mm/s") : QStringLiteral("°/s"))
                    : QStringLiteral("在控制模式中选择力或力矩后，可设置额定输出、功率和空载速度包络限制。");
                effort->setToolTip(tipText);
                power->setToolTip(tipText);
                speed->setToolTip(tipText);
                fold->refreshLayout();
            };
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionDriveSig, container, [=](bool, int) { updateDriveExt(); });
            updateDriveExt();
        }
        else if (collection == QLatin1String("autoFlexBodies"))
        {
            auto* fold = addExtensionSection(container, QStringLiteral("接口耦合与模态检查"));
            const QString initModeFallback = (id < 0 && !panel->property("mxPendingInterfaceMode").toString().isEmpty())
                                                 ? panel->property("mxPendingInterfaceMode").toString()
                                                 : QStringLiteral("SharedBody");
            auto* mode = addExtChoice(fold, collection, id, QStringLiteral("interfaceMode"), QStringLiteral("接口方式:"),
                                      {{"共用参考体", "SharedBody"}, {"独立接口", "Independent"}},
                                      initModeFallback);
            mode->setObjectName(QStringLiteral("mxAutoFlexInterfaceModeCombo"));
            if (id < 0)
            {
                const QString pend = panel->property("mxPendingInterfaceMode").toString();
                if (!pend.isEmpty())
                {
                    const int pIdx = mode->findData(pend);
                    if (pIdx >= 0)
                    {
                        const QSignalBlocker bm(mode);
                        mode->setCurrentIndex(pIdx);
                    }
                }
            }
            const QString initModalAnalysisFallback = (id < 0 && !panel->property("mxPendingModalAnalysisMode").toString().isEmpty())
                                                          ? panel->property("mxPendingModalAnalysisMode").toString()
                                                          : QStringLiteral("NormalModes");
            auto* analysisMode = addExtChoice(fold, collection, id, QStringLiteral("modalAnalysisMode"), QStringLiteral("分析模式:"),
                                              {{"常规模态", "NormalModes"},
                                               {"残余矢量模态", "ResidualVector"}},
                                              initModalAnalysisFallback);
            analysisMode->setObjectName(QStringLiteral("mxAutoFlexModalAnalysisModeCombo"));
            if (id < 0)
            {
                const QString pendModal = panel->property("mxPendingModalAnalysisMode").toString();
                if (!pendModal.isEmpty())
                {
                    const int pmIdx = analysisMode->findData(pendModal);
                    if (pmIdx >= 0)
                    {
                        const QSignalBlocker bpm(analysisMode);
                        analysisMode->setCurrentIndex(pmIdx);
                    }
                }
            }
            auto* groupsBtn = new QPushButton(QStringLiteral("设置运动副接口分组…"), fold);
            groupsBtn->setToolTip(QStringLiteral("为连接此柔性体的运动副手动划分独立接口组；留空自动按各副点分组。"));
            styleMotionSecondaryButton(groupsBtn);
            fold->addRow(groupsBtn);
            auto* inspectBtn = new QPushButton(QStringLiteral("检查真实模态振型…"), fold);
            inspectBtn->setObjectName(QStringLiteral("nativeInspectModes"));
            inspectBtn->setToolTip(QStringLiteral("三维预览各阶固有频率、周期与归一化模态振型动画，支持导出 CSV。"));
            styleMotionSecondaryButton(inspectBtn);
            fold->addRow(inspectBtn);

            QPointer<QWidget> panelGuard(panel);
            QObject::connect(groupsBtn, &QPushButton::clicked, container, [panelGuard] {
                QTimer::singleShot(0, panelGuard, [panelGuard] {
                    if (!panelGuard)
                        return;
                    QMetaObject::invokeMethod(panelGuard.data(), "slot_saveAndEditInterfaceGroups");
                });
            });
            QObject::connect(inspectBtn, &QPushButton::clicked, container, [panelGuard] {
                QTimer::singleShot(0, panelGuard, [panelGuard] {
                    if (!panelGuard)
                        return;
                    QMetaObject::invokeMethod(panelGuard.data(), "slot_saveAndInspectModes");
                });
            });

            const auto updateFlexExt = [=] {
                const bool independent = mode->currentData().toString() == QLatin1String("Independent");
                const bool useResVec = analysisMode->currentData().toString() == QLatin1String("ResidualVector");
                panel->setProperty("mxPendingInterfaceMode", mode->currentData().toString());
                panel->setProperty("mxPendingModalAnalysisMode", analysisMode->currentData().toString());
                groupsBtn->setVisible(independent);
                mode->setToolTip(independent
                    ? QStringLiteral("每个接口保留独立的运动与受力。使用与导出 MNF 相同的网格、附着和模态缩减。")
                    : QStringLiteral("所有附着区连接同一个刚性参考体，使用固定接口模态缩减。"));
                analysisMode->setToolTip(useResVec
                    ? QStringLiteral("残余矢量模态分析模式：在固定界面主模态基础上增广静力残余柔度矢量模态，补偿高频模态截断引起的局部惯性与连接柔度损失。")
                    : QStringLiteral("常规模态分析模式：保留固定界面主模态与接口约束模态的标准 Craig-Bampton 缩减基。"));
                if (id >= 0) {
                    ModelData::mModelData* liveMd = nullptr;
                    if (auto* liveRec = currentSyncedRecord(&liveMd)) {
                        liveRec->inspectedModes.erase(id);
                        setRecordExtensionFields(liveMd, *liveRec, collection, id,
                            QJsonObject{{QStringLiteral("interfaceMode"), mode->currentData().toString()},
                                        {QStringLiteral("modalAnalysisMode"), analysisMode->currentData().toString()}});
                        emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
                    }
                }
                fold->refreshLayout();
            };
            QObject::connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), container, [=](int) {
                updateFlexExt();
            });
            QObject::connect(analysisMode, qOverload<int>(&QComboBox::currentIndexChanged), container, [=](int) {
                updateFlexExt();
            });
            updateFlexExt();
        }

        if (id >= 0 && QStringList{"scenarios", "drives", "sensors", "controllers", "autoFlexBodies"}.contains(collection))
        {
            auto* fold = addExtensionSection(container, QStringLiteral("参数告警"));
            auto* status = new QLabel(fold);
            status->setWordWrap(true);
            status->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::warning().name()));
            fold->addRow(status);
            const auto updateCheck = [=] {
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = currentSyncedRecord(&liveMd);
                if (!liveRec)
                    return;
                const auto row = liveRec->extDoc.entity(collection, id);
                QString issue = MotionOcc::nativeTypedRecordIssue(row, collection, liveRec->extDoc);
                const bool hasIssue = !issue.isEmpty();
                fold->setVisible(hasIssue);
                if (hasIssue && status->text() != issue)
                {
                    status->setText(issue);
                    status->setToolTip(issue);
                    fold->refreshLayout();
                }
            };
            QObject::connect(bus, &MotionWorkbenchSignals::extendedDocumentChangedSig, container, [=](int) { updateCheck(); });
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionScenarioSig, container, [=](bool, int) { updateCheck(); });
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionDriveSig, container, [=](bool, int) { updateCheck(); });
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionSensorSig, container, [=](bool, int) { updateCheck(); });
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionControllerSig, container, [=](bool, int) { updateCheck(); });
            QObject::connect(bus, &MotionWorkbenchSignals::createUpdateMotionAutoFlexSig, container, [=](bool, int) { updateCheck(); });
            updateCheck();
        }
    }

    // ==================== MotionExtendedEntityPanel ====================

    MotionExtendedEntityPanel::MotionExtendedEntityPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_outerLayout = new QVBoxLayout(this);
        m_outerLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
    }

    MotionExtendedEntityPanel::~MotionExtendedEntityPanel()
    {
        clearPickersAndWidgets();
    }

    void MotionExtendedEntityPanel::clearPickersAndWidgets()
    {
        for (const auto& pp : m_pointPickers)
        {
            if (pp)
            {
                if (pp->pickController())
                    pp->pickController()->setPickActive(false);
                pp->clearAllHighlight();
            }
        }
        m_pointPickers.clear();
        m_dirPickers.clear();
        if (m_bodyContainer)
        {
            m_outerLayout->removeWidget(m_bodyContainer);
            delete m_bodyContainer;
            m_bodyContainer = nullptr;
        }
        while (QLayoutItem* item = m_outerLayout->takeAt(0))
        {
            if (item->widget())
                delete item->widget();
            delete item;
        }
    }

    void MotionExtendedEntityPanel::clearViewportReferenceHighlight()
    {
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* w = vm ? vm->getPreRenderWidget() : nullptr;
        bool needRepaint = false;

        if (w)
        {
            if (!m_highlightedJointIds.isEmpty())
            {
                if (auto* sc = w->GetSymbolController())
                {
                    std::vector<QString> hideNames;
                    for (int jid : m_highlightedJointIds)
                    {
                        const QString sName = QStringLiteral("motionJoint_%1").arg(jid);
                        if (sc->isExistSymbol(sName))
                            hideNames.push_back(sName);
                    }
                    if (!hideNames.empty())
                    {
                        sc->setSymbolShowState(hideNames, false);
                        sc->UpdateAllSymbol();
                        MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(w);
                        needRepaint = true;
                    }
                }
            }
            if (m_hasHighlightedParts)
            {
                const auto prevSel = MechPreData::getPreWidgetSelectPartID(w);
                if (!prevSel.empty())
                {
                    MechPreData::reducePreWidgetSelectPartID(w, prevSel);
                    MechPreData::UpdatePreWidgetHighlight(w);
                    needRepaint = true;
                }
            }
            CableScene::endEdit(w);
            if (needRepaint)
                w->updatePaint();
        }
        m_highlightedJointIds.clear();
        m_hasHighlightedParts = false;
    }

    void MotionExtendedEntityPanel::updateViewportReferenceHighlight(const QJsonObject& row)
    {
        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* w = vm ? vm->getPreRenderWidget() : nullptr;
        ModelData::mModelData* md = vm ? vm->getModelData() : nullptr;
        if (!w || !md)
            return;

        auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());
        syncRecordToDocument(md, rec);
        const auto& doc = rec.extDoc;

        QSet<int> jointIds;
        QSet<int> bodyIds;

        auto addJoint = [&](int jid) {
            if (jid >= 0 && !doc.entity(QStringLiteral("joints"), jid).isEmpty())
                jointIds.insert(jid);
        };
        auto addBody = [&](int bid) {
            if (bid >= 0 && !doc.entity(QStringLiteral("bodies"), bid).isEmpty())
                bodyIds.insert(bid);
        };

        if (m_collection == QLatin1String("importedMnfBodies"))
        {
            addBody(row.value("targetBodyId").toInt(-1));
        }
        else if (m_collection == QLatin1String("bodyDrives"))
        {
            addBody(row.value("targetBodyId").toInt(-1));
            addBody(row.value("referenceBodyId").toInt(-1));
        }
        else if (m_collection == QLatin1String("softStops"))
        {
            addBody(row.value("bodyIId").toInt(-1));
            addBody(row.value("bodyJId").toInt(-1));
        }
        else if (m_collection == QLatin1String("hydraulicMotors") || m_collection == QLatin1String("electricMotors"))
        {
            addJoint(row.value("targetJointId").toInt(-1));
        }
        else if (m_collection == QLatin1String("hydraulicCylinders")
                 || m_collection == QLatin1String("ehaActuators")
                 || m_collection == QLatin1String("emaActuators"))
        {
            if (row.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
            {
                addJoint(row.value("targetJointId").toInt(-1));
            }
            else
            {
                addBody(row.value("bodyIId").toInt(-1));
                addBody(row.value("bodyJId").toInt(-1));
            }
        }
        else if (m_collection == QLatin1String("hydraulicComponents")
                 && row.value("componentType").toString() == QLatin1String("PortConnection"))
        {
            const bool isMotor = row.value("actuatorType").toString(QStringLiteral("Cylinder")) == QLatin1String("Motor");
            const int actId = row.value("actuatorId").toInt(-1);
            const QJsonObject act = doc.entity(isMotor ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders"), actId);
            if (!act.isEmpty())
            {
                if (isMotor || act.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                    addJoint(act.value("targetJointId").toInt(-1));
                else
                {
                    addBody(act.value("bodyIId").toInt(-1));
                    addBody(act.value("bodyJId").toInt(-1));
                }
            }
        }
        else if (m_collection == QLatin1String("inverters"))
        {
            for (const char* actCol : {"electricMotors", "ehaActuators", "emaActuators"})
            {
                for (const auto& v : doc.collection(QLatin1String(actCol)))
                {
                    const auto o = v.toObject();
                    if (o.value("controlMode").toString() == QLatin1String("ExternalInverter")
                        && o.value("inverterId").toInt(-1) == m_entityId)
                    {
                        if (QLatin1String(actCol) == QLatin1String("electricMotors")
                            || o.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                            addJoint(o.value("targetJointId").toInt(-1));
                        else
                        {
                            addBody(o.value("bodyIId").toInt(-1));
                            addBody(o.value("bodyJId").toInt(-1));
                        }
                    }
                }
            }
        }

        if (auto* sc = w->GetSymbolController())
        {
            std::vector<QString> toHide;
            for (int oldId : m_highlightedJointIds)
            {
                if (!jointIds.contains(oldId))
                {
                    const QString sName = QStringLiteral("motionJoint_%1").arg(oldId);
                    if (sc->isExistSymbol(sName))
                        toHide.push_back(sName);
                }
            }
            if (!toHide.empty())
                sc->setSymbolShowState(toHide, false);

            std::vector<QString> toShow;
            for (int jid : jointIds)
            {
                MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(sc, rec.joints.getData(jid), w);
                const QString sName = QStringLiteral("motionJoint_%1").arg(jid);
                if (sc->isExistSymbol(sName))
                    toShow.push_back(sName);
            }
            if (!toShow.empty())
                sc->setSymbolShowState(toShow, true);

            if (!toHide.empty() || !toShow.empty())
            {
                sc->UpdateAllSymbol();
                MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(w);
            }
        }
        m_highlightedJointIds = jointIds;

        const auto prevSel = MechPreData::getPreWidgetSelectPartID(w);
        if (!prevSel.empty())
            MechPreData::reducePreWidgetSelectPartID(w, prevSel);

        std::set<int> partSet;
        for (int bid : bodyIds)
        {
            const auto pSet = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
            partSet.insert(pSet.begin(), pSet.end());
            for (int pid : doc.bodyPartBindings.value(bid))
                if (pid > 0) partSet.insert(pid);
        }
        if (!partSet.empty())
        {
            MechPreData::addPreWidgetSelectPartID(w, std::vector<int>(partSet.begin(), partSet.end()));
            m_hasHighlightedParts = true;
        }
        else
        {
            m_hasHighlightedParts = false;
        }
        MechPreData::UpdatePreWidgetHighlight(w);
        // 只高亮编辑中的索，避免把整套支架和滑轮也涂成选中色。
        CableScene::edit(w,m_collection,row,doc.root.value("motionData").toObject());
        w->updatePaint();
    }

    void MotionExtendedEntityPanel::uneditExtendedPanel()
    {
        if (m_collection == QLatin1String("importedMnfBodies"))
        {
            mMotionFlexBridge::clearFlexBodyPreview();
        }
        clearViewportReferenceHighlight();
        setEditing(false);
        clearPickersAndWidgets();
        m_collection.clear();
        m_entityId = -1;
    }

    void MotionExtendedEntityPanel::openNewEntity(const QString& collection, const QString& subType)
    {
        ModelData::mModelData* md = nullptr;
        auto* rec = currentSyncedRecord(&md);
        if (!rec)
            return;
        m_collection = collection;
        QJsonObject row = createDefaultExtendedEntity(rec->extDoc, collection, subType);
        row.insert("name", ensureUniqueExtendedName(rec->extDoc, collection, row.value("name").toString(), row.value("id").toInt(-1)));
        m_entityId = row.value("id").toInt(-1);
        upsertExtendedEntity(md, *rec, m_collection, row);
        emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(m_collection, m_entityId, true);
        emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md ? md->getModelDataID() : 0);
        setEditing(true);
        rebuildEditor(row, false);
        if (collection=="flexibleCables" && md && rec->extDoc.collection(collection).size()==1 &&
            rec->extDoc.collection("bodies").isEmpty() && rec->extDoc.bodyPartBindings.isEmpty()) {
            QString geometryError;
            if (cableRoutingParts(md,rec->extDoc,{},geometryError).empty() &&
                (geometryError.isEmpty() || geometryError=="尚未载入装配几何。")) {
                // 空白工程只有原点的默认比例。首次创建时要让两端和拱高都进入视口。
                const int modelId=md->getModelDataID(), id=m_entityId;
                QTimer::singleShot(0,this,[this,modelId,id] {
                    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    if (!vm || !vm->getModelData() || vm->getModelData()->getModelDataID()!=modelId ||
                        m_collection!="flexibleCables" || m_entityId!=id) return;
                    fitExerciseGeometry(-.28,1.,-.52);
                });
            }
        }
    }

    void MotionExtendedEntityPanel::openEditEntity(const QString& collection, int id)
    {
        ModelData::mModelData* md = nullptr;
        auto* rec = currentSyncedRecord(&md);
        if (!rec)
            return;
        QJsonObject row = rec->extDoc.entity(collection, id);
        if (row.isEmpty())
            return;
        m_collection = collection;
        m_entityId = id;
        setEditing(true);
        rebuildEditor(row, false);
    }

    void MotionExtendedEntityPanel::rebuildEditor(const QJsonObject& initialRow, bool isCreate)
    {
        clearPickersAndWidgets();

        ModelData::mModelData* md = nullptr;
        auto* rec = currentSyncedRecord(&md);
        if (!rec)
            return;
        const auto& doc = rec->extDoc;

        m_bodyContainer = new QWidget(this);
        auto* bodyLayout = new QVBoxLayout(m_bodyContainer);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        bodyLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        m_outerLayout->addWidget(m_bodyContainer);
        m_outerLayout->addStretch(1);

        if (CableScene::accepts(m_collection)) {
            const auto collection=m_collection;
            const int eid=m_entityId;
            const int modelId=md->getModelDataID();
            updateViewportReferenceHighlight(initialRow);
            auto* owner=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            const QPointer<mxr::CCSMRendWidget> view=owner ? owner->getPreRenderWidget() : nullptr;
            const auto currentEdgeHost=[this,collection,eid,modelId,view]() -> ModelData::mModelData* {
                if (!view || m_entityId!=eid || m_collection!=collection || !CableScene::canPreviewEdge(view,eid)) return nullptr;
                auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* model=vm ? vm->getModelData() : nullptr;
                return model && model->getModelDataID()==modelId && vm->getPreRenderWidget()==view.data() ? model : nullptr;
            };
            CableEdgeAccess edge;
            if (view && collection=="flexibleCables") {
                using V=CableRoutingView::Vec;
                using Marks=CableRoutingView::Marks;
                edge.routing.surface=view->getOsgWidget();
                edge.routing.project=[view](const V& world,QPointF& at) {
                    if (!view || !view->getOsgWidget() || !view->getCameraController()) return false;
                    const auto camera=view->getCameraController();
                    const MotionViewportPixels px(view->getOsgWidget(),camera->getCameraState());
                    const auto s=camera->worldToScreen({float(world[0]),float(world[1]),float(world[2])});
                    at=QPointF(s.x/px.xScale,s.y/px.yScale);
                    return std::isfinite(at.x()) && std::isfinite(at.y());
                };
                edge.routing.ray=[view](const QPointF& at,V& eye,V& dir) {
                    if (!view || !view->getOsgWidget() || !view->getCameraController()) return false;
                    const auto camera=view->getCameraController();
                    const MotionViewportPixels px(view->getOsgWidget(),camera->getCameraState());
                    const auto r=camera->makeRay(float(at.x()*px.xScale),float(at.y()*px.yScale));
                    eye={r.origin.x,r.origin.y,r.origin.z};
                    dir={r.dir.x,r.dir.y,r.dir.z};
                    return true;
                };
                edge.routing.parts=[currentEdgeHost](const std::vector<int>& ids,QString& error) {
                    ModelData::mModelData* live=nullptr;
                    const auto* record=currentRecordNoSync(&live);
                    if (!record || !live || currentEdgeHost()!=live) {
                        error="请切回当前装配后再布线。";
                        return CableRoutingView::Parts{};
                    }
                    return cableRoutingParts(live,record->extDoc,ids,error);
                };
                edge.routing.scenarios=[currentEdgeHost] {
                    ModelData::mModelData* live=nullptr;
                    const auto* record=currentRecordNoSync(&live);
                    return record && live && currentEdgeHost()==live?record->extDoc.collection("scenarios"):QJsonArray{};
                };
                edge.routing.draw=[view,eid](const QJsonObject& draft,const Marks& handles,int selected,const Marks& warn,
                                             const CableRoutingView::Shape& solved,CableRoutingView::Layer layer) {
                    if (view) CableScene::previewRoute(view,eid,draft,handles,selected,warn,solved.get(),
                        layer==CableRoutingView::Layer::ToleranceEnvelope);
                };
            }
            edge.read=[currentEdgeHost](int edgeId,int count,MotionOcc::CableEdge::Path& path)->QString {
                auto* model=currentEdgeHost();
                if (!model || !model->getGeoEngineDataMgr() || edgeId<0) return "请在当前装配中重新选择边线。";
                try {
                    auto& engine=model->getGeoEngineDataMgr()->engine();
                    const EventDispatcher::mGeoObjectRef ref(GeoNeutralData::GN_ShapeType::Edge,edgeId);
                    const double length=engine.curveLength(ref);
                    if (!std::isfinite(length) || length<=.1) return "请选择长度大于 0.1 mm 的开口边。";
                    // 几何服务返回安装姿态下的全局坐标，不重复叠加实例变换。
                    const auto raw=engine.edgeSamplesUniformAbscissa(ref,count);
                    for (const auto& s:raw) {
                        if (!s.ok) return "边线采样失败，请选择另一条边。";
                        path.push_back({s.point.x(),s.point.y(),s.point.z()});
                    }
                } catch (...) {return "当前边线无法读取，请重新拾取。";}
                return {};
            };
            edge.verify=[currentEdgeHost](const QJsonObject& next)->QString {
                ModelData::mModelData* live=nullptr;
                const auto* record=currentRecordNoSync(&live);
                if (!record || !live || currentEdgeHost()!=live) return "当前装配已变化，请重新选择边线。";
                return MotionOcc::flexibleMountIssue(next,record->extDoc);
            };
            edge.mark=[view,eid](const MotionOcc::CableEdge::Path& path) {
                if (!view) return;
                QVector<QVector3D> points;
                for (const auto& p:path) points.append(QVector3D(float(p[0]),float(p[1]),float(p[2])));
                CableScene::previewEdge(view,eid,points);
            };
            buildCableEditor(collection,initialRow,doc.root.value("motionData").toObject(),
                             bodyLayout,m_pointPickers,m_dirPickers,
                [this,collection,eid,modelId](const QJsonObject& previous,const QJsonObject& changed) {
                    ModelData::mModelData* liveMd=nullptr;
                    auto* current=currentSyncedRecord(&liveMd);
                    if (!current || !liveMd || liveMd->getModelDataID()!=modelId ||
                        m_entityId!=eid || m_collection!=collection) return;
                    auto next=current->extDoc.entity(collection,eid);
                    if (next.isEmpty()) return;
                    // 仅写回本次改动，保留原坐标精度、选填项和树上更新的名称。
                    for (auto it=previous.begin();it!=previous.end();++it)
                        if (!changed.contains(it.key())) next.remove(it.key());
                    for (auto it=changed.begin();it!=changed.end();++it)
                        if (previous.value(it.key())!=it.value()) next.insert(it.key(),it.value());
                    if (next==current->extDoc.entity(collection,eid)) return;
                    // 面板仍在编辑，沿用就地写回。此处调用 commitTrialEdit 会同步关闭编辑器。
                    const auto before=current->extDoc;
                    upsertExtendedEntity(liveMd,*current,collection,next);
                    current->undoEdits.push_back({before,current->extDoc,QStringLiteral("编辑线缆")});
                    current->redoEdits.clear();
                    updateViewportReferenceHighlight(next);
                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(collection,eid,false);
                    emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(modelId);
                },[this,collection,eid,modelId](int station) {
                    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    if (!vm || !vm->getModelData() || vm->getModelData()->getModelDataID()!=modelId ||
                        m_entityId!=eid || m_collection!=collection) return;
                    CableScene::focusStation(vm->getPreRenderWidget(),collection,eid,station);
                },[this,collection,eid,modelId]()->QJsonObject {
                    ModelData::mModelData* live=nullptr;
                    const auto* current=currentRecordNoSync(&live);
                    if (!current || !live || live->getModelDataID()!=modelId ||
                        m_entityId!=eid || m_collection!=collection) return {};
                    QJsonArray materials;
                    auto& mgr=live->getManager<MaterialData::mMaterialManager>(MxFunctions::Physical_Material);
                    for (int key:mgr.getAllMatID()) {
                        auto mat=mgr.getMaterialData(key);
                        if (!mat) continue;
                        const auto props=mat->getAllProps().value(MxFunctions::LinearElastic_Isotropic);
                        bool hasE=false,hasNu=false,hasRho=false;
                        const double e=props.value(MxFunctions::MatProp_YoungsModulus).toDouble(&hasE);
                        const double nu=props.value(MxFunctions::MatProp_Botson).toDouble(&hasNu);
                        const double rho=props.value(MxFunctions::MatProp_Density).toDouble(&hasRho);
                        if (!hasE || !hasNu || !hasRho) continue;
                        const auto item=MotionOcc::CableSectionUse::material(key,mat->getMaterialName(),e,nu,rho);
                        if (!item.isEmpty()) materials.append(item);
                    }
                    return {{"flexibleCables",current->extDoc.collection("flexibleCables")},
                            {"bodies",current->extDoc.collection("bodies")},{"materials",materials}};
                },std::move(edge));
            return;
        }
        QJsonObject row = initialRow;
        const QString subTypeKey = m_collection == QLatin1String("hydraulicNodes") ? QStringLiteral("nodeType")
                                 : m_collection == QLatin1String("hydraulicComponents") ? QStringLiteral("componentType")
                                 : m_collection == QLatin1String("bodyDrives") ? QStringLiteral("bodyDriveMode")
                                                                               : QString();
        const auto defaults = createDefaultExtendedEntity(doc, m_collection, subTypeKey.isEmpty() ? QString() : row.value(subTypeKey).toString());
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            if (!row.contains(it.key()))
                row.insert(it.key(), it.value());

        // 外部 MNF 柔性体专用属性卡（即时写回，无保存/取消按钮；勾选启用自动停用同刚体自动柔性体）
        if (m_collection == QLatin1String("importedMnfBodies"))
        {
            const QString mnfFile = row.contains("sourceModalDigest") ? row["sourceModalFile"].toString(row["name"].toString()) : row.value("mnfFile").toString();
            const int curTargetBodyId = row.value("targetBodyId").toInt(-1);
            const QString targetBodyName = doc.entity("bodies", curTargetBodyId).value("name").toString(QStringLiteral("未选择"));
            const int nJointBindings = row.value("jointBindings").toObject().size();
            const QString mnfTip = QStringLiteral("MNF 文件：%1\n关联运动体：%2\n已显式映射副数：%3（其余关联运动副/力元/标记点求解时自动就近匹配）")
                                       .arg(mnfFile.isEmpty() ? QStringLiteral("(内嵌资产)") : mnfFile, targetBodyName)
                                       .arg(nJointBindings);

            auto* baseSec = new FoldSection(QStringLiteral("基础信息"), m_bodyContainer);

            auto* bodyCombo = new QComboBox(baseSec);
            bodyCombo->setToolTip(QStringLiteral("选择承载该 MNF 柔性体的可动运动体；启用时同运动体的自动柔性体自动停用\n") + mnfTip);
            bodyCombo->addItem(QStringLiteral("未选择"), -1);
            for (const auto& bv : doc.collection("bodies")) {
                const auto b = bv.toObject();
                if (!b.value("isFixed").toBool(false))
                    bodyCombo->addItem(b.value("name").toString(), b.value("id").toInt());
            }
            if (int bIdx = bodyCombo->findData(curTargetBodyId); bIdx >= 0)
                bodyCombo->setCurrentIndex(bIdx);
            bodyCombo->setMinimumWidth(qMin(50, qMax(bodyCombo->minimumWidth(), bodyCombo->minimumSizeHint().width())));
            baseSec->addRow(new PanelLabel(QStringLiteral("目标刚体:")), bodyCombo);

            auto* enChk = new QCheckBox(QStringLiteral("启用"), baseSec);
            enChk->setChecked(row.value("enabled").toBool(true));
            enChk->setToolTip(QStringLiteral("启用当前 MNF 柔性体参与求解（同运动体的自动柔性体将自动停用）"));
            baseSec->addRow(new PanelLabel(QStringLiteral("状态:")), enChk);
            bodyLayout->addWidget(baseSec);

            auto* modalSec = new FoldSection(QStringLiteral("模态与阻尼"), m_bodyContainer);
            auto* dampSpin = new QDoubleSpinBox(modalSec);
            dampSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            dampSpin->setDecimals(4);
            dampSpin->setRange(0.0, 2.0);
            dampSpin->setValue(row.value("modalDampingRatio").toDouble(0.02));
            dampSpin->setToolTip(QStringLiteral("各阶模态常数临界阻尼比 ζ（默认 0.02）"));
            const bool rayleigh = row.contains("rayleighMass") || row.contains("rayleighStiffness");
            std::array<QDoubleSpinBox*, 2> rayFields{};
            if (rayleigh) {
                dampSpin->hide();
                for (int i=0; i<2; ++i) {
                    auto* field = new QDoubleSpinBox(modalSec);
                    field->setButtonSymbols(QAbstractSpinBox::NoButtons);
                    field->setDecimals(12);
                    field->setRange(0.0, 1e12);
                    field->setKeyboardTracking(false);
                    field->setValue(row.value(i == 0 ? "rayleighMass" : "rayleighStiffness").toDouble());
                    modalSec->addRow(new PanelLabel(i == 0 ? QStringLiteral("质量系数 α (s⁻¹):") : QStringLiteral("刚度系数 β (s):")), field);
                    rayFields[i] = field;
                }
            } else {
                modalSec->addRow(new PanelLabel(QStringLiteral("模态阻尼比:")), dampSpin);
            }

            auto* quadChk = new QCheckBox(QStringLiteral("启用二阶惯性耦合"), modalSec);
            quadChk->setChecked(row.value("quadraticInvariants").toBool(false));
            quadChk->setToolTip(QStringLiteral("高速大变形旋转工况可开启完整二阶速度惯性耦合项 INVAR5 与 INVAR9"));
            modalSec->addRow(new PanelLabel(QStringLiteral("惯性耦合:")), quadChk);
            bodyLayout->addWidget(modalSec);

            auto* poseSec = new FoldSection(QStringLiteral("安装位姿与接口"), m_bodyContainer);
            auto makePoseRow = [&](const QJsonArray& arr, double lim, const QString& unitTip) {
                auto* w = new QWidget(poseSec);
                auto* h = new QHBoxLayout(w);
                h->setContentsMargins(0, 0, 0, 0);
                h->setSpacing(4);
                std::array<QDoubleSpinBox*, 3> sp{};
                for (int i = 0; i < 3; ++i) {
                    sp[i] = new QDoubleSpinBox(w);
                    sp[i]->setButtonSymbols(QAbstractSpinBox::NoButtons);
                    sp[i]->setDecimals(3);
                    sp[i]->setRange(-lim, lim);
                    sp[i]->setMinimumWidth(40);
                    sp[i]->setKeyboardTracking(false);
                    sp[i]->setValue(i < arr.size() ? arr[i].toDouble() : 0.0);
                    sp[i]->setToolTip(unitTip);
                    h->addWidget(sp[i]);
                }
                return std::make_pair(w, sp);
            };
            auto trRow = makePoseRow(row.value("referenceTranslationMm").toArray(), 1e8, QStringLiteral("MNF 原点在世界系下的平移偏移 X / Y / Z (mm)"));
            auto euRow = makePoseRow(row.value("referenceEuler321Deg").toArray(), 360.0, QStringLiteral("MNF 参考系欧拉角 Rx / Ry / Rz (°)"));
            poseSec->addRow(new PanelLabel(QStringLiteral("原点偏移:")), trRow.first);
            poseSec->addRow(new PanelLabel(QStringLiteral("欧拉角:")), euRow.first);

            auto* rebindBtn = new QPushButton(QStringLiteral("查看振型 / 调整接口…"), poseSec);
            rebindBtn->setToolTip(mnfTip);
            styleMotionSecondaryButton(rebindBtn);
            poseSec->addRow(rebindBtn);
            bodyLayout->addWidget(poseSec);

            const int bindId = m_entityId;
            auto refreshPreview = [this, bindId]() {
                ModelData::mModelData* liveMd = nullptr;
                if (auto* liveRec = currentSyncedRecord(&liveMd); liveRec && liveMd) {
                    if (!mMotionFlexBridge::previewMnfBodyMesh(liveMd, bindId, QStringLiteral("__flex_preview__")))
                        mMotionFlexBridge::clearFlexBodyPreview();
                    updateViewportReferenceHighlight(liveRec->extDoc.entity(QStringLiteral("importedMnfBodies"), bindId));
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                        if (vm->getPreRenderWidget())
                            vm->getPreRenderWidget()->updatePaint();
                }
            };

            auto commitMnfFields = [this, bindId, bodyCombo, enChk, dampSpin, rayFields, quadChk, trRow, euRow, refreshPreview](bool bodyChanged) {
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = currentSyncedRecord(&liveMd);
                if (!liveRec || !liveMd)
                    return;
                auto next = liveRec->extDoc.entity(QStringLiteral("importedMnfBodies"), bindId);
                if (next.isEmpty())
                    return;
                const int selBody = bodyCombo->currentData().isValid() ? bodyCombo->currentData().toInt() : -1;
                const bool enabledNow = enChk->isChecked();
                const std::array<double, 3> tr{trRow.second[0]->value(), trRow.second[1]->value(), trRow.second[2]->value()};
                const std::array<double, 3> eu{euRow.second[0]->value(), euRow.second[1]->value(), euRow.second[2]->value()};

                next["targetBodyId"] = selBody;
                next["enabled"] = enabledNow;
                next["useCustomModalDamping"] = true;
                if (rayFields[0]) {
                    next["rayleighMass"] = rayFields[0]->value();
                    next["rayleighStiffness"] = rayFields[1]->value();
                } else {
                    next["modalDampingRatio"] = dampSpin->value();
                }
                next["quadraticInvariants"] = quadChk->isChecked();
                next["referenceTranslationMm"] = QJsonArray{tr[0], tr[1], tr[2]};
                next["referenceEuler321Deg"] = QJsonArray{eu[0], eu[1], eu[2]};

                if (bodyChanged && selBody >= 0) {
                    MotionOcc::RigidFlexResult preview;
                    QString pErr;
                    const QString pPath = resolveMnfAssetOnDisk(*liveRec, next.value("mnfFile").toString());
                    if (MotionOcc::readMnfSelection(pPath, next, preview, pErr)) {
                        QJsonObject autoBind;
                        for (const auto& jv : liveRec->extDoc.collection("joints")) {
                            const auto j = jv.toObject();
                            if (j.value("actionBodyId").toInt(-1) != selBody && j.value("baseBodyId").toInt(-1) != selBody)
                                continue;
                            const int jid = j.value("id").toInt(-1);
                            const auto orig = j.value("origin").toObject();
                            try {
                                const auto match = MotionOcc::matchMnfInterfaceNodes(
                                    preview, tr, eu, {orig.value("x").toDouble(), orig.value("y").toDouble(), orig.value("z").toDouble()});
                                if (!match.candidates.empty())
                                    autoBind.insert(QString::number(jid), match.candidates.front().nodeId);
                            } catch (...) {}
                        }
                        next["jointBindings"] = autoBind;
                    }
                }

                upsertExtendedEntity(liveMd, *liveRec, QStringLiteral("importedMnfBodies"), next);
                if (enabledNow && selBody >= 0)
                    enforceBodyFlexMutualExclusion(liveMd, *liveRec, selBody, /*useImportedMnf=*/true, bindId);
                emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(QStringLiteral("importedMnfBodies"), bindId, false);
                emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd->getModelDataID());
                refreshPreview();
            };

            connect(bodyCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [commitMnfFields](int) { commitMnfFields(true); });
            connect(enChk, &QCheckBox::toggled, m_bodyContainer, [commitMnfFields](bool) { commitMnfFields(false); });
            for (auto* field : rayFields)
                if (field) connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), m_bodyContainer, [commitMnfFields](double) { commitMnfFields(false); });
            connect(dampSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), m_bodyContainer, [commitMnfFields](double) { commitMnfFields(false); });
            connect(quadChk, &QCheckBox::toggled, m_bodyContainer, [commitMnfFields](bool) { commitMnfFields(false); });
            for (int i = 0; i < 3; ++i) {
                connect(trRow.second[i], qOverload<double>(&QDoubleSpinBox::valueChanged), m_bodyContainer, [commitMnfFields](double) { commitMnfFields(false); });
                connect(euRow.second[i], qOverload<double>(&QDoubleSpinBox::valueChanged), m_bodyContainer, [commitMnfFields](double) { commitMnfFields(false); });
            }

            connect(rebindBtn, &QPushButton::clicked, m_bodyContainer, [this, bindId] {
                importAndBindMnfInteractive(this, QString(), bindId);
                openEditEntity(QStringLiteral("importedMnfBodies"), bindId);
            });

            refreshPreview();
            return;
        }

        using FieldReader = std::function<QJsonValue()>;
        auto readers = std::make_shared<QMap<QString, FieldReader>>();
        auto savedRow = std::make_shared<QJsonObject>(row);
        auto commitLive = std::make_shared<std::function<void()>>();

        const bool isHyd = isMultiphysicsCircuitCollection(m_collection);
        QPointer<QPushButton> mpLocateBtn;

        const auto addSec = [&](const QString& title) {
            auto* s = new FoldSection(title, m_bodyContainer);
            bodyLayout->addWidget(s);
            return s;
        };

        if (isHyd)
        {
            auto* locSec = addSec(QStringLiteral("回路联动"));
            auto* locateBtn = new QPushButton(QStringLiteral("在回路原理图中定位"), locSec);
            mpLocateBtn = locateBtn;
            styleMotionSecondaryButton(locateBtn);
            locSec->addRow(locateBtn);
            const QString colCopy = m_collection;
            const int idCopy = m_entityId;
            connect(locateBtn, &QPushButton::clicked, m_bodyContainer, [colCopy, idCopy] {
                MotionPanelHub::instance()->showMultiphysicsSchematic(true);
                MotionPanelHub::instance()->syncSchematicSelection(colCopy, idCopy, true);
            });
        }

        // 启用状态区（对象命名统一在模型树中管理，面板不再重复摆放名称输入行）
        if (row.contains("enabled"))
        {
            auto* baseSec = addSec(QStringLiteral("基本信息"));
            auto* enChk = new QCheckBox(QStringLiteral("参与求解计算"), baseSec);
            enChk->setChecked(row.value("enabled").toBool(true));
            baseSec->addRow(enChk);
            readers->insert("enabled", [enChk] { return enChk->isChecked(); });
            connect(enChk, &QCheckBox::toggled, m_bodyContainer, [commitLive](bool) {
                if (*commitLive)
                    (*commitLive)();
            });
        }

        const auto addCalcField = [&](FoldSection* target, const QString& key, const QString& label, const QString& unit = {}, bool positive = false) {
            const double val = row.value(key).toDouble(0.0);
            auto lastValid = std::make_shared<double>(val);
            auto* edit = new MxFunctions::mCalcLineEdit(
                QString::number(val, 'g', 15),
                positive ? MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive
                         : MxFunctions::mCalcLineEdit::CalcMode::Standard,
                target);
            edit->setObjectName(QStringLiteral("native_") + key);
            edit->setMinimumWidth(56);
            if (!unit.isEmpty())
                setMotionQuantityUnit(edit,unit);
            target->addRow(new PanelLabel(label), edit);
            readers->insert(key, [edit, lastValid, positive] {
                double n = 0.0;
                if (evalCalcLineEdit(edit, n, positive))
                {
                    *lastValid = n;
                    return QJsonValue(n);
                }
                edit->setExpression(QString::number(*lastValid, 'g', 12));
                return QJsonValue(*lastValid);
            });
            connect(edit, &QLineEdit::editingFinished, m_bodyContainer, [commitLive] {
                if (*commitLive)
                    (*commitLive)();
            });
            return edit;
        };

        const auto addRefCombo = [&](FoldSection* target, const QString& key, const QString& refCollection, const QString& label, const QString& emptyLabel = QStringLiteral("大地")) {
            auto* combo = new QComboBox(target);
            combo->setObjectName(QStringLiteral("native_") + key);
            combo->addItem(emptyLabel, -1);
            for (const auto& v : doc.collection(refCollection))
            {
                const auto o = v.toObject();
                combo->addItem(o.value("name").toString(), o.value("id").toInt());
            }
            const int curId = row.value(key).toInt(-1);
            int idx = combo->findData(curId);
            if (idx < 0 && curId >= 0)
            {
                combo->addItem(QStringLiteral("缺失引用"), curId);
                idx = combo->count() - 1;
            }
            combo->setCurrentIndex(std::max(0, idx));
            target->addRow(new PanelLabel(label), combo);
            readers->insert(key, [combo] { return combo->currentData().toInt(); });
            connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [commitLive](int) {
                if (*commitLive)
                    (*commitLive)();
            });
            return combo;
        };

        const auto addEnumCombo = [&](FoldSection* target, const QString& key, const QString& label) {
            auto* combo = new QComboBox(target);
            combo->setObjectName(QStringLiteral("native_") + key);
            for (const auto& opt : enumChoicesForKey(key))
                combo->addItem(extendedEnumLabel(opt), opt);
            const QString cur = row.value(key).toString();
            int idx = combo->findData(cur);
            if (idx < 0 && !cur.isEmpty())
            {
                combo->addItem(extendedEnumLabel(cur), cur);
                idx = combo->count() - 1;
            }
            combo->setCurrentIndex(std::max(0, idx));
            target->addRow(new PanelLabel(label), combo);
            readers->insert(key, [combo] { return combo->currentData().toString(); });
            connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [commitLive](int) {
                if (*commitLive)
                    (*commitLive)();
            });
            return combo;
        };

        const auto addSubTypeCombo = [&](FoldSection* target, const QString& key, const QString& label) {
            auto* combo = new QComboBox(target);
            combo->setObjectName(QStringLiteral("native_") + key);
            for (const auto& opt : enumChoicesForKey(key))
                combo->addItem(extendedEnumLabel(opt), opt);
            const QString cur = row.value(key).toString();
            int idx = combo->findData(cur);
            if (idx < 0 && !cur.isEmpty())
            {
                combo->addItem(extendedEnumLabel(cur), cur);
                idx = combo->count() - 1;
            }
            combo->setCurrentIndex(std::max(0, idx));
            target->addRow(new PanelLabel(label), combo);

            const QString colSwitch = m_collection;
            const int eidSwitch = m_entityId;
            QPointer<MotionExtendedEntityPanel> selfGuard(this);
            connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer,
                    [selfGuard, combo, key, colSwitch, eidSwitch, commitLive](int) {
                if (!selfGuard)
                    return;
                const QString newSubType = combo->currentData().toString();
                if (newSubType.isEmpty())
                    return;
                if (*commitLive)
                    (*commitLive)();
                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = currentSyncedRecord(&liveMd);
                if (!liveRec)
                    return;
                QJsonObject next = liveRec->extDoc.entity(colSwitch, eidSwitch);
                if (next.isEmpty() || next.value(key).toString() == newSubType)
                    return;
                next.insert(key, newSubType);
                const QJsonObject defObj = createDefaultExtendedEntity(liveRec->extDoc, colSwitch, newSubType);
                for (auto it = defObj.begin(); it != defObj.end(); ++it)
                {
                    if (it.key() == QLatin1String("id") || it.key() == QLatin1String("name"))
                        continue;
                    if (!next.contains(it.key()))
                        next.insert(it.key(), it.value());
                }
                if (colSwitch == QLatin1String("bodyDrives"))
                {
                    QJsonObject chMap = next.value(QStringLiteral("channels")).toObject();
                    const QJsonObject defCh = defObj.value(QStringLiteral("channels")).toObject();
                    for (auto cit = defCh.begin(); cit != defCh.end(); ++cit)
                    {
                        if (!chMap.contains(cit.key()))
                            chMap.insert(cit.key(), cit.value());
                    }
                    next.insert(QStringLiteral("channels"), chMap);
                }
                upsertExtendedEntity(liveMd, *liveRec, colSwitch, next);
                emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(colSwitch, eidSwitch, false);
                emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
                QTimer::singleShot(0, selfGuard.data(), [selfGuard, colSwitch, eidSwitch] {
                    if (selfGuard && selfGuard->isEditing()
                        && selfGuard->m_collection == colSwitch && selfGuard->m_entityId == eidSwitch)
                    {
                        selfGuard->openEditEntity(colSwitch, eidSwitch);
                    }
                });
            });
            return combo;
        };

        const auto addPointPicker = [&](FoldSection* target, const QString& key, const QString& title) {
            auto* picker = new MechMainWindow::mPointPickerWidget(title, QStringLiteral("点拾取"), target);
            MechMainWindow::installSafePointPickerCalculator(picker);
            picker->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
            picker->pickController()->setDefultTip(QStringLiteral("选择"), title);
            picker->setCoordinate(readVec3Json(row.value(key)));
            m_pointPickers.append(picker);
            target->addRow(picker);
            readers->insert(key, [picker] {
                const QVector3D c = picker->coordinate();
                return makeVecJson(c.x(), c.y(), c.z());
            });
            connect(picker, &MechMainWindow::mPointPickerWidget::coordinateChanged, m_bodyContainer, [commitLive] {
                if (*commitLive)
                    (*commitLive)();
            });
            return picker;
        };

        const auto addDirPicker = [&](FoldSection* target, const QString& key, const QString& title) {
            auto* dirW = new MechMainWindow::mDirectionSelectorWidget(title, false, QString(), false, QString(), false, target);
            const QVector3D initDir = readVec3Json(row.value(key), QVector3D(0, 0, 1));
            dirW->setDirectionMode(MechMainWindow::mDirectionSelectorWidget::DirectInput);
            dirW->setDirection(initDir);
            m_dirPickers.append(dirW);
            target->addRow(dirW);
            connect(dirW, &MechMainWindow::mDirectionSelectorWidget::layoutRefreshRequested, target, &FoldSection::refreshLayout);
            readers->insert(key, [dirW, initDir] {
                const QVariant v = dirW->getDirection();
                const QVector3D d = v.isValid() ? v.value<QVector3D>() : initDir;
                return makeVecJson(d.x(), d.y(), d.z());
            });
            connect(dirW, &MechMainWindow::mDirectionSelectorWidget::directionChanged, m_bodyContainer, [commitLive] {
                if (*commitLive)
                    (*commitLive)();
            });
            return dirW;
        };

        const auto scenarios = doc.collection("scenarios");
        const double durationSec = scenarios.isEmpty() ? 5.0 : scenarios.first().toObject().value("endTime").toDouble(5.0);

        const auto addExprTableRow = [&](FoldSection* target, const QString& exprKey, const QString& txKey, const QString& tyKey,
                                         const QString& labelText, const QString& unitStr, const QString& defExpr, PanelLabel** outLabel = nullptr,
                                         std::function<void(const QString&)>* switchMode = nullptr) {
            auto txArr = std::make_shared<QJsonArray>(row.value(txKey).toArray());
            auto tyArr = std::make_shared<QJsonArray>(row.value(tyKey).toArray());
            auto unitHolder = std::make_shared<QString>(unitStr);

            auto* wrap = new QWidget(target);
            auto* h = new QHBoxLayout(wrap);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(MxFunctions::UiMetrics::choiceGap());
            const bool optional = switchMode != nullptr;
            auto* edit = new CommandEdit(row.value(exprKey).toString(defExpr),unitHolder,false,wrap,optional);
            if(optional)edit->setObjectName("mxActuatorCommand");
            if (!unitStr.isEmpty())
                edit->setUnit(unitStr);
            auto* fnBtn = new QToolButton(wrap);
            fnBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/homepage/hanshu3x.png")));
            fnBtn->setToolTip(QStringLiteral("编辑时间函数与采样表…"));
            const int hCtrl = MxFunctions::UiMetrics::controlHeight();
            fnBtn->setFixedSize(hCtrl, hCtrl);
            h->addWidget(edit, 1);
            h->addWidget(fnBtn);
            auto* lbl = new PanelLabel(labelText);
            if (outLabel)
                *outLabel = lbl;
            target->addRow(lbl, wrap);

            const auto syncState = [edit, txArr, unitHolder, optional] {
                edit->setReadOnly(!txArr->isEmpty());
                // 采样表优先，保留备用表达式，输入框只显示当前实际生效的来源。
                if(optional) edit->setText(txArr->isEmpty()?edit->storedText():QString());
                edit->setUnit(*unitHolder);
                if (optional)
                    edit->setPlaceholderText(!txArr->isEmpty() ? QStringLiteral("采样表（%1 点）").arg(txArr->size())
                        : *unitHolder == "mm" ? QStringLiteral("默认初始行程") : QStringLiteral("默认 0"));
                edit->setToolTip(!txArr->isEmpty()
                    ? QStringLiteral("当前启用采样表（%1 点）").arg(txArr->size())
                    : QStringLiteral("输入常量或函数，点击右侧按钮选择模型变量及试算。"));
            };
            syncState();

            if (switchMode) {
                // 求解只读当前模式的顶层字段，其他模式的输入随工程保留，切回时再恢复。
                *switchMode = [savedRow, edit, txArr, tyArr, exprKey, txKey, tyKey, syncState](const QString& mode) {
                    const auto previous = savedRow->value("controlMode").toString("PositionServo");
                    if (mode == previous) {
                        syncState();
                        return;
                    }
                    auto drafts = savedRow->value("commandDraftsByMode").toObject();
                    if (!edit->storedText().isEmpty() || !txArr->isEmpty() || !tyArr->isEmpty())
                        drafts.insert(previous, QJsonObject{{exprKey, edit->storedText()}, {txKey, *txArr}, {tyKey, *tyArr}});
                    else
                        drafts.remove(previous);
                    const auto incoming = drafts.take(mode).toObject();
                    if (drafts.isEmpty()) savedRow->remove("commandDraftsByMode");
                    else savedRow->insert("commandDraftsByMode", drafts);
                    edit->setExpression(incoming.value(exprKey).toString());
                    *txArr = incoming.value(txKey).toArray();
                    *tyArr = incoming.value(tyKey).toArray();
                    syncState();
                };
            }

            connect(edit, &QLineEdit::editingFinished, m_bodyContainer, [commitLive] {
                if (*commitLive)
                    (*commitLive)();
            });
            connect(fnBtn, &QToolButton::clicked, m_bodyContainer, [this, edit, txArr, tyArr, unitHolder, durationSec, syncState, commitLive, optional] {
                QString expr = optional && !txArr->isEmpty()?edit->storedText():edit->text();
                QJsonArray tx = *txArr, ty = *tyArr;
                if (!editCommandDialog(this, expr, tx, ty, *unitHolder, durationSec, false, optional))
                    return;
                edit->setExpression(expr);
                *txArr = tx;
                *tyArr = ty;
                syncState();
                if (*commitLive)
                    (*commitLive)();
            });
            readers->insert(exprKey, [edit] { return edit->storedText(); });
            readers->insert(txKey, [txArr] { return *txArr; });
            readers->insert(tyKey, [tyArr] { return *tyArr; });
            return std::make_pair(wrap, unitHolder);
        };

        // ---- 按扩展集合类型构建专属分组 ----
        if (m_collection == QLatin1String("bodyDrives"))
        {
            const QString mode = row.value("bodyDriveMode").toString("LinearPosition");
            const bool pose = (mode == QLatin1String("Pose"));
            const bool speed = mode.endsWith(QLatin1String("Speed"));

            auto* typeSec = addSec(QStringLiteral("驱动类型与目标"));
            addSubTypeCombo(typeSec, QStringLiteral("bodyDriveMode"), QStringLiteral("驱动类型:"));
            addRefCombo(typeSec, QStringLiteral("targetBodyId"), QStringLiteral("bodies"), QStringLiteral("被驱动体(1):"), QStringLiteral("请选择运动体"));
            addRefCombo(typeSec, QStringLiteral("referenceBodyId"), QStringLiteral("bodies"), QStringLiteral("参考体(2):"), QStringLiteral("大地"));

            auto* coordSec = addSec(QStringLiteral("坐标系与作用轴"));
            addPointPicker(coordSec, QStringLiteral("origin"), QStringLiteral("作用原点 (mm)"));
            if (pose)
            {
                const QVector3D ang = readVec3Json(row.value("frameAngles"));
                auto* ax = new MxFunctions::mCalcLineEdit(QString::number(ang.x(), 'g', 12), MxFunctions::mCalcLineEdit::CalcMode::Standard, coordSec);
                auto* ay = new MxFunctions::mCalcLineEdit(QString::number(ang.y(), 'g', 12), MxFunctions::mCalcLineEdit::CalcMode::Standard, coordSec);
                auto* az = new MxFunctions::mCalcLineEdit(QString::number(ang.z(), 'g', 12), MxFunctions::mCalcLineEdit::CalcMode::Standard, coordSec);
                setMotionQuantityUnit(ax,QStringLiteral("°"));
                setMotionQuantityUnit(ay,QStringLiteral("°"));
                setMotionQuantityUnit(az,QStringLiteral("°"));
                coordSec->addRow(new PanelLabel(QStringLiteral("初始转角 A:")), ax);
                coordSec->addRow(new PanelLabel(QStringLiteral("初始转角 B:")), ay);
                coordSec->addRow(new PanelLabel(QStringLiteral("初始转角 C:")), az);
                readers->insert("frameAngles", [ax, ay, az] {
                    double vx = 0.0, vy = 0.0, vz = 0.0;
                    evalCalcLineEdit(ax, vx);
                    evalCalcLineEdit(ay, vy);
                    evalCalcLineEdit(az, vz);
                    return makeVecJson(vx, vy, vz);
                });
                for (auto* angleEdit : {ax, ay, az})
                {
                    connect(angleEdit, &QLineEdit::editingFinished, m_bodyContainer, [commitLive] {
                        if (*commitLive)
                            (*commitLive)();
                    });
                }
            }
            else
            {
                addDirPicker(coordSec, QStringLiteral("axis"), QStringLiteral("驱动轴方向"));
                auto* guideChk = new QCheckBox(QStringLiteral("锁定正交自由度"), coordSec);
                guideChk->setChecked(row.value("guide").toBool(true));
                coordSec->addRow(guideChk);
                readers->insert("guide", [guideChk] { return guideChk->isChecked(); });
                connect(guideChk, &QCheckBox::toggled, m_bodyContainer, [commitLive](bool) {
                    if (*commitLive)
                        (*commitLive)();
                });
            }

            auto* excSec = addSec(pose ? QStringLiteral("六自由度位姿激励") : QStringLiteral("单轴驱动激励"));
            const auto storedChannels = row.value("channels").toObject();
            auto chanReaders = std::make_shared<QMap<QString, FieldReader>>();
            const QString axes = pose ? QStringLiteral("XYZABC") : QStringLiteral("X");
            for (int i = 0; i < axes.size(); ++i)
            {
                const QString chKey(axes[i]);
                const bool angular = mode.startsWith(QLatin1String("Rotation")) || (pose && i >= 3);
                const QString unit = (angular ? QStringLiteral("°") : QStringLiteral("mm")) + (speed ? QStringLiteral("/s") : QString());
                auto chObj = std::make_shared<QJsonObject>(storedChannels.value(chKey).toObject());
                auto* w = new QWidget(excSec);
                auto* h = new QHBoxLayout(w);
                h->setContentsMargins(0, 0, 0, 0);
                h->setSpacing(MxFunctions::UiMetrics::choiceGap());
                auto* exprEdit = new CommandEdit(chObj->value("expression").toString("0"),std::make_shared<QString>(unit),true,w);
                exprEdit->setUnit(unit);
                auto* fnBtn = new QToolButton(w);
                fnBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/homepage/hanshu3x.png")));
                const int hCtrl = MxFunctions::UiMetrics::controlHeight();
                fnBtn->setFixedSize(hCtrl, hCtrl);
                h->addWidget(exprEdit, 1);
                h->addWidget(fnBtn);
                excSec->addRow(new PanelLabel(QStringLiteral("%1:").arg(pose ? chKey : extendedEnumLabel(mode))), w);

                const auto syncCh = [exprEdit, chObj] {
                    exprEdit->setReadOnly(!chObj->value("driveTableX").toArray().isEmpty());
                };
                syncCh();
                connect(exprEdit, &QLineEdit::editingFinished, m_bodyContainer, [commitLive] {
                    if (*commitLive)
                        (*commitLive)();
                });
                connect(fnBtn, &QToolButton::clicked, m_bodyContainer, [this, exprEdit, chObj, unit, durationSec, syncCh, commitLive] {
                    QString expr = exprEdit->text();
                    QJsonArray tx = chObj->value("driveTableX").toArray();
                    QJsonArray ty = chObj->value("driveTableY").toArray();
                    if (!editExpressionAndTableDialog(this, expr, tx, ty, unit, durationSec,true))
                        return;
                    exprEdit->setExpression(expr);
                    chObj->insert("expression", expr);
                    chObj->insert("driveTableX", tx);
                    chObj->insert("driveTableY", ty);
                    syncCh();
                    if (*commitLive)
                        (*commitLive)();
                });
                chanReaders->insert(chKey, [exprEdit, chObj] {
                    auto out = *chObj;
                    out.insert("expression", exprEdit->storedText());
                    return out;
                });
            }
            readers->insert("channels", [chanReaders] {
                QJsonObject out;
                for (auto it = chanReaders->begin(); it != chanReaders->end(); ++it)
                    out.insert(it.key(), it.value()());
                return out;
            });
        }
        else if (m_collection == QLatin1String("softStops"))
        {
            auto* actSec = addSec(QStringLiteral("动作端 (I) 与基本端 (J)"));
            addRefCombo(actSec, QStringLiteral("bodyIId"), QStringLiteral("bodies"), QStringLiteral("动作体(1):"));
            addPointPicker(actSec, QStringLiteral("localI"), QStringLiteral("动作点坐标 (mm)"));
            addRefCombo(actSec, QStringLiteral("bodyJId"), QStringLiteral("bodies"), QStringLiteral("基本体(2):"));
            addPointPicker(actSec, QStringLiteral("localJ"), QStringLiteral("基本点坐标 (mm)"));

            auto* dirModeCombo = new QComboBox(actSec);
            dirModeCombo->addItem(QStringLiteral("全局固定方向"), 1);
            dirModeCombo->addItem(QStringLiteral("随运动体(1)转动"), 2);
            dirModeCombo->addItem(QStringLiteral("随运动体(2)转动"), 3);
            dirModeCombo->setCurrentIndex(std::max(0, dirModeCombo->findData(row.value("directionMode").toInt(1))));
            actSec->addRow(new PanelLabel(QStringLiteral("方向参考系:")), dirModeCombo);
            readers->insert("directionMode", [dirModeCombo] { return dirModeCombo->currentData().toInt(); });
            connect(dirModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [commitLive](int) {
                if (*commitLive)
                    (*commitLive)();
            });
            addDirPicker(actSec, QStringLiteral("direction"), QStringLiteral("止挡投影方向"));

            auto* paramSec = addSec(QStringLiteral("单边止挡刚度与阻尼"));
            auto* sideCombo = new QComboBox(paramSec);
            sideCombo->addItem(QStringLiteral("正向止挡"), 1);
            sideCombo->addItem(QStringLiteral("反向止挡"), -1);
            sideCombo->setCurrentIndex(std::max(0, sideCombo->findData(row.value("side").toInt(1))));
            paramSec->addRow(new PanelLabel(QStringLiteral("止挡方向侧:")), sideCombo);
            readers->insert("side", [sideCombo] { return sideCombo->currentData().toInt(); });
            connect(sideCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [commitLive](int) {
                if (*commitLive)
                    (*commitLive)();
            });

            addCalcField(paramSec, QStringLiteral("stopPosition"), QStringLiteral("触发位置:"), QStringLiteral("mm"));
            addCalcField(paramSec, QStringLiteral("stiffness"), QStringLiteral("接触刚度:"), QStringLiteral("N/mmⁿ"), true);
            addCalcField(paramSec, QStringLiteral("exponent"), QStringLiteral("非线性指数:"), QString(), true);
            addCalcField(paramSec, QStringLiteral("damping"), QStringLiteral("阻尼系数:"), QStringLiteral("N·s/mm"));
            addCalcField(paramSec, QStringLiteral("dampingDepth"), QStringLiteral("过渡深度:"), QStringLiteral("mm"), true);
        }
        else if (m_collection == QLatin1String("hydraulicCylinders"))
        {
            auto* mountSec = addSec(QStringLiteral("安装连接"));
            auto* mountCombo = addEnumCombo(mountSec, QStringLiteral("mountMode"), QStringLiteral("连接方式:"));
            auto* targetJointCombo = addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联移动副:"), QStringLiteral("未选择"));
            auto* bodyICombo = addRefCombo(mountSec, QStringLiteral("bodyIId"), QStringLiteral("bodies"), QStringLiteral("活塞杆体(1):"));
            auto* localIPicker = addPointPicker(mountSec, QStringLiteral("localI"), QStringLiteral("活塞杆端铰点 (mm)"));
            auto* bodyJCombo = addRefCombo(mountSec, QStringLiteral("bodyJId"), QStringLiteral("bodies"), QStringLiteral("缸筒体(2):"));
            auto* localJPicker = addPointPicker(mountSec, QStringLiteral("localJ"), QStringLiteral("缸筒底座铰点 (mm)"));

            auto* extension = addEnumCombo(mountSec,"extensionDirection","伸出方向:");
            const auto syncMount = [mountCombo, targetJointCombo, bodyICombo, localIPicker, bodyJCombo, localJPicker, mountSec, extension] {
                const bool byJoint = mountCombo->currentData().toString() == QLatin1String("Joint");
                mountSec->setRowVisible(targetJointCombo, byJoint);
                mountSec->setRowVisible(extension,byJoint);
                const bool against=extension->currentData()=="AgainstAxis";
                mountCombo->setToolTip(byJoint?"伸出方向相对于关联移动副的正轴。":"从底座端指向杆端，两点间距增大为伸出。");
                extension->setToolTip(against?"杆伸出时行程增加，沿副轴位移减少。":"杆伸出时行程与沿副轴位移同时增加。");
                mountSec->setRowVisible(bodyICombo, !byJoint);
                mountSec->setRowVisible(localIPicker, !byJoint);
                mountSec->setRowVisible(bodyJCombo, !byJoint);
                mountSec->setRowVisible(localJPicker, !byJoint);
            };
            connect(mountCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, syncMount);
            connect(extension,qOverload<int>(&QComboBox::currentIndexChanged),m_bodyContainer,syncMount);
            syncMount();

            auto* geomSec = addSec(QStringLiteral("缸体几何与阻尼"));
            addCalcField(geomSec, QStringLiteral("pistonDiameter"), QStringLiteral("缸径:"), QStringLiteral("mm"), true);
            addCalcField(geomSec, QStringLiteral("rodDiameter"), QStringLiteral("杆径:"), QStringLiteral("mm"));
            addCalcField(geomSec, QStringLiteral("stroke"), QStringLiteral("总行程:"), QStringLiteral("mm"), true);
            addCalcField(geomSec, QStringLiteral("initialStroke"), QStringLiteral("初始行程:"), QStringLiteral("mm"));
            addCalcField(geomSec, QStringLiteral("deadVolumeA"), QStringLiteral("A腔死容积:"), QStringLiteral("mm³"), true);
            addCalcField(geomSec, QStringLiteral("deadVolumeB"), QStringLiteral("B腔死容积:"), QStringLiteral("mm³"), true);
            addCalcField(geomSec, QStringLiteral("viscousFriction"), QStringLiteral("黏性摩擦:"), QStringLiteral("N·s/mm"));
            addCalcField(geomSec, QStringLiteral("internalLeakage"), QStringLiteral("内泄漏系数:"), QStringLiteral("L/min/MPa"));

            auto* ctrlSec = addSec(QStringLiteral("供油与回路控制"));
            auto* smCombo = addEnumCombo(ctrlSec, QStringLiteral("supplyMode"), QStringLiteral("供油模式:"));
            auto* portACombo = addRefCombo(ctrlSec, QStringLiteral("portANodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("A口节点:"), QStringLiteral("未连接"));
            auto* portBCombo = addRefCombo(ctrlSec, QStringLiteral("portBNodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("B口节点:"), QStringLiteral("未连接"));

            auto* qNomEdit = addCalcField(ctrlSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
            auto* dpNomEdit = addCalcField(ctrlSec, QStringLiteral("ratedPressureDrop"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
            PanelLabel* cmdLbl = nullptr;
            auto cmdRow = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                          QStringLiteral("阀芯指令:"), QString(), QStringLiteral("0"), &cmdLbl);
            const auto syncSupply = [=] {
                const QString m = smCombo->currentData().toString();
                const bool extCircuit = (m == QLatin1String("ExternalCircuit"));
                ctrlSec->setRowVisible(portACombo, extCircuit);
                ctrlSec->setRowVisible(portBCombo, extCircuit);
                ctrlSec->setRowEnabled(cmdRow.first, m != QLatin1String("ClosedPort") && !extCircuit);
                ctrlSec->setRowEnabled(qNomEdit, m == QLatin1String("DirectionalValve"));
                ctrlSec->setRowEnabled(dpNomEdit, m == QLatin1String("DirectionalValve"));
                cmdLbl->setText(m == QLatin1String("FlowCommand") ? QStringLiteral("供油流量:") : QStringLiteral("阀芯指令:"));
                *cmdRow.second = m == QLatin1String("FlowCommand") ? QStringLiteral("L/min") : QString();
                if (auto* calc = cmdRow.first->findChild<MxFunctions::mCalcLineEdit*>())
                    calc->setUnit(*cmdRow.second);
                ctrlSec->refreshLayout();
            };
            connect(smCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, syncSupply);
            syncSupply();

            auto* initSec = addSec(QStringLiteral("初始腔压"));
            addCalcField(initSec, QStringLiteral("initialPressureA"), QStringLiteral("A腔初压:"), QStringLiteral("MPa"));
            addCalcField(initSec, QStringLiteral("initialPressureB"), QStringLiteral("B腔初压:"), QStringLiteral("MPa"));
        }
        else if (m_collection == QLatin1String("hydraulicMotors"))
        {
            auto* mountSec = addSec(QStringLiteral("安装与排量特性"));
            addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联旋转副:"), QStringLiteral("未选择"));
            addCalcField(mountSec, QStringLiteral("displacementCcRev"), QStringLiteral("排量:"), QStringLiteral("mL/r"), true);
            addCalcField(mountSec, QStringLiteral("mechanicalEfficiency"), QStringLiteral("机械效率:"), QString(), true);
            addCalcField(mountSec, QStringLiteral("chamberVolumeA"), QStringLiteral("A口容腔:"), QStringLiteral("mm³"), true);
            addCalcField(mountSec, QStringLiteral("chamberVolumeB"), QStringLiteral("B口容腔:"), QStringLiteral("mm³"), true);
            addCalcField(mountSec, QStringLiteral("viscousDamping"), QStringLiteral("黏性阻尼:"), QStringLiteral("N·mm·s/rad"));
            addCalcField(mountSec, QStringLiteral("internalLeakage"), QStringLiteral("内泄漏系数:"), QStringLiteral("L/min/MPa"));

            auto* ctrlSec = addSec(QStringLiteral("供油与控制"));
            auto* smCombo = addEnumCombo(ctrlSec, QStringLiteral("supplyMode"), QStringLiteral("供油模式:"));
            auto* portACombo = addRefCombo(ctrlSec, QStringLiteral("portANodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("A口节点:"), QStringLiteral("未连接"));
            auto* portBCombo = addRefCombo(ctrlSec, QStringLiteral("portBNodeId"), QStringLiteral("hydraulicNodes"), QStringLiteral("B口节点:"), QStringLiteral("未连接"));
            auto* qNomEdit = addCalcField(ctrlSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
            auto* dpNomEdit = addCalcField(ctrlSec, QStringLiteral("ratedPressureDrop"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
            PanelLabel* cmdLbl = nullptr;
            auto cmdRow = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                          QStringLiteral("阀芯指令:"), QString(), QStringLiteral("0"), &cmdLbl);
            const auto syncSupply = [=] {
                const QString m = smCombo->currentData().toString();
                const bool extCircuit = (m == QLatin1String("ExternalCircuit"));
                ctrlSec->setRowVisible(portACombo, extCircuit);
                ctrlSec->setRowVisible(portBCombo, extCircuit);
                ctrlSec->setRowEnabled(cmdRow.first, m != QLatin1String("ClosedPort") && !extCircuit);
                ctrlSec->setRowEnabled(qNomEdit, m == QLatin1String("DirectionalValve"));
                ctrlSec->setRowEnabled(dpNomEdit, m == QLatin1String("DirectionalValve"));
                cmdLbl->setText(m == QLatin1String("FlowCommand") ? QStringLiteral("供油流量:") : QStringLiteral("阀芯指令:"));
                *cmdRow.second = m == QLatin1String("FlowCommand") ? QStringLiteral("L/min") : QString();
                if (auto* calc = cmdRow.first->findChild<MxFunctions::mCalcLineEdit*>())
                    calc->setUnit(*cmdRow.second);
                ctrlSec->refreshLayout();
            };
            connect(smCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, syncSupply);
            syncSupply();

            auto* initSec = addSec(QStringLiteral("初始腔压"));
            addCalcField(initSec, QStringLiteral("initialPressureA"), QStringLiteral("A口初压:"), QStringLiteral("MPa"));
            addCalcField(initSec, QStringLiteral("initialPressureB"), QStringLiteral("B口初压:"), QStringLiteral("MPa"));
        }
        else if (m_collection == QLatin1String("hydraulicNodes"))
        {
            const QString ntype = row.value("nodeType").toString("Chamber");
            auto* paramSec = addSec(QStringLiteral("液压节点参数"));
            addSubTypeCombo(paramSec, QStringLiteral("nodeType"), QStringLiteral("节点类型:"));
            if (ntype == QLatin1String("Tank"))
                addCalcField(paramSec, QStringLiteral("pressureMPa"), QStringLiteral("回油压力:"), QStringLiteral("MPa"));
            else if (ntype == QLatin1String("PressureSource"))
            {
                addCalcField(paramSec, QStringLiteral("pressureMPa"), QStringLiteral("基准压力:"), QStringLiteral("MPa"));
                addExprTableRow(paramSec, QStringLiteral("pressureExpression"), QStringLiteral("pressureTableX"), QStringLiteral("pressureTableY"),
                                QStringLiteral("压力函数:"), QStringLiteral("MPa"), QString::number(row.value("pressureMPa").toDouble(21.0), 'g', 12));
            }
            else
            {
                addCalcField(paramSec, QStringLiteral("volumeMl"), QStringLiteral("控制容积:"), QStringLiteral("mL"), true);
                addCalcField(paramSec, QStringLiteral("initialPressureMPa"), QStringLiteral("初始压力:"), QStringLiteral("MPa"));
            }
        }
        else if (m_collection == QLatin1String("hydraulicComponents"))
        {
            const QString ctype = row.value("componentType").toString("ReliefValve");
            auto* portSec = addSec(QStringLiteral("端口拓扑连接"));
            addSubTypeCombo(portSec, QStringLiteral("componentType"), QStringLiteral("元件类型:"));

            const auto bindHydNode = [&](const QString& key, const QString& title) {
                addRefCombo(portSec, key, QStringLiteral("hydraulicNodes"), title, QStringLiteral("未连接"));
            };
            if (ctype == QLatin1String("Pump"))
            {
                bindHydNode(QStringLiteral("suctionNodeId"), QStringLiteral("吸油口节点:"));
                bindHydNode(QStringLiteral("deliveryNodeId"), QStringLiteral("压油口节点:"));
            }
            else if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
            {
                bindHydNode(QStringLiteral("portPNodeId"), QStringLiteral("供油口 P:"));
                bindHydNode(QStringLiteral("portTNodeId"), QStringLiteral("回油口 T:"));
                bindHydNode(QStringLiteral("portANodeId"), QStringLiteral("工作口 A:"));
                bindHydNode(QStringLiteral("portBNodeId"), QStringLiteral("工作口 B:"));
            }
            else if (ctype == QLatin1String("Accumulator"))
            {
                bindHydNode(QStringLiteral("targetNodeId"), QStringLiteral("容腔节点:"));
            }
            else if (ctype == QLatin1String("PortConnection"))
            {
                bindHydNode(QStringLiteral("targetNodeId"), QStringLiteral("回路节点:"));
                auto* atCombo = addEnumCombo(portSec, QStringLiteral("actuatorType"), QStringLiteral("执行器类型:"));
                auto* actCombo = new QComboBox(portSec);
                const auto rebuildActs = [actCombo](const QString& atype, int curActId) {
                    const QSignalBlocker b(actCombo);
                    actCombo->clear();
                    actCombo->addItem(QStringLiteral("未选择"), -1);
                    ModelData::mModelData* liveMd = nullptr;
                    if (auto* liveRec = currentSyncedRecord(&liveMd))
                    {
                        const QString tcol = atype == QLatin1String("Motor") ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders");
                        for (const auto& v : liveRec->extDoc.collection(tcol))
                        {
                            const auto o = v.toObject();
                            actCombo->addItem(o.value("name").toString(), o.value("id").toInt());
                        }
                    }
                    const int idx = actCombo->findData(curActId);
                    actCombo->setCurrentIndex(idx >= 0 ? idx : (actCombo->count() > 1 ? 1 : 0));
                };
                rebuildActs(row.value("actuatorType").toString("Cylinder"), row.value("actuatorId").toInt(-1));
                portSec->addRow(new PanelLabel(QStringLiteral("目标执行器:")), actCombo);
                readers->insert("actuatorId", [actCombo] { return actCombo->currentData().toInt(); });
                connect(actCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [commitLive](int) {
                    if (*commitLive)
                        (*commitLive)();
                });
                connect(atCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [atCombo, rebuildActs, commitLive] {
                    rebuildActs(atCombo->currentData().toString(), -1);
                    if (*commitLive)
                        (*commitLive)();
                });
                addEnumCombo(portSec, QStringLiteral("actuatorPort"), QStringLiteral("连接油口:"));
            }
            else
            {
                bindHydNode(QStringLiteral("inletNodeId"), QStringLiteral("入口节点:"));
                bindHydNode(QStringLiteral("outletNodeId"), QStringLiteral("出口节点:"));
            }

            auto* propSec = addSec(QStringLiteral("元件特性参数"));
            if (ctype == QLatin1String("Pump"))
            {
                addCalcField(propSec, QStringLiteral("displacementCcRev"), QStringLiteral("排量:"), QStringLiteral("mL/r"), true);
                addExprTableRow(propSec, QStringLiteral("speedExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("驱动转速:"), QStringLiteral("rpm"), QStringLiteral("1500"));
                addCalcField(propSec, QStringLiteral("volumetricEfficiency"), QStringLiteral("容积效率:"), QString(), true);
                addCalcField(propSec, QStringLiteral("mechanicalEfficiency"), QStringLiteral("机械效率:"), QString(), true);
                addCalcField(propSec, QStringLiteral("ratedPressureMPa"), QStringLiteral("额定压力:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("FlowSource"))
            {
                addExprTableRow(propSec, QStringLiteral("flowExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("输出流量:"), QStringLiteral("L/min"), QStringLiteral("20"));
            }
            else if (ctype == QLatin1String("DirectionalValve") || ctype == QLatin1String("ServoValve"))
            {
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
                addEnumCombo(propSec, QStringLiteral("centerMode"), QStringLiteral("中位机能:"));
                if (ctype == QLatin1String("ServoValve"))
                    addCalcField(propSec, QStringLiteral("responseTimeMs"), QStringLiteral("时间常数:"), QStringLiteral("ms"));
                addCalcField(propSec, QStringLiteral("underlap"), QStringLiteral("负遮盖比:"));
                addExprTableRow(propSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("阀芯指令:"), QString(), QStringLiteral("0"));
            }
            else if (ctype == QLatin1String("ReliefValve"))
            {
                addCalcField(propSec, QStringLiteral("crackingPressureMPa"), QStringLiteral("开启压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("pressureOverrideMPa"), QStringLiteral("超调压差:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
            }
            else if (ctype == QLatin1String("PressureReducingValve"))
            {
                addCalcField(propSec, QStringLiteral("regulatedPressureMPa"), QStringLiteral("出口压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("pressureBandMPa"), QStringLiteral("调节带宽:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压差:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("SequenceValve"))
            {
                addCalcField(propSec, QStringLiteral("sequencePressureMPa"), QStringLiteral("开启压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("pressureBandMPa"), QStringLiteral("过渡带宽:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压差:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("CheckValve"))
            {
                addCalcField(propSec, QStringLiteral("crackingPressureMPa"), QStringLiteral("开启压差:"), QStringLiteral("MPa"));
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压降:"), QStringLiteral("MPa"), true);
            }
            else if (ctype == QLatin1String("ThrottleValve"))
            {
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("ratedPressureDropMPa"), QStringLiteral("额定压差:"), QStringLiteral("MPa"), true);
                addExprTableRow(propSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                QStringLiteral("节流开度:"), QString(), QStringLiteral("1"));
            }
            else if (ctype == QLatin1String("Pipe"))
            {
                addCalcField(propSec, QStringLiteral("lengthMm"), QStringLiteral("管路长度:"), QStringLiteral("mm"), true);
                addCalcField(propSec, QStringLiteral("diameterMm"), QStringLiteral("管路内径:"), QStringLiteral("mm"), true);
                addCalcField(propSec, QStringLiteral("localLossCoeff"), QStringLiteral("局部阻力:"));
            }
            else if (ctype == QLatin1String("Filter"))
            {
                addCalcField(propSec, QStringLiteral("ratedFlowLpm"), QStringLiteral("额定流量:"), QStringLiteral("L/min"), true);
                addCalcField(propSec, QStringLiteral("cleanPressureDropMPa"), QStringLiteral("清洁压降:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("foulingFactor"), QStringLiteral("污堵系数:"), QString(), true);
            }
            else if (ctype == QLatin1String("Accumulator"))
            {
                addCalcField(propSec, QStringLiteral("prechargePressureMPa"), QStringLiteral("预充压力:"), QStringLiteral("MPa"), true);
                addCalcField(propSec, QStringLiteral("gasVolumeL"), QStringLiteral("总气容积:"), QStringLiteral("L"), true);
                addCalcField(propSec, QStringLiteral("polytropicGamma"), QStringLiteral("多变指数:"), QString(), true);
            }
            else if (ctype == QLatin1String("PortConnection"))
            {
                addCalcField(propSec, QStringLiteral("conductanceLpm"), QStringLiteral("流通能力:"), QStringLiteral("L/min"), true);
            }
        }
        else if (m_collection == QLatin1String("powerSupplies"))
        {
            auto* busSec = addSec(QStringLiteral("直流母线特性"));
            addCalcField(busSec, QStringLiteral("nominalVoltage"), QStringLiteral("额定电压:"), QStringLiteral("V"), true);
            addExprTableRow(busSec, QStringLiteral("voltageExpression"), QStringLiteral("voltageTableX"), QStringLiteral("voltageTableY"),
                            QStringLiteral("电压函数:"), QStringLiteral("V"), QStringLiteral("270"));
            addCalcField(busSec, QStringLiteral("internalResistance"), QStringLiteral("等效内阻:"), QStringLiteral("Ω"));
            addCalcField(busSec, QStringLiteral("capacitanceMf"), QStringLiteral("滤波电容:"), QStringLiteral("mF"));
            addCalcField(busSec, QStringLiteral("maxCurrent"), QStringLiteral("限流电流:"), QStringLiteral("A"), true);

            auto* chopSec = addSec(QStringLiteral("回馈制动斩波"));
            addCalcField(chopSec, QStringLiteral("chopperVoltage"), QStringLiteral("斩波电压:"), QStringLiteral("V"), true);
            addCalcField(chopSec, QStringLiteral("chopperResistance"), QStringLiteral("泄放电阻:"), QStringLiteral("Ω"), true);
        }
        else if (m_collection == QLatin1String("inverters"))
        {
            auto* busSec = addSec(QStringLiteral("供电与功率级"));
            addRefCombo(busSec, QStringLiteral("supplyId"), QStringLiteral("powerSupplies"), QStringLiteral("直流电源:"), QStringLiteral("独立母线"));
            addCalcField(busSec, QStringLiteral("nominalBusVoltage"), QStringLiteral("母线电压:"), QStringLiteral("V"), true);
            addCalcField(busSec, QStringLiteral("efficiency"), QStringLiteral("逆变效率:"), QString(), true);
            addCalcField(busSec, QStringLiteral("maxCurrent"), QStringLiteral("峰值电流:"), QStringLiteral("A"), true);

            auto* ctrlSec = addSec(QStringLiteral("伺服控制闭环"));
            auto* modeCombo = new QComboBox(ctrlSec);
            modeCombo->addItem(QStringLiteral("速度闭环"), QStringLiteral("SpeedClosedLoop"));
            modeCombo->addItem(QStringLiteral("位置闭环"), QStringLiteral("PositionClosedLoop"));
            modeCombo->addItem(QStringLiteral("电流闭环"), QStringLiteral("CurrentClosedLoop"));
            modeCombo->addItem(QStringLiteral("占空比调制"), QStringLiteral("DutyCommand"));
            modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(row.value("controlMode").toString("SpeedClosedLoop"))));
            ctrlSec->addRow(new PanelLabel(QStringLiteral("控制模式:")), modeCombo);
            readers->insert("controlMode", [modeCombo] { return modeCombo->currentData().toString(); });

            const auto servo=MotionOcc::nativeServoUnits(m_collection,row,doc);
            PanelLabel* cmdLbl = nullptr;
            auto cmdPair = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                           QStringLiteral("目标指令:"), servo.speed, QStringLiteral("0"), &cmdLbl);
            addCalcField(ctrlSec, QStringLiteral("kpPosition"), QStringLiteral("位置增益 Kp:"), servo.kpPosition);
            addCalcField(ctrlSec, QStringLiteral("kpSpeed"), QStringLiteral("速度比例 Kp:"), servo.kpSpeed);
            addCalcField(ctrlSec, QStringLiteral("kiSpeed"), QStringLiteral("速度积分 Ki:"), servo.kiSpeed);
            if (!servo.kpCurrent.isEmpty())
                addCalcField(ctrlSec, QStringLiteral("kpCurrent"), QStringLiteral("电流环增益:"), servo.kpCurrent);

            const auto syncInv = [servo, modeCombo, cmdWrap = cmdPair.first, cmdLbl, unitPtr = cmdPair.second] {
                const QString m = modeCombo->currentData().toString();
                if (m == QLatin1String("DutyCommand")) { cmdLbl->setText(QStringLiteral("占空比指令:")); *unitPtr = QString(); }
                else if (m == QLatin1String("CurrentClosedLoop")) { cmdLbl->setText(QStringLiteral("目标相电流:")); *unitPtr = QStringLiteral("A"); }
                else if (m == QLatin1String("PositionClosedLoop")) {
                    cmdLbl->setText(servo.position=="mm" ? QStringLiteral("目标行程:") : QStringLiteral("目标位置:"));
                    *unitPtr = servo.position;
                } else {
                    cmdLbl->setText(servo.speed=="mm/s" ? QStringLiteral("推杆速度:") :
                                    servo.speed=="rpm" ? QStringLiteral("目标转速:") : QStringLiteral("目标速度:"));
                    *unitPtr = servo.speed;
                }
                if (auto* calc = cmdWrap->findChild<MxFunctions::mCalcLineEdit*>())
                    calc->setUnit(*unitPtr);
            };
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [syncInv, commitLive] {
                syncInv();
                if (*commitLive)
                    (*commitLive)();
            });
            syncInv();
        }
        else if (m_collection == QLatin1String("electricMotors"))
        {
            auto* mountSec = addSec(QStringLiteral("安装与传动"));
            addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联旋转副:"), QStringLiteral("未选择"));
            addCalcField(mountSec, QStringLiteral("gearRatio"), QStringLiteral("减速比:"), QString(), true);
            addCalcField(mountSec, QStringLiteral("gearEfficiency"), QStringLiteral("传动效率:"), QString(), true);
            addCalcField(mountSec, QStringLiteral("viscousDamping"), QStringLiteral("黏性阻尼:"), QStringLiteral("N·mm·s/rad"));

            auto* elecSec = addSec(QStringLiteral("电磁参数"));
            addCalcField(elecSec, QStringLiteral("resistance"), QStringLiteral("电枢电阻 Ra:"), QStringLiteral("Ω"), true);
            addCalcField(elecSec, QStringLiteral("inductanceMh"), QStringLiteral("电枢电感 La:"), QStringLiteral("mH"));
            addCalcField(elecSec, QStringLiteral("torqueConstant"), QStringLiteral("转矩常数 Kt:"), QStringLiteral("N·m/A"), true);
            addCalcField(elecSec, QStringLiteral("backEmfConstant"), QStringLiteral("反电势 Ke:"), QStringLiteral("V·s/rad"), true);
            addCalcField(elecSec, QStringLiteral("busVoltage"), QStringLiteral("母线电压:"), QStringLiteral("V"), true);
            addCalcField(elecSec, QStringLiteral("maxCurrent"), QStringLiteral("最大相电流:"), QStringLiteral("A"), true);

            auto* ctrlSec = addSec(QStringLiteral("伺服驱动模式"));
            auto* modeCombo = new QComboBox(ctrlSec);
            modeCombo->addItem(QStringLiteral("速度闭环"), QStringLiteral("SpeedClosedLoop"));
            modeCombo->addItem(QStringLiteral("位置闭环"), QStringLiteral("PositionClosedLoop"));
            modeCombo->addItem(QStringLiteral("电流闭环"), QStringLiteral("CurrentClosedLoop"));
            modeCombo->addItem(QStringLiteral("端电压指令"), QStringLiteral("VoltageCommand"));
            modeCombo->addItem(QStringLiteral("外部伺服逆变器"), QStringLiteral("ExternalInverter"));
            modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(row.value("controlMode").toString("SpeedClosedLoop"))));
            ctrlSec->addRow(new PanelLabel(QStringLiteral("控制模式:")), modeCombo);
            readers->insert("controlMode", [modeCombo] { return modeCombo->currentData().toString(); });

            auto* invCombo = addRefCombo(ctrlSec, QStringLiteral("inverterId"), QStringLiteral("inverters"), QStringLiteral("关联逆变器:"), QStringLiteral("未选择"));

            PanelLabel* cmdLbl = nullptr;
            auto cmdPair = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                           QStringLiteral("目标转速:"), QStringLiteral("rpm"), QStringLiteral("0"), &cmdLbl);
            addCalcField(ctrlSec, QStringLiteral("kpPosition"), QStringLiteral("位置增益 Kp:"), QStringLiteral("rpm/°"));
            addCalcField(ctrlSec, QStringLiteral("kpSpeed"), QStringLiteral("速度比例 Kp:"), QStringLiteral("A/rpm"));
            addCalcField(ctrlSec, QStringLiteral("kiSpeed"), QStringLiteral("速度积分 Ki:"), QStringLiteral("A/(rpm·s)"));
            addCalcField(ctrlSec, QStringLiteral("kpCurrent"), QStringLiteral("电流环增益:"), QStringLiteral("V/A"));

            const auto syncEm = [modeCombo, invCombo, cmdWrap = cmdPair.first, cmdLbl, unitPtr = cmdPair.second, ctrlSec] {
                const QString m = modeCombo->currentData().toString();
                const bool ext = (m == QLatin1String("ExternalInverter"));
                if (m == QLatin1String("VoltageCommand")) { cmdLbl->setText(QStringLiteral("端电压指令:")); *unitPtr = QStringLiteral("V"); }
                else if (m == QLatin1String("CurrentClosedLoop")) { cmdLbl->setText(QStringLiteral("电枢电流:")); *unitPtr = QStringLiteral("A"); }
                else if (m == QLatin1String("PositionClosedLoop")) { cmdLbl->setText(QStringLiteral("目标转角:")); *unitPtr = QStringLiteral("°"); }
                else { cmdLbl->setText(QStringLiteral("目标转速:")); *unitPtr = QStringLiteral("rpm"); }
                if (auto* calc = cmdWrap->findChild<MxFunctions::mCalcLineEdit*>())
                    calc->setUnit(*unitPtr);
                ctrlSec->setRowVisible(invCombo, ext);
                ctrlSec->setRowVisible(cmdWrap, !ext);
            };
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [syncEm, commitLive] {
                syncEm();
                if (*commitLive)
                    (*commitLive)();
            });
            syncEm();
        }
        else if (m_collection == QLatin1String("ehaActuators") || m_collection == QLatin1String("emaActuators"))
        {
            const bool isEha = (m_collection == QLatin1String("ehaActuators"));
            auto* mountSec = addSec(QStringLiteral("安装连接"));
            auto* mountCombo = addEnumCombo(mountSec, QStringLiteral("mountMode"), QStringLiteral("连接方式:"));
            auto* targetJointCombo = addRefCombo(mountSec, QStringLiteral("targetJointId"), QStringLiteral("joints"), QStringLiteral("关联移动副:"), QStringLiteral("未选择"));
            auto* bodyICombo = addRefCombo(mountSec, QStringLiteral("bodyIId"), QStringLiteral("bodies"), QStringLiteral("推杆体(1):"));
            auto* localIPicker = addPointPicker(mountSec, QStringLiteral("localI"), QStringLiteral("推杆端铰点 (mm)"));
            auto* bodyJCombo = addRefCombo(mountSec, QStringLiteral("bodyJId"), QStringLiteral("bodies"), QStringLiteral("底座体(2):"));
            auto* localJPicker = addPointPicker(mountSec, QStringLiteral("localJ"), QStringLiteral("壳体底座铰点 (mm)"));

            auto* extension = addEnumCombo(mountSec,"extensionDirection","伸出方向:");
            const auto syncMount = [mountCombo, targetJointCombo, bodyICombo, localIPicker, bodyJCombo, localJPicker, mountSec, extension] {
                const bool byJoint = mountCombo->currentData().toString() == QLatin1String("Joint");
                mountSec->setRowVisible(targetJointCombo, byJoint);
                mountSec->setRowVisible(extension,byJoint);
                const bool against=extension->currentData()=="AgainstAxis";
                mountCombo->setToolTip(byJoint?"伸出方向相对于关联移动副的正轴。":"从底座端指向杆端，两点间距增大为伸出。");
                extension->setToolTip(against?"杆伸出时行程增加，沿副轴位移减少。":"杆伸出时行程与沿副轴位移同时增加。");
                mountSec->setRowVisible(bodyICombo, !byJoint);
                mountSec->setRowVisible(localIPicker, !byJoint);
                mountSec->setRowVisible(bodyJCombo, !byJoint);
                mountSec->setRowVisible(localJPicker, !byJoint);
            };
            connect(mountCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, syncMount);
            connect(extension,qOverload<int>(&QComboBox::currentIndexChanged),m_bodyContainer,syncMount);
            syncMount();

            auto* mechSec = addSec(isEha ? QStringLiteral("电液泵与缸体特性") : QStringLiteral("丝杠与减速传动特性"));
            addCalcField(mechSec, QStringLiteral("stroke"), QStringLiteral("总行程:"), QStringLiteral("mm"), true);
            addCalcField(mechSec, QStringLiteral("initialStroke"), QStringLiteral("初始行程:"), QStringLiteral("mm"));
            if (isEha)
            {
                addCalcField(mechSec, QStringLiteral("pistonDiameter"), QStringLiteral("主缸径:"), QStringLiteral("mm"), true);
                addCalcField(mechSec, QStringLiteral("rodDiameter"), QStringLiteral("活塞杆径:"), QStringLiteral("mm"));
                addCalcField(mechSec, QStringLiteral("deadVolume"), QStringLiteral("单腔死容积:"), QStringLiteral("mm³"), true);
                addCalcField(mechSec, QStringLiteral("pumpDisplacementCcRev"), QStringLiteral("微泵排量:"), QStringLiteral("mL/r"), true);
                addCalcField(mechSec, QStringLiteral("boostPressureMPa"), QStringLiteral("补油压力:"), QStringLiteral("MPa"), true);
                addCalcField(mechSec, QStringLiteral("maxReliefPressureMPa"), QStringLiteral("安全溢流压:"), QStringLiteral("MPa"), true);
                addCalcField(mechSec, QStringLiteral("internalLeakage"), QStringLiteral("内泄漏系数:"), QStringLiteral("L/min/MPa"));
                addCalcField(mechSec, QStringLiteral("pumpEfficiency"), QStringLiteral("泵机械效率:"), QString(), true);
            }
            else
            {
                addCalcField(mechSec, QStringLiteral("screwLead"), QStringLiteral("丝杠导程:"), QStringLiteral("mm/r"), true);
                addCalcField(mechSec, QStringLiteral("gearRatio"), QStringLiteral("减速比:"), QString(), true);
                addCalcField(mechSec, QStringLiteral("mechanicalEfficiency"), QStringLiteral("总传动效率:"), QString(), true);
            }
            addCalcField(mechSec, QStringLiteral("viscousFriction"), QStringLiteral("轴向阻尼:"), QStringLiteral("N·s/mm"));

            auto* motSec = addSec(QStringLiteral("内置伺服电机参数"));
            addCalcField(motSec, QStringLiteral("resistance"), QStringLiteral("相电阻 Ra:"), QStringLiteral("Ω"), true);
            if (!isEha)
                addCalcField(motSec, QStringLiteral("inductanceMh"), QStringLiteral("相电感 La:"), QStringLiteral("mH"));
            addCalcField(motSec, QStringLiteral("torqueConstant"), QStringLiteral("转矩常数 Kt:"), QStringLiteral("N·m/A"), true);
            addCalcField(motSec, QStringLiteral("backEmfConstant"), QStringLiteral("反电势 Ke:"), QStringLiteral("V·s/rad"), true);
            if (isEha)
                addCalcField(motSec, QStringLiteral("rotorInertia"), QStringLiteral("转子惯量:"), QStringLiteral("kg·mm²"), true);
            addCalcField(motSec, QStringLiteral("busVoltage"), QStringLiteral("母线电压:"), QStringLiteral("V"), true);
            addCalcField(motSec, QStringLiteral("maxCurrent"), QStringLiteral("峰值限流:"), QStringLiteral("A"), true);

            auto* ctrlSec = addSec(QStringLiteral("伺服控制与供电"));
            auto* modeCombo = new QComboBox(ctrlSec);
            modeCombo->setObjectName("mxActuatorControlMode");
            modeCombo->addItem(QStringLiteral("行程位置伺服"), QStringLiteral("PositionServo"));
            if (isEha)
                modeCombo->addItem(QStringLiteral("电液泵转速指令"), QStringLiteral("SpeedCommand"));
            else
                modeCombo->addItem(QStringLiteral("推杆速度伺服"), QStringLiteral("VelocityServo"));
            modeCombo->addItem(QStringLiteral("电机端电压指令"), QStringLiteral("VoltageCommand"));
            modeCombo->addItem(QStringLiteral("外部伺服逆变器"), QStringLiteral("ExternalInverter"));
            modeCombo->setCurrentIndex(std::max(0, modeCombo->findData(row.value("controlMode").toString("PositionServo"))));
            ctrlSec->addRow(new PanelLabel(QStringLiteral("控制模式:")), modeCombo);
            readers->insert("controlMode", [modeCombo] { return modeCombo->currentData().toString(); });

            auto* invCombo = addRefCombo(ctrlSec, QStringLiteral("inverterId"), QStringLiteral("inverters"), QStringLiteral("关联逆变器:"), QStringLiteral("未选择"));

            PanelLabel* cmdLbl = nullptr;
            std::function<void(const QString&)> switchMode;
            auto cmdPair = addExprTableRow(ctrlSec, QStringLiteral("commandExpression"), QStringLiteral("commandTableX"), QStringLiteral("commandTableY"),
                                           QStringLiteral("目标行程:"), QStringLiteral("mm"), QString(), &cmdLbl, &switchMode);
            modeCombo->setToolTip(QStringLiteral("指令与采样表按控制模式分别保存。切回原模式可继续编辑。"));
            const auto servo=MotionOcc::nativeServoUnits(m_collection,row,doc);
            addCalcField(ctrlSec, QStringLiteral("kpPosition"), QStringLiteral("位置增益 Kp:"), servo.kpPosition);
            addCalcField(ctrlSec, QStringLiteral("kpSpeed"), QStringLiteral("速度比例 Kp:"), servo.kpSpeed);
            addCalcField(ctrlSec, QStringLiteral("kiSpeed"), QStringLiteral("速度积分 Ki:"), servo.kiSpeed);
            if (!servo.kpCurrent.isEmpty())
                addCalcField(ctrlSec, QStringLiteral("kpCurrent"), QStringLiteral("电流环增益:"), servo.kpCurrent);

            const auto syncInt = [modeCombo, invCombo, cmdWrap = cmdPair.first, cmdLbl, unitPtr = cmdPair.second, ctrlSec, switchMode] {
                const QString m = modeCombo->currentData().toString();
                const bool ext = (m == QLatin1String("ExternalInverter"));
                if (m == QLatin1String("VoltageCommand")) { cmdLbl->setText(QStringLiteral("端电压指令:")); *unitPtr = QStringLiteral("V"); }
                else if (m == QLatin1String("SpeedCommand")) { cmdLbl->setText(QStringLiteral("目标泵转速:")); *unitPtr = QStringLiteral("rpm"); }
                else if (m == QLatin1String("VelocityServo")) { cmdLbl->setText(QStringLiteral("推杆速度:")); *unitPtr = QStringLiteral("mm/s"); }
                else { cmdLbl->setText(QStringLiteral("目标行程:")); *unitPtr = QStringLiteral("mm"); }
                switchMode(m);
                ctrlSec->setRowVisible(invCombo, ext);
                ctrlSec->setRowVisible(cmdWrap, !ext);
            };
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), m_bodyContainer, [syncInt, commitLive] {
                syncInt();
                if (*commitLive)
                    (*commitLive)();
            });
            syncInt();
        }

        // 仅在存在配置冲突/参数告警时显示告警分组，正常状态下隐藏以保持面板整洁
        auto* checkSec = addSec(QStringLiteral("参数告警"));
        auto* checkLbl = new QLabel(checkSec);
        checkLbl->setWordWrap(true);
        checkLbl->setStyleSheet(QStringLiteral("color: %1;").arg(MxFunctions::UiPalette::warning().name()));
        checkSec->addRow(checkLbl);

        const QString colCopy = m_collection;
        const int eidCopy = m_entityId;
        const auto refreshCheckAndSummary = [mpLocateBtn, checkLbl, checkSec, savedRow, colCopy] {
            ModelData::mModelData* liveMd = nullptr;
            auto* liveRec = currentSyncedRecord(&liveMd);
            if (!liveRec)
                return;
            if (mpLocateBtn)
                mpLocateBtn->setToolTip(multiphysicsConnectionSummary(liveRec->extDoc, colCopy, *savedRow));
            if (checkLbl)
            {
                QString issue = MotionOcc::nativeTypedRecordIssue(*savedRow, colCopy, liveRec->extDoc);
                if(colCopy=="inverters" && savedRow->value("enabled").toBool(true) &&
                   MotionOcc::nativeServoUnits(colCopy,*savedRow,liveRec->extDoc).position.isEmpty())
                    issue=QStringLiteral("请在一个已启用的执行器中选用该逆变器，避免未关联或重复关联。");
                const bool hasIssue = !issue.isEmpty();
                checkSec->setVisible(hasIssue);
                if (hasIssue)
                {
                    checkLbl->setText(issue);
                    checkLbl->setToolTip(issue);
                    checkSec->refreshLayout();
                }
            }
        };

        *commitLive = [this, savedRow, readers, colCopy, eidCopy, refreshCheckAndSummary] {
            ModelData::mModelData* liveMd = nullptr;
            auto* liveRec = currentSyncedRecord(&liveMd);
            if (!liveRec)
                return;
            QJsonObject next = *savedRow;
            const QJsonObject curInDoc = liveRec->extDoc.entity(colCopy, eidCopy);
            if (!curInDoc.isEmpty() && curInDoc.contains(QStringLiteral("name")))
                next.insert(QStringLiteral("name"), curInDoc.value(QStringLiteral("name")));
            for (auto it = readers->begin(); it != readers->end(); ++it)
            {
                try { next.insert(it.key(), it.value()()); }
                catch (...) {}
            }
            *savedRow = next;
            upsertExtendedEntity(liveMd, *liveRec, colCopy, next);
            refreshCheckAndSummary();
            updateViewportReferenceHighlight(next);
            emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(colCopy, eidCopy, false);
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
        };

        refreshCheckAndSummary();
        updateViewportReferenceHighlight(*savedRow);

        for (auto* cb : m_bodyContainer->findChildren<QComboBox*>())
        {
            const int effMin = qMax(cb->minimumWidth(), cb->minimumSizeHint().width());
            cb->setMinimumWidth(qMin(50, effMin));
        }
    }

    // ==================== MotionHydraulicFluidPanel ====================

    MotionHydraulicFluidPanel::MotionHydraulicFluidPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_outerLayout = new QVBoxLayout(this);
        m_outerLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
    }

    void MotionHydraulicFluidPanel::uneditFluidPanel()
    {
        setEditing(false);
        if (m_bodyContainer)
        {
            m_outerLayout->removeWidget(m_bodyContainer);
            delete m_bodyContainer;
            m_bodyContainer = nullptr;
        }
        while (QLayoutItem* it = m_outerLayout->takeAt(0))
        {
            if (it->widget())
                delete it->widget();
            delete it;
        }
    }

    void MotionHydraulicFluidPanel::openFluidPanel()
    {
        uneditFluidPanel();
        ModelData::mModelData* md = nullptr;
        auto* rec = currentSyncedRecord(&md);
        if (!rec)
            return;
        setEditing(true);

        const auto fluid = rec->extDoc.root.value("motionData").toObject().value("hydraulicFluid").toObject();
        m_bodyContainer = new QWidget(this);
        auto* bodyLayout = new QVBoxLayout(m_bodyContainer);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        bodyLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        m_outerLayout->addWidget(m_bodyContainer);
        m_outerLayout->addStretch(1);

        auto* propSec = new FoldSection(QStringLiteral("油液物性参数"), m_bodyContainer);
        auto* srcSec = new FoldSection(QStringLiteral("系统油源与回油边界"), m_bodyContainer);
        bodyLayout->addWidget(propSec);
        bodyLayout->addWidget(srcSec);

        auto commitFluid = std::make_shared<std::function<void()>>();
        const auto makeCalc = [this, commitFluid](FoldSection* sec, const QString& title, double val, const QString& unit, bool positive, std::shared_ptr<double>& outHolder) {
            outHolder = std::make_shared<double>(val);
            auto* edit = new MxFunctions::mCalcLineEdit(
                QString::number(val, 'g', 12),
                positive ? MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive
                         : MxFunctions::mCalcLineEdit::CalcMode::Standard,
                sec);
            edit->setUnit(unit);
            sec->addRow(new PanelLabel(title), edit);
            QObject::connect(edit, &QLineEdit::editingFinished, sec, [edit, positive, outHolder, commitFluid] {
                double n = 0.0;
                if (evalCalcLineEdit(edit, n, positive))
                {
                    *outHolder = n;
                    if (*commitFluid)
                        (*commitFluid)();
                }
                else
                {
                    edit->setExpression(QString::number(*outHolder, 'g', 12));
                }
            });
            return edit;
        };

        std::shared_ptr<double> hBulk, hDens, hVisc, hVap, hPs, hPt;
        makeCalc(propSec, QStringLiteral("体积模量:"), fluid.value("bulkModulus").toDouble(1400.0), QStringLiteral("MPa"), true, hBulk);
        makeCalc(propSec, QStringLiteral("油液密度:"), fluid.value("density").toDouble(860.0), QStringLiteral("kg/m³"), true, hDens);
        makeCalc(propSec, QStringLiteral("运动黏度:"), fluid.value("kinematicViscosity").toDouble(46.0), QStringLiteral("mm²/s"), true, hVisc);
        makeCalc(propSec, QStringLiteral("饱和蒸气压:"), fluid.value("vaporPressure").toDouble(0.02), QStringLiteral("MPa"), false, hVap);

        makeCalc(srcSec, QStringLiteral("供油压力 Ps:"), fluid.value("supplyPressure").toDouble(21.0), QStringLiteral("MPa"), false, hPs);
        makeCalc(srcSec, QStringLiteral("回油压力 Pt:"), fluid.value("tankPressure").toDouble(0.1), QStringLiteral("MPa"), false, hPt);

        *commitFluid = [hBulk, hDens, hVisc, hVap, hPs, hPt] {
            ModelData::mModelData* liveMd = nullptr;
            if (auto* liveRec = currentSyncedRecord(&liveMd))
            {
                QJsonObject nextFluid{
                    {"bulkModulus", *hBulk},
                    {"density", *hDens},
                    {"kinematicViscosity", *hVisc},
                    {"vaporPressure", *hVap},
                    {"supplyPressure", *hPs},
                    {"tankPressure", *hPt}
                };
                setDocumentObjectField(liveMd, *liveRec, QStringLiteral("hydraulicFluid"), nextFluid);
                emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(liveMd ? liveMd->getModelDataID() : 0);
            }
        };
    }

    // ==================== MotionNativeLoadExportPanel ====================

    MotionNativeLoadExportPanel::MotionNativeLoadExportPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_outerLayout = new QVBoxLayout(this);
        m_outerLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
    }

    MotionNativeLoadExportPanel::~MotionNativeLoadExportPanel()
    {
        uneditExportPanel();
    }

    void MotionNativeLoadExportPanel::uneditExportPanel()
    {
        setEditing(false);
        if (m_targetPointPicker)
        {
            if (m_targetPointPicker->pickController())
                m_targetPointPicker->pickController()->setPickActive(false);
            m_targetPointPicker->clearAllHighlight();
            m_targetPointPicker = nullptr;
        }
        if (m_bodyContainer)
        {
            m_outerLayout->removeWidget(m_bodyContainer);
            delete m_bodyContainer;
            m_bodyContainer = nullptr;
        }
        while (QLayoutItem* it = m_outerLayout->takeAt(0))
        {
            if (it->widget())
                delete it->widget();
            delete it;
        }
    }

    void MotionNativeLoadExportPanel::openExportPanel(int scenarioId, const QString& preferredVendor)
    {
        uneditExportPanel();
        ModelData::mModelData* md = nullptr;
        auto* rec = currentSyncedRecord(&md);
        if (!rec)
            return;

        if (scenarioId < 0)
        {
            for (const auto& kv : rec->solvedResults)
            {
                if (kv.second)
                {
                    scenarioId = kv.first;
                    break;
                }
            }
            if (scenarioId < 0)
            {
                const auto ids = rec->scenarios.getAllIDs();
                if (!ids.empty())
                    scenarioId = ids.front();
            }
        }

        m_bodyContainer = new QWidget(this);
        auto* bodyLayout = new QVBoxLayout(m_bodyContainer);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        bodyLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        m_outerLayout->addWidget(m_bodyContainer);
        m_outerLayout->addStretch(1);

        // --- 0. 自研及主流有限元体网格导入为柔性体 / 导出柔性体网格 (MxSim / Abaqus / ANSYS / Nastran) ---
        FoldSection* feaSec=nullptr;
        {
            const QString vendorTitle = preferredVendor.trimmed().isEmpty()
                ? QStringLiteral("有限元模型接口")
                : QStringLiteral("%1 有限元模型与载荷接口").arg(feaFormatLabel(preferredVendor));
            feaSec = new FoldSection(vendorTitle, m_bodyContainer);

            auto* feaBodyCombo = new QComboBox(feaSec);
            makeComboCompactShrinkable(feaBodyCombo, 4);
            feaBodyCombo->addItem(QStringLiteral("<按网格自动新建运动体>"), -1);
            for (int bid : rec->bodies.getAllIDs())
            {
                if (auto* b = rec->bodies.getData(bid))
                    feaBodyCombo->addItem(b->getName(), bid);
            }
            feaSec->addRow(new PanelLabel(QStringLiteral("绑定运动体:")), feaBodyCombo);

            auto* feaModesSpin = new QSpinBox(feaSec);
            feaModesSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            feaModesSpin->setRange(1, 48);
            feaModesSpin->setValue(6);
            feaSec->addRow(new PanelLabel(QStringLiteral("提取模态阶数:")), feaModesSpin);

            auto* btnImportFeaMesh = new QPushButton(QStringLiteral("导入有限元网格为柔性体…"), feaSec);
            styleMotionPrimaryButton(btnImportFeaMesh);
            btnImportFeaMesh->setProperty("mxBtnNoTheme", true);
            btnImportFeaMesh->setProperty("mxBtnNoMinCap", true);
            btnImportFeaMesh->setStyleSheet(btnImportFeaMesh->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            feaSec->addRow(btnImportFeaMesh);

            connect(btnImportFeaMesh, &QPushButton::clicked, m_bodyContainer, [=] {
                QString filter = QStringLiteral(
                    "有限元体网格模型 (*.mx *.inp *.cdb *.ans *.bdf *.nas);;"
                    "MxSim 结构输入模型 (*.mx);;"
                    "INP 输入模型 (*.inp);;"
                    "CDB 归档模型 (*.cdb *.ans);;"
                    "BDF 模型卡片 (*.bdf *.nas)");
                QString selectedFilter;
                if (preferredVendor.compare(QStringLiteral("MxSim"), Qt::CaseInsensitive) == 0)
                    selectedFilter = QStringLiteral("MxSim 结构输入模型 (*.mx)");
                else if (preferredVendor.compare(QStringLiteral("Abaqus"), Qt::CaseInsensitive) == 0)
                    selectedFilter = QStringLiteral("INP 输入模型 (*.inp)");
                else if (preferredVendor.compare(QStringLiteral("ANSYS"), Qt::CaseInsensitive) == 0)
                    selectedFilter = QStringLiteral("CDB 归档模型 (*.cdb *.ans)");
                else if (preferredVendor.compare(QStringLiteral("Nastran"), Qt::CaseInsensitive) == 0)
                    selectedFilter = QStringLiteral("BDF 模型卡片 (*.bdf *.nas)");

                const QString meshPath = QFileDialog::getOpenFileName(
                    motionDialogParent(this),
                    QStringLiteral("导入主流有限元四面体网格创建柔性体"),
                    QString(),
                    filter,
                    selectedFilter.isEmpty() ? nullptr : &selectedFilter);
                if (meshPath.isEmpty())
                    return;

                ModelData::mModelData* liveMd = nullptr;
                auto* liveRec = currentSyncedRecord(&liveMd);
                if (!liveMd || !liveRec)
                    return;

                FeaTetraMeshData parsedMesh;
                QString err;
                if (!MotionFeaMeshExchange::importFeaTetraMesh(meshPath, parsedMesh, &err))
                {
                    MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(this), QStringLiteral("有限元网格导入失败"), err);
                    return;
                }
                const int targetBody = feaBodyCombo->currentData().isValid() ? feaBodyCombo->currentData().toInt() : -1;
                const int flexId = MotionFeaMeshExchange::bindFeaMeshToAutoFlexBody(
                    liveMd, *liveRec, parsedMesh, targetBody, feaModesSpin->value(), QString(), &err);
                if (flexId < 0)
                {
                    MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(this), QStringLiteral("绑定柔性体失败"), err);
                    return;
                }
                MechMainWindow::mFramelessMessageBox::information(
                    motionDialogParent(this),
                    QStringLiteral("有限元柔性体导入成功"),
                    QStringLiteral("已成功从 %1 模型导入 %2 个节点、%3 个四面体单元，并绑定为自动柔性体 #%4。")
                        .arg(feaFormatLabel(parsedMesh.vendorFormat))
                        .arg(parsedMesh.nodeCount())
                        .arg(parsedMesh.elementCount())
                        .arg(flexId));
                openExportPanel(scenarioId, preferredVendor);
            });

            bodyLayout->addWidget(feaSec);
        }
        setEditing(true);
        setObjectName("mMotionLoadExportPanel");

        auto* header=new FoldSection(QStringLiteral("输出类型"),m_bodyContainer);
        auto* mode=new QComboBox(header);
        mode->setObjectName("mxLoadPanelModeCombo");
        makeComboCompactShrinkable(mode);
        mode->addItems({"连接点载荷","构件静力工况","全部求解通道","网格导入","结构载荷映射"});
        header->addRow("内容:",mode);
        bodyLayout->insertWidget(0,header);
        MxLoadUi::Controls controls;
        controls.header=header;
        controls.query=[md](int id)->MxLoadUi::Snapshot {
            ModelData::mModelData* now=nullptr;
            auto* live=currentRecordNoSync(&now);
            if (!live || now!=md) return {};
            const auto res=live->solvedResults.find(id);
            const auto in=live->solvedInputs.find(id);
            if (res==live->solvedResults.end() || in==live->solvedInputs.end()) return {};
            return {in->second.get(),res->second.get()};
        };
        controls.style=[](QPushButton* button,bool primary) {
            if (primary) styleMotionPrimaryButton(button);
            else styleMotionSecondaryButton(button);
        };
        const auto style=controls.style;
        auto* scale=new MxFunctions::mCalcLineEdit("1",MxFunctions::mCalcLineEdit::CalcMode::Standard,m_bodyContainer);
        controls.scale=scale;
        controls.scaleValue=[scale](double& value) {return evalMotionCalcText(scale->text(),value);};
        m_targetPointPicker=new MechMainWindow::mPointPickerWidget("目标点","模型拾取",m_bodyContainer);
        auto* picker=m_targetPointPicker.data();
        MechMainWindow::installSafePointPickerCalculator(picker);
        picker->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        picker->setWidgetEnabled(false);
        controls.point=picker;
        controls.position=[picker]{return picker->coordinate();};
        controls.showMarker=[picker](bool on) {
            if (!on) {
                picker->pickController()->setPickActive(false);
                picker->clearAllHighlight();
            }
            picker->setWidgetEnabled(on);
        };
        std::vector<std::pair<int,QString>> scenarios;
        for (int id:rec->scenarios.getAllIDs()) {
            if (auto* sc=rec->scenarios.getData(id)) scenarios.emplace_back(id,sc->getName());
        }
        for (const auto& it:rec->solvedInputs)
            if (it.second) scenarios.emplace_back(it.first,it.second->scenario.name);
        auto preferred=MotionOcc::NativeLoadFormat::Csv;
        if (preferredVendor.compare("MxSim",Qt::CaseInsensitive)==0) preferred=MotionOcc::NativeLoadFormat::MxSimMx;
        if (preferredVendor.compare("Nastran",Qt::CaseInsensitive)==0) preferred=MotionOcc::NativeLoadFormat::NastranBdf;
        if (preferredVendor.compare("Abaqus",Qt::CaseInsensitive)==0) preferred=MotionOcc::NativeLoadFormat::AbaqusInp;
        if (preferredVendor.compare("ANSYS",Qt::CaseInsensitive)==0) preferred=MotionOcc::NativeLoadFormat::AnsysCdb;
        auto* page=new MxLoadUi::LoadPage(m_bodyContainer,std::move(controls),scenarios,scenarioId,preferred);
        connect(picker,&MechMainWindow::mPointPickerWidget::coordinateChanged,page,[page]{page->refresh();});
        bodyLayout->addWidget(page);
        auto* allSec=MxLoadUi::historyGroup(m_bodyContainer,page,style);
        bodyLayout->addWidget(allSec);

        MxLoadUi::CaseHost bindings;
        bindings.style=style;
        auto* tolerance=new MxFunctions::mCalcLineEdit("1e-9",MxFunctions::mCalcLineEdit::CalcMode::Standard,m_bodyContainer);
        setMotionQuantityUnit(tolerance,QStringLiteral("s"));
        bindings.tolerance=tolerance;
        bindings.exportedJson=[](const QString& path){emit MotionWorkbenchSignals::instance()->mpcommLoadCaseExported(path);};
        auto* caseSec=new MxLoadUi::CasePage(m_bodyContainer,page,bindings);
        bodyLayout->addWidget(caseSec);
        auto* mapping=new MxLoadUi::MappingPage(m_bodyContainer,style);
        bodyLayout->addWidget(mapping);

        // 模式切换不清空载荷源勾选，也不改变工作台的当前回放。
        const auto showMode=[=] {
            const int index=mode->currentIndex();
            header->setRowVisible(page->scenarioSelector(),index<3);
            if (index!=0) {
                picker->pickController()->setPickActive(false);
                picker->clearAllHighlight();
            }
            page->setVisible(index==0);
            caseSec->setVisible(index==1);
            allSec->setVisible(index==2);
            feaSec->setVisible(index==3);
            mapping->setVisible(index==4);
            if (index==0) page->refresh();
            if (index==1) caseSec->refreshAvailability();
            header->refreshLayout();
            m_bodyContainer->updateGeometry();
        };
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),m_bodyContainer,showMode);
        if (!page->selectedSnapshot().valid(page->scenarioId()) && !preferredVendor.isEmpty()) mode->setCurrentIndex(3);
        showMode();
    }
}
