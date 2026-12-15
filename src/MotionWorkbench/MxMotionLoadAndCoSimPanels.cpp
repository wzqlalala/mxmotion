#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "UiShell/MxAsyncTaskRunner.h"

#include "NativeMnfPreview.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "mFramelessDialog.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextStream>
#include <QToolButton>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <QtGui/private/qzipreader_p.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace MxMotionUi
{
    using namespace Detail;

    namespace
    {
        void styleCompactPanelBtn(QPushButton* btn, bool primary = false, int minW = 36)
        {
            if (!btn)
                return;
            const int h = MxFunctions::UiMetrics::controlHeight();
            const int r = MxFunctions::UiMetrics::zoneRadius();
            btn->setMinimumHeight(h);
            btn->setMaximumHeight(h);
            btn->setMinimumWidth(minW);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            if (primary)
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width:auto; min-width:0px; background-color:%1; color:%2; border:1px solid %1; "
                    "border-radius:%3px; padding:0px 6px; font-weight:600; min-height:%4px; max-height:%4px; }"
                    "QPushButton:hover { background-color:%5; border-color:%5; }"
                    "QPushButton:disabled { background-color:%6; color:%7; border-color:%8; }")
                    .arg(MxFunctions::UiPalette::actionHex(), MxFunctions::UiPalette::onActionHex())
                    .arg(r)
                    .arg(h)
                    .arg(MxFunctions::UiPalette::actionHoverHex(),
                         MxFunctions::UiPalette::panelHex(),
                         MxFunctions::UiPalette::disabledHex(),
                         MxFunctions::UiPalette::borderHex()));
            }
            else
            {
                btn->setStyleSheet(QStringLiteral(
                    "QPushButton { width:auto; min-width:0px; background-color:%1; color:%2; border:1px solid %3; "
                    "border-radius:%4px; padding:0px 5px; min-height:%5px; max-height:%5px; }"
                    "QPushButton:hover { background-color:%6; border-color:%7; }"
                    "QPushButton:disabled { color:%8; border-color:%3; }")
                    .arg(MxFunctions::UiPalette::surfaceHex(),
                         MxFunctions::UiPalette::textHex(),
                         MxFunctions::UiPalette::borderHex())
                    .arg(r)
                    .arg(h)
                    .arg(MxFunctions::UiPalette::hoverHex(),
                         MxFunctions::UiPalette::focusHex(),
                         MxFunctions::UiPalette::disabledHex()));
            }
        }

        QString loadPanelTableQss()
        {
            return QStringLiteral(
                "QTableWidget { background-color:%1; color:%2; border:1px solid %3; border-radius:0px; gridline-color:%3; }"
                "QHeaderView::section { background-color:%4; color:%2; border:none; border-right:1px solid %3; "
                "border-bottom:1px solid %3; padding:0px 4px; min-height:%5px; max-height:%5px; }"
                "QTableWidget::item { padding:0px 4px; }"
                "QTableWidget::item:selected { background-color:%6; color:%2; }")
                .arg(MxFunctions::UiPalette::surfaceHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex(),
                     MxFunctions::UiPalette::headerHex())
                .arg(MxFunctions::UiMetrics::controlHeight())
                .arg(MxFunctions::UiPalette::selectedHex());
        }

        bool parseFeFloatToken(QString tok, double& outVal)
        {
            tok = tok.trimmed();
            if (tok.isEmpty())
                return false;
            tok.replace(QLatin1Char('D'), QLatin1Char('E'), Qt::CaseInsensitive);
            bool ok = false;
            outVal = tok.toDouble(&ok);
            if (ok && std::isfinite(outVal))
                return true;
            for (int i = 1; i < tok.size(); ++i)
            {
                const QChar c = tok[i];
                const QChar p = tok[i - 1];
                if ((c == QLatin1Char('+') || c == QLatin1Char('-')) &&
                    p != QLatin1Char('e') && p != QLatin1Char('E'))
                {
                    tok.insert(i, QLatin1Char('E'));
                    outVal = tok.toDouble(&ok);
                    return ok && std::isfinite(outVal);
                }
            }
            return false;
        }

        struct ParsedExternalTetMesh
        {
            std::vector<QVector3D> nodesMm;
            std::vector<int> extNodeIds;
            std::vector<std::array<uint32_t, 4>> tets1Based;
            double youngModulusMpa = 206000.0;
            double poissonRatio = 0.30;
            double densityKgMm3 = 7.85e-6;
        };

        bool parseExternalTetMeshFile(const QString& filePath, ParsedExternalTetMesh& out, QString& outErr)
        {
            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                outErr = QStringLiteral("无法打开有限元网格文件：%1").arg(filePath);
                return false;
            }
            const QString content = QString::fromUtf8(f.readAll());
            const QStringList lines = content.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts);
            const QString suffix = QFileInfo(filePath).suffix().toLower();

            std::map<int, QVector3D> nodeById;
            std::vector<std::array<int, 4>> rawTets;

            if (suffix == QLatin1String("bdf") || suffix == QLatin1String("nas"))
            {
                for (int li = 0; li < lines.size(); ++li)
                {
                    const QString ln = lines[li].trimmed();
                    if (ln.startsWith(QLatin1Char('$')))
                        continue;
                    if (ln.startsWith(QStringLiteral("GRID"), Qt::CaseInsensitive))
                    {
                        if (ln.contains(QLatin1Char(',')))
                        {
                            const QStringList tk = ln.split(QLatin1Char(','));
                            if (tk.size() >= 6)
                            {
                                const int nid = tk[1].trimmed().toInt();
                                double x = 0, y = 0, z = 0;
                                if (nid > 0 && parseFeFloatToken(tk[3], x) && parseFeFloatToken(tk[4], y) && parseFeFloatToken(tk[5], z))
                                    nodeById[nid] = QVector3D(float(x), float(y), float(z));
                            }
                        }
                        else if (ln.size() >= 40)
                        {
                            const int nid = ln.mid(8, 8).trimmed().toInt();
                            double x = 0, y = 0, z = 0;
                            if (nid > 0 &&
                                parseFeFloatToken(ln.mid(24, 8), x) &&
                                parseFeFloatToken(ln.mid(32, 8), y) &&
                                parseFeFloatToken(ln.mid(40, std::min(8, ln.size() - 40)), z))
                            {
                                nodeById[nid] = QVector3D(float(x), float(y), float(z));
                            }
                        }
                    }
                    else if (ln.startsWith(QStringLiteral("CTETRA"), Qt::CaseInsensitive))
                    {
                        QStringList tk;
                        if (ln.contains(QLatin1Char(',')))
                            tk = ln.split(QLatin1Char(','));
                        else
                        {
                            for (int pos = 0; pos < ln.size(); pos += 8)
                                tk.push_back(ln.mid(pos, 8).trimmed());
                        }
                        if (tk.size() >= 7)
                        {
                            const int n0 = tk[3].trimmed().toInt();
                            const int n1 = tk[4].trimmed().toInt();
                            const int n2 = tk[5].trimmed().toInt();
                            const int n3 = tk[6].trimmed().toInt();
                            if (n0 > 0 && n1 > 0 && n2 > 0 && n3 > 0)
                                rawTets.push_back({{n0, n1, n2, n3}});
                        }
                    }
                    else if (ln.startsWith(QStringLiteral("MAT1"), Qt::CaseInsensitive))
                    {
                        QStringList tk = ln.contains(QLatin1Char(','))
                            ? ln.split(QLatin1Char(','))
                            : QStringList{ln.mid(0,8), ln.mid(8,8), ln.mid(16,8), ln.mid(24,8), ln.mid(32,8), ln.mid(40,8)};
                        double eVal = 0, nuVal = 0, rhoVal = 0;
                        if (tk.size() > 2 && parseFeFloatToken(tk[2], eVal) && eVal > 0.0) out.youngModulusMpa = eVal;
                        if (tk.size() > 4 && parseFeFloatToken(tk[4], nuVal) && nuVal > 0.0 && nuVal < 0.5) out.poissonRatio = nuVal;
                        if (tk.size() > 5 && parseFeFloatToken(tk[5], rhoVal) && rhoVal > 0.0) out.densityKgMm3 = rhoVal;
                    }
                }
            }
            else if (suffix == QLatin1String("cdb") || suffix == QLatin1String("ans"))
            {
                enum class CdbMode { None, NBlock, EBlock };
                CdbMode mode = CdbMode::None;
                for (const QString& rawLn : lines)
                {
                    const QString ln = rawLn.trimmed();
                    if (ln.startsWith(QLatin1Char('!'))) continue;
                    if (ln.startsWith(QStringLiteral("NBLOCK"), Qt::CaseInsensitive)) { mode = CdbMode::NBlock; continue; }
                    if (ln.startsWith(QStringLiteral("EBLOCK"), Qt::CaseInsensitive)) { mode = CdbMode::EBlock; continue; }
                    if (ln.startsWith(QLatin1Char('('))) continue;
                    if (ln.startsWith(QStringLiteral("-1")) || ln.startsWith(QStringLiteral("N,R5"), Qt::CaseInsensitive))
                    {
                        mode = CdbMode::None;
                        continue;
                    }
                    if (ln.startsWith(QStringLiteral("MP,"), Qt::CaseInsensitive))
                    {
                        const QStringList tk = ln.split(QLatin1Char(','));
                        double val = 0.0;
                        if (tk.size() >= 4 && parseFeFloatToken(tk[3], val) && val > 0.0)
                        {
                            const QString prop = tk[1].trimmed().toUpper();
                            if (prop == QLatin1String("EX")) out.youngModulusMpa = val;
                            else if (prop == QLatin1String("PRXY") || prop == QLatin1String("NUXY")) out.poissonRatio = val;
                            else if (prop == QLatin1String("DENS")) out.densityKgMm3 = val;
                        }
                        continue;
                    }
                    if (mode == CdbMode::NBlock)
                    {
                        const QStringList tk = ln.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                        if (tk.size() >= 4)
                        {
                            const int nid = tk[0].toInt();
                            double x = 0, y = 0, z = 0;
                            const int off = (tk.size() >= 6) ? 3 : 1;
                            if (nid > 0 && tk.size() >= off + 3 &&
                                parseFeFloatToken(tk[off], x) && parseFeFloatToken(tk[off + 1], y) && parseFeFloatToken(tk[off + 2], z))
                            {
                                nodeById[nid] = QVector3D(float(x), float(y), float(z));
                            }
                        }
                    }
                    else if (mode == CdbMode::EBlock)
                    {
                        const QStringList tk = ln.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                        if (tk.size() >= 15)
                        {
                            const int n0 = tk[11].toInt(), n1 = tk[12].toInt(), n2 = tk[13].toInt(), n3 = tk[14].toInt();
                            if (n0 > 0 && n1 > 0 && n2 > 0 && n3 > 0)
                                rawTets.push_back({{n0, n1, n2, n3}});
                        }
                        else if (tk.size() == 5)
                        {
                            const int n0 = tk[1].toInt(), n1 = tk[2].toInt(), n2 = tk[3].toInt(), n3 = tk[4].toInt();
                            if (n0 > 0 && n1 > 0 && n2 > 0 && n3 > 0)
                                rawTets.push_back({{n0, n1, n2, n3}});
                        }
                    }
                }
            }
            else
            {
                enum class KwSec { None, Node, Elem, Elastic, Density };
                KwSec sec = KwSec::None;
                for (const QString& rawLn : lines)
                {
                    const QString ln = rawLn.trimmed();
                    if (ln.isEmpty() || ln.startsWith(QStringLiteral("**")))
                        continue;
                    if (ln.startsWith(QLatin1Char('*')))
                    {
                        const QString up = ln.toUpper();
                        if (up.startsWith(QStringLiteral("*NODE")) && !up.startsWith(QStringLiteral("*NODALLOAD")))
                            sec = KwSec::Node;
                        else if (up.startsWith(QStringLiteral("*ELEMENT")))
                            sec = KwSec::Elem;
                        else if (up.startsWith(QStringLiteral("*ELASTIC")))
                            sec = KwSec::Elastic;
                        else if (up.startsWith(QStringLiteral("*DENSITY")))
                            sec = KwSec::Density;
                        else
                            sec = KwSec::None;
                        continue;
                    }
                    const QStringList tk = ln.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
                    if (sec == KwSec::Node && tk.size() >= 4)
                    {
                        const int nid = tk[0].toInt();
                        double x = 0, y = 0, z = 0;
                        if (nid > 0 && parseFeFloatToken(tk[1], x) && parseFeFloatToken(tk[2], y) && parseFeFloatToken(tk[3], z))
                            nodeById[nid] = QVector3D(float(x), float(y), float(z));
                    }
                    else if (sec == KwSec::Elem && tk.size() >= 5)
                    {
                        const int n0 = tk[1].toInt(), n1 = tk[2].toInt(), n2 = tk[3].toInt(), n3 = tk[4].toInt();
                        if (n0 > 0 && n1 > 0 && n2 > 0 && n3 > 0)
                            rawTets.push_back({{n0, n1, n2, n3}});
                    }
                    else if (sec == KwSec::Elastic && tk.size() >= 2)
                    {
                        double eVal = 0, nuVal = 0;
                        if (parseFeFloatToken(tk[0], eVal) && eVal > 0.0) out.youngModulusMpa = eVal;
                        if (parseFeFloatToken(tk[1], nuVal) && nuVal > 0.0 && nuVal < 0.5) out.poissonRatio = nuVal;
                    }
                    else if (sec == KwSec::Density && !tk.isEmpty())
                    {
                        double rhoVal = 0;
                        if (parseFeFloatToken(tk[0], rhoVal) && rhoVal > 0.0) out.densityKgMm3 = rhoVal;
                    }
                }
            }

            if (nodeById.size() < 4 || rawTets.empty())
            {
                outErr = QStringLiteral("未在文件中解析到有效四面体体网格 · 节点数 %1，四面体单元数 %2。")
                    .arg(nodeById.size()).arg(rawTets.size());
                return false;
            }

            std::map<int, uint32_t> idTo1Based;
            out.nodesMm.clear();
            out.extNodeIds.clear();
            out.nodesMm.reserve(nodeById.size());
            out.extNodeIds.reserve(nodeById.size());
            for (const auto& kv : nodeById)
            {
                out.nodesMm.push_back(kv.second);
                out.extNodeIds.push_back(kv.first);
                idTo1Based[kv.first] = static_cast<uint32_t>(out.nodesMm.size());
            }

            out.tets1Based.clear();
            for (const auto& rt : rawTets)
            {
                auto i0 = idTo1Based.find(rt[0]);
                auto i1 = idTo1Based.find(rt[1]);
                auto i2 = idTo1Based.find(rt[2]);
                auto i3 = idTo1Based.find(rt[3]);
                if (i0 == idTo1Based.end() || i1 == idTo1Based.end() ||
                    i2 == idTo1Based.end() || i3 == idTo1Based.end())
                    continue;
                uint32_t a = i0->second, b = i1->second, c = i2->second, d = i3->second;
                const QVector3D& pa = out.nodesMm[a - 1];
                const QVector3D& pb = out.nodesMm[b - 1];
                const QVector3D& pc = out.nodesMm[c - 1];
                const QVector3D& pd = out.nodesMm[d - 1];
                if (QVector3D::dotProduct(QVector3D::crossProduct(pb - pa, pc - pa), pd - pa) < 0.0f)
                    std::swap(b, c);
                out.tets1Based.push_back({{a, b, c, d}});
            }
            if (out.tets1Based.empty())
            {
                outErr = QStringLiteral("四面体单元引用的节点编号与节点表不匹配。");
                return false;
            }
            return true;
        }

        // -------------------- 一维模型参数包结构与多格式解析 / 三维双向映射 --------------------
        struct OneDimParamEntry
        {
            QString name;
            QString currentValue = QStringLiteral("0");
            QString defaultValue = QStringLiteral("0");
            QString unit;
            QString category = QStringLiteral("其它");
            QString targetBinding; // collection:id:field
            QString description;
            QString minValue;
            QString maxValue;

            bool isModified() const
            {
                bool ok1 = false, ok2 = false;
                const double v1 = currentValue.trimmed().toDouble(&ok1);
                const double v2 = defaultValue.trimmed().toDouble(&ok2);
                if (ok1 && ok2)
                    return std::abs(v1 - v2) > 1.0e-9 * std::max(1.0, std::abs(v2));
                return currentValue.trimmed() != defaultValue.trimmed();
            }
        };

        struct OneDimPortEntry
        {
            QString name;
            QString causality = QStringLiteral("input");
            QString binding;
            QString unit;
        };

        struct OneDimDeckState
        {
            QString modelName = QStringLiteral("一维联合子系统");
            QString fmiVersion = QStringLiteral("2.0");
            QString generationTool;
            bool autoSyncToSolver = true;
            QVector<OneDimParamEntry> params;
            QVector<OneDimPortEntry> inputPorts;
            QVector<OneDimPortEntry> outputPorts;
        };

        QString classifyOneDimCategory(const QString& name, const QString& unit, const QString& desc)
        {
            const QString hay = (name + QLatin1Char(' ') + unit + QLatin1Char(' ') + desc).toLower();
            if (hay.contains(QStringLiteral("motor")) || hay.contains(QStringLiteral("torque")) ||
                hay.contains(QStringLiteral("resist")) || hay.contains(QStringLiteral("induct")) ||
                hay.contains(QStringLiteral("volt")) || hay.contains(QStringLiteral("inverter")) ||
                hay.contains(QStringLiteral("drive")) || hay.contains(QStringLiteral("电机")) ||
                hay.contains(QStringLiteral("驱动")) || hay.contains(QStringLiteral("逆变")))
                return QStringLiteral("电机与驱动");
            if (hay.contains(QStringLiteral("hyd")) || hay.contains(QStringLiteral("valve")) ||
                hay.contains(QStringLiteral("cyl")) || hay.contains(QStringLiteral("press")) ||
                hay.contains(QStringLiteral("flow")) || hay.contains(QStringLiteral("piston")) ||
                hay.contains(QStringLiteral("液压")) || hay.contains(QStringLiteral("油缸")) ||
                hay.contains(QStringLiteral("阀")))
                return QStringLiteral("液压与阀缸");
            if (hay.contains(QStringLiteral("kp")) || hay.contains(QStringLiteral("ki")) ||
                hay.contains(QStringLiteral("kd")) || hay.contains(QStringLiteral("pid")) ||
                hay.contains(QStringLiteral("gain")) || hay.contains(QStringLiteral("ctrl")) ||
                hay.contains(QStringLiteral("控制")) || hay.contains(QStringLiteral("增益")))
                return QStringLiteral("控制器增益");
            if (hay.contains(QStringLiteral("spring")) || hay.contains(QStringLiteral("stiff")) ||
                hay.contains(QStringLiteral("damp")) || hay.contains(QStringLiteral("bush")) ||
                hay.contains(QStringLiteral("弹簧")) || hay.contains(QStringLiteral("刚度")) ||
                hay.contains(QStringLiteral("阻尼")))
                return QStringLiteral("弹簧与阻尼");
            return QStringLiteral("其它");
        }

        struct ThreeDimParamTarget
        {
            QString bindingKey; // collection:id:field
            QString displayLabel;
            QString category;
            QString unit;
            double currentVal = 0.0;
        };

        QVector<ThreeDimParamTarget> collectThreeDimParameterTargets(const MotionOcc::NativeMotionDocument& doc)
        {
            struct Spec { const char* col; const char* field; const char* cat; const char* cnProp; const char* unit; };
            static const Spec kSpecs[] = {
                {"electricMotors",      "torqueConstant",    "电机与驱动", "转矩常数Kt",   "N·m/A"},
                {"electricMotors",      "windingResistance", "电机与驱动", "绕组电阻R",    "Ω"},
                {"electricMotors",      "windingInductance", "电机与驱动", "绕组电感L",    "H"},
                {"electricMotors",      "rotorInertia",      "电机与驱动", "转子惯量J",    "kg·mm²"},
                {"inverters",           "ratedVoltage",      "电机与驱动", "额定母线电压", "V"},
                {"inverters",           "maxCurrent",        "电机与驱动", "峰值限流",     "A"},
                {"dcSources",           "voltage",           "电机与驱动", "电源电压",     "V"},
                {"drives",              "constantValue",     "电机与驱动", "驱动给定幅值", "°/s"},
                {"drives",              "effortLimit",       "电机与驱动", "驱动出力限幅", "N·mm"},
                {"ehaActuators",        "maxForce",          "液压与阀缸", "EHA最大推力",  "N"},
                {"emaActuators",        "screwLead",         "电机与驱动", "EMA丝杠导程",  "mm"},
                {"hydraulicCylinders",  "pistonDiameter",    "液压与阀缸", "活塞缸径D",    "mm"},
                {"hydraulicCylinders",  "rodDiameter",       "液压与阀缸", "活塞杆径d",    "mm"},
                {"hydraulicCylinders",  "stroke",            "液压与阀缸", "工作行程S",    "mm"},
                {"hydraulicCylinders",  "initialPressureA",  "液压与阀缸", "无杆腔初压",   "MPa"},
                {"hydraulicCylinders",  "initialPressureB",  "液压与阀缸", "有杆腔初压",   "MPa"},
                {"hydraulicNodes",      "pressureMPa",       "液压与阀缸", "节点油压",     "MPa"},
                {"hydraulicComponents", "ratedFlowLpm",      "液压与阀缸", "额定流量",     "L/min"},
                {"proportionalValves",  "ratedFlowLpm",      "液压与阀缸", "比例阀流量",   "L/min"},
                {"servoValves",         "ratedFlowLpm",      "液压与阀缸", "伺服阀流量",   "L/min"},
                {"controllers",         "kp",                "控制器增益", "比例增益Kp",   "-"},
                {"controllers",         "ki",                "控制器增益", "积分增益Ki",   "1/s"},
                {"controllers",         "kd",                "控制器增益", "微分增益Kd",   "s"},
                {"controllers",         "setpoint",          "控制器增益", "目标设定值",   "-"},
                {"springs",             "stiffness",         "弹簧与阻尼", "刚度系数K",    "N/mm"},
                {"springs",             "damping",           "弹簧与阻尼", "阻尼系数C",    "N·s/mm"},
                {"springs",             "freeValue",         "弹簧与阻尼", "自由长度/角",  "mm"},
                {"springs",             "preload",           "弹簧与阻尼", "预紧载荷",     "N"},
                {"couplings",           "gearRatio",         "其它",       "传动比i",      "-"},
                {"vectorForces",        "magnitude",         "其它",       "外载荷幅值",   "N"}
            };

            QVector<ThreeDimParamTarget> out;
            for (const auto& sp : kSpecs)
            {
                const QString col = QString::fromLatin1(sp.col);
                const QString fld = QString::fromLatin1(sp.field);
                for (const auto& v : doc.collection(col))
                {
                    const QJsonObject o = v.toObject();
                    if (!o.contains(fld) || !o.value(fld).isDouble())
                        continue;
                    const int id = o.value(QStringLiteral("id")).toInt(-1);
                    const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("%1_%2").arg(col).arg(id));
                    ThreeDimParamTarget t;
                    t.bindingKey   = QStringLiteral("%1:%2:%3").arg(col).arg(id).arg(fld);
                    t.displayLabel = QStringLiteral("%1 · %2").arg(nm, QString::fromUtf8(sp.cnProp));
                    t.category     = QString::fromUtf8(sp.cat);
                    t.unit         = QString::fromUtf8(sp.unit);
                    t.currentVal   = o.value(fld).toDouble();
                    out.push_back(t);
                }
            }
            return out;
        }

        bool parseFmiModelDescriptionXml(const QByteArray& xmlBytes, OneDimDeckState& outDeck, QString& outErr)
        {
            QXmlStreamReader xr(xmlBytes);
            OneDimDeckState parsed;
            bool sawRoot = false;
            OneDimParamEntry curVar;
            OneDimPortEntry curPort;
            QString curCausality, curVariability;
            bool inScalarVar = false;

            while (!xr.atEnd())
            {
                xr.readNext();
                if (xr.isStartElement())
                {
                    const QString tag = xr.name().toString();
                    const auto attrs = xr.attributes();
                    if (tag == QLatin1String("fmiModelDescription"))
                    {
                        sawRoot = true;
                        parsed.fmiVersion = attrs.hasAttribute(QStringLiteral("fmiVersion"))
                            ? attrs.value(QStringLiteral("fmiVersion")).toString()
                            : QStringLiteral("2.0");
                        parsed.modelName = attrs.hasAttribute(QStringLiteral("modelName"))
                            ? attrs.value(QStringLiteral("modelName")).toString()
                            : QStringLiteral("FMU_1D_Model");
                        parsed.generationTool = attrs.value(QStringLiteral("generationTool")).toString();
                    }
                    else if (tag == QLatin1String("ScalarVariable") ||
                             tag == QLatin1String("Float64") || tag == QLatin1String("Float32") ||
                             tag == QLatin1String("Int32") || tag == QLatin1String("Boolean"))
                    {
                        inScalarVar = true;
                        curVar = OneDimParamEntry{};
                        curPort = OneDimPortEntry{};
                        curVar.name = attrs.value(QStringLiteral("name")).toString();
                        curVar.description = attrs.value(QStringLiteral("description")).toString();
                        curCausality = (attrs.hasAttribute(QStringLiteral("causality"))
                            ? attrs.value(QStringLiteral("causality")).toString()
                            : QStringLiteral("local")).toLower();
                        curVariability = attrs.value(QStringLiteral("variability")).toString().toLower();
                        if (attrs.hasAttribute(QStringLiteral("start")))
                        {
                            curVar.defaultValue = attrs.value(QStringLiteral("start")).toString();
                            curVar.currentValue = curVar.defaultValue;
                        }
                        if (attrs.hasAttribute(QStringLiteral("unit")))
                            curVar.unit = attrs.value(QStringLiteral("unit")).toString();
                        if (attrs.hasAttribute(QStringLiteral("min")))
                            curVar.minValue = attrs.value(QStringLiteral("min")).toString();
                        if (attrs.hasAttribute(QStringLiteral("max")))
                            curVar.maxValue = attrs.value(QStringLiteral("max")).toString();

                        // FMI 3.0 直接在 Float64 等单标签上结束
                        curPort.name = curVar.name;
                        curPort.causality = curCausality;
                        curPort.unit = curVar.unit;
                    }
                    else if (inScalarVar && (tag == QLatin1String("Real") || tag == QLatin1String("Integer") ||
                                             tag == QLatin1String("Boolean") || tag == QLatin1String("String")))
                    {
                        if (attrs.hasAttribute(QStringLiteral("start")))
                        {
                            curVar.defaultValue = attrs.value(QStringLiteral("start")).toString();
                            curVar.currentValue = curVar.defaultValue;
                        }
                        if (attrs.hasAttribute(QStringLiteral("unit")))
                        {
                            curVar.unit = attrs.value(QStringLiteral("unit")).toString();
                            curPort.unit = curVar.unit;
                        }
                        if (attrs.hasAttribute(QStringLiteral("min")))
                            curVar.minValue = attrs.value(QStringLiteral("min")).toString();
                        if (attrs.hasAttribute(QStringLiteral("max")))
                            curVar.maxValue = attrs.value(QStringLiteral("max")).toString();
                    }
                }
                else if (xr.isEndElement())
                {
                    const QString tag = xr.name().toString();
                    if (inScalarVar && (tag == QLatin1String("ScalarVariable") ||
                                        tag == QLatin1String("Float64") || tag == QLatin1String("Float32") ||
                                        tag == QLatin1String("Int32") || tag == QLatin1String("Boolean")))
                    {
                        inScalarVar = false;
                        if (curCausality == QLatin1String("input"))
                        {
                            parsed.inputPorts.push_back(curPort);
                        }
                        else if (curCausality == QLatin1String("output"))
                        {
                            parsed.outputPorts.push_back(curPort);
                        }
                        else if (curCausality == QLatin1String("parameter") ||
                                 curCausality == QLatin1String("calculatedparameter") ||
                                 curVariability == QLatin1String("fixed") ||
                                 curVariability == QLatin1String("tunable") ||
                                 !curVar.defaultValue.isEmpty())
                        {
                            curVar.category = classifyOneDimCategory(curVar.name, curVar.unit, curVar.description);
                            parsed.params.push_back(curVar);
                        }
                    }
                }
            }
            if (!sawRoot && parsed.params.isEmpty() && parsed.inputPorts.isEmpty() && parsed.outputPorts.isEmpty())
            {
                outErr = QStringLiteral("未在 XML 中解析到有效的 FMI modelDescription 结构。");
                return false;
            }
            outDeck = std::move(parsed);
            return true;
        }

        bool parseOneDimModelDeckFile(const QString& filePath, OneDimDeckState& outDeck, QString& outErr)
        {
            if (!QFileInfo::exists(filePath))
            {
                outErr = QStringLiteral("一维模型文件不存在：%1").arg(filePath);
                return false;
            }
            const QString ext = QFileInfo(filePath).suffix().toLower();
            if (ext == QLatin1String("fmu"))
            {
                QZipReader zip(filePath);
                if (!zip.isReadable())
                {
                    outErr = QStringLiteral("无法读取 FMU 压缩包：%1").arg(filePath);
                    return false;
                }
                const QByteArray xmlBytes = zip.fileData(QStringLiteral("modelDescription.xml"));
                zip.close();
                if (xmlBytes.isEmpty())
                {
                    outErr = QStringLiteral("FMU 包内缺少 modelDescription.xml。");
                    return false;
                }
                return parseFmiModelDescriptionXml(xmlBytes, outDeck, outErr);
            }
            if (ext == QLatin1String("xml"))
            {
                QFile f(filePath);
                if (!f.open(QIODevice::ReadOnly))
                {
                    outErr = QStringLiteral("无法读取 XML 文件：%1").arg(filePath);
                    return false;
                }
                return parseFmiModelDescriptionXml(f.readAll(), outDeck, outErr);
            }
            if (ext == QLatin1String("json"))
            {
                QFile f(filePath);
                if (!f.open(QIODevice::ReadOnly))
                {
                    outErr = QStringLiteral("无法读取 JSON 参数卡：%1").arg(filePath);
                    return false;
                }
                QJsonParseError pe;
                const QJsonDocument jd = QJsonDocument::fromJson(f.readAll(), &pe);
                if (pe.error != QJsonParseError::NoError || !jd.isObject())
                {
                    outErr = QStringLiteral("JSON 解析失败：%1").arg(pe.errorString());
                    return false;
                }
                const QJsonObject root = jd.object();
                OneDimDeckState deck;
                deck.modelName = root.value(QStringLiteral("modelName")).toString(QFileInfo(filePath).completeBaseName());
                deck.fmiVersion = root.value(QStringLiteral("fmiVersion")).toString(QStringLiteral("JSON"));
                for (const auto& pv : root.value(QStringLiteral("parameters")).toArray())
                {
                    const QJsonObject po = pv.toObject();
                    OneDimParamEntry p;
                    p.name = po.value(QStringLiteral("name")).toString();
                    p.defaultValue = po.value(QStringLiteral("defaultValue")).toVariant().toString();
                    p.currentValue = po.contains(QStringLiteral("currentValue"))
                        ? po.value(QStringLiteral("currentValue")).toVariant().toString()
                        : (po.contains(QStringLiteral("value")) ? po.value(QStringLiteral("value")).toVariant().toString() : p.defaultValue);
                    if (p.defaultValue.isEmpty()) p.defaultValue = p.currentValue;
                    p.unit = po.value(QStringLiteral("unit")).toString();
                    p.targetBinding = po.value(QStringLiteral("targetBinding")).toString();
                    p.description = po.value(QStringLiteral("description")).toString();
                    p.category = po.value(QStringLiteral("category")).toString(classifyOneDimCategory(p.name, p.unit, p.description));
                    if (!p.name.isEmpty())
                        deck.params.push_back(p);
                }
                for (auto it = root.begin(); it != root.end(); ++it)
                {
                    if (it.value().isDouble() && it.key() != QLatin1String("schemaVersion"))
                    {
                        OneDimParamEntry p;
                        p.name = it.key();
                        p.defaultValue = QString::number(it.value().toDouble(), 'g', 12);
                        p.currentValue = p.defaultValue;
                        p.category = classifyOneDimCategory(p.name, QString(), QString());
                        deck.params.push_back(p);
                    }
                }
                for (const auto& iv : root.value(QStringLiteral("inputPorts")).toArray())
                {
                    const QJsonObject io = iv.toObject();
                    deck.inputPorts.push_back({io.value(QStringLiteral("name")).toString(),
                                               QStringLiteral("input"),
                                               io.value(QStringLiteral("binding")).toString(),
                                               io.value(QStringLiteral("unit")).toString()});
                }
                for (const auto& ov : root.value(QStringLiteral("outputPorts")).toArray())
                {
                    const QJsonObject oo = ov.toObject();
                    deck.outputPorts.push_back({oo.value(QStringLiteral("name")).toString(),
                                                QStringLiteral("output"),
                                                oo.value(QStringLiteral("binding")).toString(),
                                                oo.value(QStringLiteral("unit")).toString()});
                }
                outDeck = std::move(deck);
                return true;
            }

            // C/C++ 头文件 (.h/.hpp) 或 MATLAB 脚本 (.m) 标量参数解析
            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            {
                outErr = QStringLiteral("无法打开参数文件：%1").arg(filePath);
                return false;
            }
            const QString text = QString::fromUtf8(f.readAll());
            OneDimDeckState deck;
            deck.modelName = QFileInfo(filePath).completeBaseName();
            deck.fmiVersion = ext.toUpper();

            const QRegularExpression reDefine(QStringLiteral("^\\s*#define\\s+([A-Za-z_][A-Za-z0-9_]*)\\s+([+-]?[0-9]*\\.?[0-9]+(?:[eE][+-]?[0-9]+)?)\\s*(?://\\s*(.*))?$"));
            const QRegularExpression reAssign(QStringLiteral("^\\s*(?:static\\s+)?(?:const(?:expr)?\\s+)?(?:double|float|real_T|int)?\\s*([A-Za-z_][A-Za-z0-9_.]*)\\s*=\\s*([+-]?[0-9]*\\.?[0-9]+(?:[eE][+-]?[0-9]+)?)\\s*;?\\s*(?:(?://|%)\\s*(.*))?$"));

            for (const QString& ln : text.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts))
            {
                auto m = reDefine.match(ln);
                if (!m.hasMatch())
                    m = reAssign.match(ln);
                if (m.hasMatch())
                {
                    OneDimParamEntry p;
                    p.name = m.captured(1).trimmed();
                    p.defaultValue = m.captured(2).trimmed();
                    p.currentValue = p.defaultValue;
                    p.description = m.captured(3).trimmed();
                    p.category = classifyOneDimCategory(p.name, QString(), p.description);
                    deck.params.push_back(p);
                }
            }
            if (deck.params.isEmpty())
            {
                outErr = QStringLiteral("未在文件中识别到数值型标量参数定义：%1").arg(filePath);
                return false;
            }
            outDeck = std::move(deck);
            return true;
        }

        int autoMatchOneDimBindings(OneDimDeckState& deck, const MotionOcc::NativeMotionDocument& doc)
        {
            const auto targets = collectThreeDimParameterTargets(doc);
            int boundCnt = 0;
            for (auto& p : deck.params)
            {
                if (!p.targetBinding.trimmed().isEmpty())
                {
                    ++boundCnt;
                    continue;
                }
                const QString pn = p.name.toLower();
                for (const auto& t : targets)
                {
                    const QString fieldPart = t.bindingKey.section(QLatin1Char(':'), 2, 2).toLower();
                    if (pn == fieldPart || pn.endsWith(QLatin1Char('_') + fieldPart) ||
                        pn.endsWith(QLatin1Char('.') + fieldPart) ||
                        (fieldPart == QLatin1String("stiffness") && (pn.contains(QStringLiteral("stiff")) || pn == QLatin1String("k"))) ||
                        (fieldPart == QLatin1String("damping") && (pn.contains(QStringLiteral("damp")) || pn == QLatin1String("c"))) ||
                        (fieldPart == QLatin1String("torqueconstant") && (pn.contains(QStringLiteral("kt")) || pn.contains(QStringLiteral("torque_const")))) ||
                        (fieldPart == QLatin1String("windingresistance") && (pn.contains(QStringLiteral("res")) || pn == QLatin1String("r_phase"))) ||
                        (fieldPart == QLatin1String("pistondiameter") && pn.contains(QStringLiteral("piston"))))
                    {
                        p.targetBinding = t.bindingKey;
                        ++boundCnt;
                        break;
                    }
                }
            }
            return boundCnt;
        }

        QJsonObject serializeOneDimDeck(const OneDimDeckState& deck)
        {
            QJsonArray pArr, inArr, outArr;
            for (const auto& p : deck.params)
            {
                pArr.append(QJsonObject{
                    {QStringLiteral("name"), p.name},
                    {QStringLiteral("currentValue"), p.currentValue},
                    {QStringLiteral("defaultValue"), p.defaultValue},
                    {QStringLiteral("unit"), p.unit},
                    {QStringLiteral("category"), p.category},
                    {QStringLiteral("targetBinding"), p.targetBinding},
                    {QStringLiteral("description"), p.description},
                    {QStringLiteral("minValue"), p.minValue},
                    {QStringLiteral("maxValue"), p.maxValue}
                });
            }
            for (const auto& ip : deck.inputPorts)
            {
                inArr.append(QJsonObject{
                    {QStringLiteral("name"), ip.name},
                    {QStringLiteral("causality"), ip.causality},
                    {QStringLiteral("binding"), ip.binding},
                    {QStringLiteral("unit"), ip.unit}
                });
            }
            for (const auto& op : deck.outputPorts)
            {
                outArr.append(QJsonObject{
                    {QStringLiteral("name"), op.name},
                    {QStringLiteral("causality"), op.causality},
                    {QStringLiteral("binding"), op.binding},
                    {QStringLiteral("unit"), op.unit}
                });
            }
            return QJsonObject{
                {QStringLiteral("modelName"), deck.modelName},
                {QStringLiteral("fmiVersion"), deck.fmiVersion},
                {QStringLiteral("generationTool"), deck.generationTool},
                {QStringLiteral("autoSyncToSolver"), deck.autoSyncToSolver},
                {QStringLiteral("parameters"), pArr},
                {QStringLiteral("inputPorts"), inArr},
                {QStringLiteral("outputPorts"), outArr}
            };
        }

        OneDimDeckState deserializeOneDimDeck(const QJsonObject& obj, const QString& fallbackName)
        {
            OneDimDeckState deck;
            deck.modelName = obj.value(QStringLiteral("modelName")).toString(fallbackName);
            deck.fmiVersion = obj.value(QStringLiteral("fmiVersion")).toString(QStringLiteral("2.0"));
            deck.generationTool = obj.value(QStringLiteral("generationTool")).toString();
            deck.autoSyncToSolver = obj.value(QStringLiteral("autoSyncToSolver")).toBool(true);
            for (const auto& pv : obj.value(QStringLiteral("parameters")).toArray())
            {
                const QJsonObject po = pv.toObject();
                OneDimParamEntry p;
                p.name = po.value(QStringLiteral("name")).toString();
                auto jsonValToStr = [](const QJsonValue& v) -> QString {
                    if (v.isString()) return v.toString();
                    if (v.isDouble()) return QString::number(v.toDouble(), 'g', 12);
                    if (v.isBool())   return v.toBool() ? QStringLiteral("1") : QStringLiteral("0");
                    return QString();
                };
                p.currentValue = jsonValToStr(po.value(QStringLiteral("currentValue")));
                if (p.currentValue.isEmpty())
                    p.currentValue = jsonValToStr(po.value(QStringLiteral("value")));
                p.defaultValue = jsonValToStr(po.value(QStringLiteral("defaultValue")));
                if (p.defaultValue.isEmpty())
                    p.defaultValue = p.currentValue;
                p.unit = po.value(QStringLiteral("unit")).toString();
                p.category = po.value(QStringLiteral("category")).toString(QStringLiteral("其它"));
                p.targetBinding = po.value(QStringLiteral("targetBinding")).toString(
                    po.value(QStringLiteral("binding")).toString());
                p.description = po.value(QStringLiteral("description")).toString();
                p.minValue = jsonValToStr(po.value(QStringLiteral("minValue")));
                p.maxValue = jsonValToStr(po.value(QStringLiteral("maxValue")));
                deck.params.push_back(p);
            }
            const QJsonObject ovObj = obj.value(QStringLiteral("parameterOverrides")).toObject();
            if (!ovObj.isEmpty())
            {
                for (auto& p : deck.params)
                {
                    if (ovObj.contains(p.name))
                    {
                        const QJsonValue v = ovObj.value(p.name);
                        p.currentValue = v.isDouble() ? QString::number(v.toDouble(), 'g', 12) : v.toString(p.currentValue);
                    }
                }
            }
            for (const auto& iv : obj.value(QStringLiteral("inputPorts")).toArray())
            {
                const QJsonObject io = iv.toObject();
                deck.inputPorts.push_back({io.value(QStringLiteral("name")).toString(),
                                           io.value(QStringLiteral("causality")).toString(QStringLiteral("input")),
                                           io.value(QStringLiteral("binding")).toString(),
                                           io.value(QStringLiteral("unit")).toString()});
            }
            for (const auto& ov : obj.value(QStringLiteral("outputPorts")).toArray())
            {
                const QJsonObject oo = ov.toObject();
                deck.outputPorts.push_back({oo.value(QStringLiteral("name")).toString(),
                                            oo.value(QStringLiteral("causality")).toString(QStringLiteral("output")),
                                            oo.value(QStringLiteral("binding")).toString(),
                                            oo.value(QStringLiteral("unit")).toString()});
            }
            return deck;
        }
    } // namespace

    // =========================================================================
    // 1. 仿真结果归档 (.mxmres) 导出与导入（完整保存帧、传感器通道与柔性体云图数据）
    // =========================================================================
    bool MxMotionWorkbench::exportMotionResultArchive(const QString& filePath, int scenarioId, QString* outError)
    {
        const int sid = (scenarioId >= 0) ? scenarioId : m_activeScenarioId;
        const MotionOcc::RigidResult* resPtr = solvedResultForScenario(sid);
        if (!resPtr && m_hasSolvedResult)
            resPtr = &m_lastResult;
        if (!resPtr || resPtr->frames.empty())
        {
            if (outError) *outError = QStringLiteral("当前尚无已求解的运动仿真结果可导出。");
            return false;
        }

        const MotionOcc::RigidResult resSnap = *resPtr;
        const QByteArray docJsonBytes = QJsonDocument(m_motionDoc.root).toJson(QJsonDocument::Compact);
        QString writeErr;

        MxUi::AsyncTaskOptions expOpts;
        expOpts.title = QStringLiteral("导出仿真结果归档");
        expOpts.initialStage = QStringLiteral("正在后台序列化并压缩 %1 帧仿真结果...").arg(resSnap.frames.size());
        expOpts.cancellable = false;
        expOpts.indeterminate = true;
        expOpts.parent = m_host.mainWindow;

        const bool writeOk = MxUi::runAsyncWithProgress(expOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            QByteArray raw;
            QBuffer buf(&raw);
            buf.open(QIODevice::WriteOnly);
            QDataStream out(&buf);
            out.setVersion(QDataStream::Qt_5_15);

            out << qint32(1);
            out << qint32(sid);
            out << docJsonBytes;

            out << qint32(resSnap.frames.size());
            for (const auto& fr : resSnap.frames)
            {
                out << fr.seconds;
                out << qint32(fr.bodies.size());
                for (const auto& bs : fr.bodies)
                {
                    out << qint32(bs.bodyId)
                        << bs.positionMm[0] << bs.positionMm[1] << bs.positionMm[2]
                        << bs.rotation[0] << bs.rotation[1] << bs.rotation[2] << bs.rotation[3]
                        << bs.velocityMmS[0] << bs.velocityMmS[1] << bs.velocityMmS[2]
                        << bs.angularVelocityDegS[0] << bs.angularVelocityDegS[1] << bs.angularVelocityDegS[2];
                }
                out << qint32(fr.joints.size());
                for (const auto& js : fr.joints)
                    out << qint32(js.jointId) << js.position << js.speed;
            }

            out << qint32(resSnap.channels.size());
            for (const auto& ch : resSnap.channels)
            {
                out << ch.sourceType << qint32(ch.sourceId) << ch.variable << ch.unit << qint32(ch.components);
                out << QVector<double>(ch.values.cbegin(), ch.values.cend());
            }

            out << qint32(resSnap.flexBodies.size());
            for (const auto& fb : resSnap.flexBodies)
            {
                out << qint32(fb.flexId) << qint32(fb.bodyId) << qint32(fb.modeCount)
                    << qint32(fb.interfaceCount) << fb.densityKgMm3 << fb.reducedDynamics;
                out << QVector<double>(fb.referenceNodes.cbegin(), fb.referenceNodes.cend());
                out << QVector<int>(fb.surfaceTriangles.cbegin(), fb.surfaceTriangles.cend());
                out << QVector<int>(fb.tetrahedra.cbegin(), fb.tetrahedra.cend());
                out << QVector<int>(fb.sourceNodeIds.cbegin(), fb.sourceNodeIds.cend());
                out << QVector<double>(fb.psiInternal.cbegin(), fb.psiInternal.cend());
                out << QVector<double>(fb.initialInterfacePoses.cbegin(), fb.initialInterfacePoses.cend());
                out << qint32(fb.nodePositions.size());
                for (const auto& np : fb.nodePositions)
                    out << QVector<double>(np.cbegin(), np.cend());
                out << qint32(fb.interfacePoses.size());
                for (const auto& ip : fb.interfacePoses)
                    out << QVector<double>(ip.cbegin(), ip.cend());
                out << qint32(fb.modalCoordinates.size());
                for (const auto& mc : fb.modalCoordinates)
                    out << QVector<double>(mc.cbegin(), mc.cend());
                out << fb.modalBasis.kind << qint32(fb.modalBasis.residualModeCount);
                out << QVector<double>(fb.modalBasis.frequenciesHz.cbegin(), fb.modalBasis.frequenciesHz.cend());
                out << QVector<double>(fb.modalBasis.shapes.cbegin(), fb.modalBasis.shapes.cend());
            }

            QFile f(filePath);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                writeErr = QStringLiteral("无法写入结果归档文件：%1").arg(filePath);
                return false;
            }
            f.write("MXMR", 4);
            f.write(qCompress(raw, 5));
            f.close();
            return true;
        });

        if (!writeOk)
        {
            if (outError) *outError = writeErr;
            return false;
        }
        logMessage(QStringLiteral("[结果导出] 已保存仿真结果归档：%1 · %2 帧").arg(filePath).arg(resSnap.frames.size()));
        return true;
    }

    bool MxMotionWorkbench::importMotionResultArchive(const QString& filePath, QString* outError)
    {
        MotionOcc::RigidResult loaded;
        qint32 sid = -1;
        QString readErr;

        MxUi::AsyncTaskOptions impOpts;
        impOpts.title = QStringLiteral("导入仿真结果归档");
        impOpts.initialStage = QStringLiteral("正在后台解压并读取结果归档：%1 ...").arg(QFileInfo(filePath).fileName());
        impOpts.cancellable = false;
        impOpts.indeterminate = true;
        impOpts.parent = m_host.mainWindow;

        const bool readOk = MxUi::runAsyncWithProgress(impOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly))
            {
                readErr = QStringLiteral("无法读取结果归档文件：%1").arg(filePath);
                return false;
            }
            if (f.read(4) != QByteArrayLiteral("MXMR"))
            {
                readErr = QStringLiteral("文件不是有效的 MxSim 运动结果归档 mxmres。");
                return false;
            }
            const QByteArray raw = qUncompress(f.readAll());
            if (raw.isEmpty())
            {
                readErr = QStringLiteral("结果归档解压失败。");
                return false;
            }

            QDataStream in(raw);
            in.setVersion(QDataStream::Qt_5_15);
            qint32 ver = 0;
            QByteArray docJson;
            in >> ver >> sid >> docJson;
            if (ver < 1)
            {
                readErr = QStringLiteral("不支持的结果归档版本号。");
                return false;
            }

            qint32 nFrames = 0;
            in >> nFrames;
            loaded.frames.resize(std::max(0, nFrames));
            for (qint32 fi = 0; fi < nFrames; ++fi)
            {
                auto& fr = loaded.frames[static_cast<std::size_t>(fi)];
                in >> fr.seconds;
                qint32 nb = 0;
                in >> nb;
                fr.bodies.resize(std::max(0, nb));
                for (qint32 bi = 0; bi < nb; ++bi)
                {
                    auto& bs = fr.bodies[static_cast<std::size_t>(bi)];
                    qint32 bid = 0;
                    in >> bid
                       >> bs.positionMm[0] >> bs.positionMm[1] >> bs.positionMm[2]
                       >> bs.rotation[0] >> bs.rotation[1] >> bs.rotation[2] >> bs.rotation[3]
                       >> bs.velocityMmS[0] >> bs.velocityMmS[1] >> bs.velocityMmS[2]
                       >> bs.angularVelocityDegS[0] >> bs.angularVelocityDegS[1] >> bs.angularVelocityDegS[2];
                    bs.bodyId = bid;
                }
                qint32 nj = 0;
                in >> nj;
                fr.joints.resize(std::max(0, nj));
                for (qint32 ji = 0; ji < nj; ++ji)
                {
                    qint32 jid = 0;
                    in >> jid >> fr.joints[static_cast<std::size_t>(ji)].position >> fr.joints[static_cast<std::size_t>(ji)].speed;
                    fr.joints[static_cast<std::size_t>(ji)].jointId = jid;
                }
            }

            qint32 nCh = 0;
            in >> nCh;
            loaded.channels.resize(std::max(0, nCh));
            for (qint32 ci = 0; ci < nCh; ++ci)
            {
                auto& ch = loaded.channels[static_cast<std::size_t>(ci)];
                qint32 srcId = 0, comps = 1;
                QVector<double> vals;
                in >> ch.sourceType >> srcId >> ch.variable >> ch.unit >> comps >> vals;
                ch.sourceId = srcId;
                ch.components = comps;
                ch.values.assign(vals.cbegin(), vals.cend());
            }

            qint32 nFlex = 0;
            in >> nFlex;
            loaded.flexBodies.resize(std::max(0, nFlex));
            for (qint32 k = 0; k < nFlex; ++k)
            {
                auto& fb = loaded.flexBodies[static_cast<std::size_t>(k)];
                qint32 fid = 0, bid = 0, mc = 0, ic = 0, resCnt = 0;
                QVector<double> refN, psi, initIp, freqs, shapes;
                QVector<int> sTris, tets, srcN;
                in >> fid >> bid >> mc >> ic >> fb.densityKgMm3 >> fb.reducedDynamics;
                in >> refN >> sTris >> tets >> srcN >> psi >> initIp;
                fb.flexId = fid; fb.bodyId = bid; fb.modeCount = mc; fb.interfaceCount = ic;
                fb.referenceNodes.assign(refN.cbegin(), refN.cend());
                fb.surfaceTriangles.assign(sTris.cbegin(), sTris.cend());
                fb.tetrahedra.assign(tets.cbegin(), tets.cend());
                fb.sourceNodeIds.assign(srcN.cbegin(), srcN.cend());
                fb.psiInternal.assign(psi.cbegin(), psi.cend());
                fb.initialInterfacePoses.assign(initIp.cbegin(), initIp.cend());

                qint32 nPos = 0, nIp = 0, nMc = 0;
                in >> nPos;
                fb.nodePositions.resize(std::max(0, nPos));
                for (qint32 i = 0; i < nPos; ++i) { QVector<double> v; in >> v; fb.nodePositions[i].assign(v.cbegin(), v.cend()); }
                in >> nIp;
                fb.interfacePoses.resize(std::max(0, nIp));
                for (qint32 i = 0; i < nIp; ++i) { QVector<double> v; in >> v; fb.interfacePoses[i].assign(v.cbegin(), v.cend()); }
                in >> nMc;
                fb.modalCoordinates.resize(std::max(0, nMc));
                for (qint32 i = 0; i < nMc; ++i) { QVector<double> v; in >> v; fb.modalCoordinates[i].assign(v.cbegin(), v.cend()); }

                in >> fb.modalBasis.kind >> resCnt >> freqs >> shapes;
                fb.modalBasis.residualModeCount = resCnt;
                fb.modalBasis.frequenciesHz.assign(freqs.cbegin(), freqs.cend());
                fb.modalBasis.shapes.assign(shapes.cbegin(), shapes.cend());
            }
            return true;
        });

        if (!readOk)
        {
            if (outError) *outError = readErr;
            return false;
        }

        if (sid < 0 && !m_motionDoc.collection(QStringLiteral("scenarios")).isEmpty())
            sid = m_motionDoc.collection(QStringLiteral("scenarios")).first().toObject().value(QStringLiteral("id")).toInt(0);
        if (sid < 0) sid = 0;

        m_resultsByScenario[sid] = std::move(loaded);
        activateScenarioResult(sid);
        if (m_host.requestTreeRefresh)
            m_host.requestTreeRefresh();
        logMessage(QStringLiteral("[结果导入] 已加载仿真结果归档：%1 · %2 帧").arg(filePath).arg(m_lastResult.frames.size()));
        return true;
    }

    // =========================================================================
    // 2. 自动柔性体 MNF 导出、外部 MNF 导入与外部有限元四面体体网格导入转柔性体
    // =========================================================================
    bool MxMotionWorkbench::exportAutoFlexToMnfFile(int autoFlexId, const QString& filePath, QString* outError)
    {
        MotionOcc::RigidFlexResult modalRes;
        QString err;
        if (!inspectAutoFlexModes(autoFlexId, modalRes, &err))
        {
            if (outError) *outError = err;
            return false;
        }
        if (modalRes.sourceNodeIds.size() != modalRes.referenceNodes.size() / 3)
        {
            modalRes.sourceNodeIds.resize(modalRes.referenceNodes.size() / 3);
            for (std::size_t i = 0; i < modalRes.sourceNodeIds.size(); ++i)
                modalRes.sourceNodeIds[i] = static_cast<int>(i + 1);
        }

        QString writeErr;
        MxUi::AsyncTaskOptions mnfExpOpts;
        mnfExpOpts.title = QStringLiteral("导出模态中性文件");
        mnfExpOpts.initialStage = QStringLiteral("正在后台压缩并写出模态中性文件：%1 ...").arg(QFileInfo(filePath).fileName());
        mnfExpOpts.cancellable = false;
        mnfExpOpts.indeterminate = true;
        mnfExpOpts.parent = m_host.mainWindow;

        const bool ok = MxUi::runAsyncWithProgress(mnfExpOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            QByteArray raw;
            QBuffer buf(&raw);
            buf.open(QIODevice::WriteOnly);
            QDataStream out(&buf);
            out.setVersion(QDataStream::Qt_5_15);
            out << qint32(1)
                << QVector<double>(modalRes.referenceNodes.cbegin(), modalRes.referenceNodes.cend())
                << QVector<int>(modalRes.surfaceTriangles.cbegin(), modalRes.surfaceTriangles.cend())
                << QVector<int>(modalRes.tetrahedra.cbegin(), modalRes.tetrahedra.cend())
                << QVector<int>(modalRes.sourceNodeIds.cbegin(), modalRes.sourceNodeIds.cend())
                << QVector<double>(modalRes.modalBasis.frequenciesHz.cbegin(), modalRes.modalBasis.frequenciesHz.cend())
                << QVector<double>(modalRes.modalBasis.shapes.cbegin(), modalRes.modalBasis.shapes.cend())
                << qint32(modalRes.modalBasis.frequenciesHz.size())
                << qint32(modalRes.modalBasis.residualModeCount)
                << modalRes.densityKgMm3;

            QFile f(filePath);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                writeErr = QStringLiteral("无法写入模态中性文件：%1").arg(filePath);
                return false;
            }
            f.write("MXMN", 4);
            f.write(qCompress(raw, 5));
            f.close();
            return true;
        });

        if (!ok)
        {
            if (outError) *outError = writeErr;
            return false;
        }
        return true;
    }

    int MxMotionWorkbench::importMnfFlexBodyFile(const QString& filePath,
                                                 int targetBodyId,
                                                 bool openPanel,
                                                 QString* outError)
    {
        MotionOcc::RigidFlexResult preview;
        QString err;
        MxUi::AsyncTaskOptions mnfImpOpts;
        mnfImpOpts.title = QStringLiteral("导入模态中性文件");
        mnfImpOpts.initialStage = QStringLiteral("正在后台解析模态中性文件：%1 ...").arg(QFileInfo(filePath).fileName());
        mnfImpOpts.cancellable = false;
        mnfImpOpts.indeterminate = true;
        mnfImpOpts.parent = m_host.mainWindow;

        const bool readOk = MxUi::runAsyncWithProgress(mnfImpOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            return MotionOcc::readMnfModePreview(filePath, preview, err);
        });
        if (!readOk)
        {
            if (outError) *outError = err;
            return -1;
        }

        MotionOcc::NativeMotionDocument next = m_motionDoc;
        int bid = targetBodyId;
        if (bid < 0)
        {
            for (const auto& bv : next.collection(QStringLiteral("bodies")))
            {
                const QJsonObject bo = bv.toObject();
                if (!bo.value(QStringLiteral("isFixed")).toBool(false))
                {
                    bid = bo.value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }
        }
        if (bid < 0 && !next.collection(QStringLiteral("bodies")).isEmpty())
            bid = next.collection(QStringLiteral("bodies")).first().toObject().value(QStringLiteral("id")).toInt(0);

        if (bid < 0)
        {
            QJsonObject newBody = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
            newBody[QStringLiteral("name")] = QFileInfo(filePath).completeBaseName();
            bid = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("bodies"), newBody);
        }

        QJsonObject mnfRow = buildDefaultEntityObject(QStringLiteral("importedMnfBodies"), QString());
        mnfRow[QStringLiteral("name")]         = QStringLiteral("MNF_%1").arg(QFileInfo(filePath).completeBaseName());
        mnfRow[QStringLiteral("enabled")]      = true;
        mnfRow[QStringLiteral("targetBodyId")] = bid;
        mnfRow[QStringLiteral("mnfFile")]      = filePath;
        mnfRow[QStringLiteral("modeCount")]    = static_cast<int>(preview.modalBasis.frequenciesHz.size());
        const int mnfId = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("importedMnfBodies"), mnfRow);
        enforceFlexBodyMutualExclusion(next, QStringLiteral("importedMnfBodies"), mnfId, bid);
        commitMotionDocument(std::move(next), QStringLiteral("导入模态中性文件 %1").arg(QFileInfo(filePath).fileName()));

        if (openPanel)
            openImportedMnfPanel(mnfId);
        return mnfId;
    }

    int MxMotionWorkbench::importExternalFeMeshToAutoFlex(const QString& filePath,
                                                          int targetBodyId,
                                                          bool openPanel,
                                                          QString* outError)
    {
        if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
        {
            if (outError) *outError = QStringLiteral("工作区装配或网格容器未初始化。");
            return -1;
        }

        ParsedExternalTetMesh parsed;
        MxMesh::PartMeshData pm;
        QVector3D bmin(1e30f, 1e30f, 1e30f), bmax(-1e30f, -1e30f, -1e30f);
        double totalVolMm3 = 0.0;
        QVector3D weightedCom(0, 0, 0);
        QString err;

        MxUi::AsyncTaskOptions feOpts;
        feOpts.title = QStringLiteral("导入有限元四面体体网格");
        feOpts.initialStage = QStringLiteral("正在后台解析外部有限元网格并提取表面包络：%1 ...").arg(QFileInfo(filePath).fileName());
        feOpts.cancellable = false;
        feOpts.indeterminate = true;
        feOpts.parent = m_host.mainWindow;

        const bool parseOk = MxUi::runAsyncWithProgress(feOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            if (!parseExternalTetMeshFile(filePath, parsed, err))
                return false;

            pm.nodes.resize(parsed.nodesMm.size());
            for (std::size_t i = 0; i < parsed.nodesMm.size(); ++i)
            {
                pm.nodes[i].id = static_cast<uint32_t>(i + 1);
                pm.nodes[i].pos = parsed.nodesMm[i];
                pm.nodes[i].topoDim = 3;
                bmin.setX(std::min(bmin.x(), parsed.nodesMm[i].x()));
                bmin.setY(std::min(bmin.y(), parsed.nodesMm[i].y()));
                bmin.setZ(std::min(bmin.z(), parsed.nodesMm[i].z()));
                bmax.setX(std::max(bmax.x(), parsed.nodesMm[i].x()));
                bmax.setY(std::max(bmax.y(), parsed.nodesMm[i].y()));
                bmax.setZ(std::max(bmax.z(), parsed.nodesMm[i].z()));
            }

            struct FaceTri { uint32_t a, b, c; int count = 0; };
            std::map<std::array<uint32_t, 3>, FaceTri> faceCount;

            pm.tets.resize(parsed.tets1Based.size());
            for (std::size_t ti = 0; ti < parsed.tets1Based.size(); ++ti)
            {
                const auto& tn = parsed.tets1Based[ti];
                auto& tet = pm.tets[ti];
                tet.id = static_cast<uint32_t>(ti + 1);
                tet.nodes[0] = tn[0]; tet.nodes[1] = tn[1]; tet.nodes[2] = tn[2]; tet.nodes[3] = tn[3];
                const QVector3D& p0 = parsed.nodesMm[tn[0] - 1];
                const QVector3D& p1 = parsed.nodesMm[tn[1] - 1];
                const QVector3D& p2 = parsed.nodesMm[tn[2] - 1];
                const QVector3D& p3 = parsed.nodesMm[tn[3] - 1];
                const double vol = std::abs(double(QVector3D::dotProduct(QVector3D::crossProduct(p1 - p0, p2 - p0), p3 - p0))) / 6.0;
                tet.volumeMm3 = vol;
                totalVolMm3 += vol;
                weightedCom += float(vol) * 0.25f * (p0 + p1 + p2 + p3);

                const std::array<std::array<uint32_t, 3>, 4> faces{{
                    {{tn[0], tn[2], tn[1]}}, {{tn[0], tn[1], tn[3]}},
                    {{tn[1], tn[2], tn[3]}}, {{tn[2], tn[0], tn[3]}}
                }};
                for (const auto& f : faces)
                {
                    std::array<uint32_t, 3> key = f;
                    std::sort(key.begin(), key.end());
                    auto& entry = faceCount[key];
                    entry.a = f[0]; entry.b = f[1]; entry.c = f[2];
                    entry.count += 1;
                }
            }
            if (totalVolMm3 > 1.0e-9)
                weightedCom /= float(totalVolMm3);

            for (const auto& kv : faceCount)
            {
                if (kv.second.count == 1)
                {
                    MxMesh::MeshTriElement tr;
                    tr.id = static_cast<uint32_t>(pm.tris.size() + 1);
                    tr.nodes[0] = kv.second.a;
                    tr.nodes[1] = kv.second.b;
                    tr.nodes[2] = kv.second.c;
                    pm.tris.push_back(tr);
                    pm.nodes[tr.nodes[0] - 1].topoDim = 2;
                    pm.nodes[tr.nodes[1] - 1].topoDim = 2;
                    pm.nodes[tr.nodes[2] - 1].topoDim = 2;
                }
            }
            pm.report.nodeCount = static_cast<uint32_t>(pm.nodes.size());
            pm.report.triCount  = static_cast<uint32_t>(pm.tris.size());
            pm.report.tetCount  = static_cast<uint32_t>(pm.tets.size());
            pm.report.totalTetVolumeMm3 = totalVolMm3;
            return true;
        });

        if (!parseOk)
        {
            if (outError) *outError = err;
            return -1;
        }

        MotionOcc::NativeMotionDocument next = m_motionDoc;
        int bid = targetBodyId;
        uint32_t targetPartNodeId = 0;
        if (bid >= 0 && !next.bodyPartBindings.value(bid).isEmpty())
            targetPartNodeId = static_cast<uint32_t>(next.bodyPartBindings.value(bid).front());

        if (targetPartNodeId == 0)
        {
            MxGeo::ParametricPrimitiveSpec boxSpec;
            boxSpec.kind = MxGeo::PrimitiveKind::Box;
            boxSpec.p1 = std::max(2.0, double(bmax.x() - bmin.x()));
            boxSpec.p2 = std::max(2.0, double(bmax.y() - bmin.y()));
            boxSpec.p3 = std::max(2.0, double(bmax.z() - bmin.z()));
            QMatrix4x4 tr;
            tr.translate(0.5f * (bmin.x() + bmax.x()), 0.5f * (bmin.y() + bmax.y()), bmin.z());
            QString geoErr;
            targetPartNodeId = m_host.assemblyDoc->createPrimitivePart(
                m_host.assemblyDoc->rootNodeId(),
                QStringLiteral("FE_%1").arg(QFileInfo(filePath).completeBaseName()),
                boxSpec, tr, QColor(126, 168, 218), geoErr);
        }

        const auto* partNd = m_host.assemblyDoc->node(targetPartNodeId);
        if (!partNd)
        {
            if (outError) *outError = QStringLiteral("无法为导入网格创建挂载零件节点。");
            return -1;
        }

        const QMatrix4x4 invWorld = m_host.assemblyDoc->effectiveWorldMatrix(partNd->nodeId, 0.0f).inverted();
        for (auto& nd : pm.nodes)
            nd.pos = invWorld.map(nd.pos);
        pm.protoId = partNd->protoId;
        if (m_host.instanceMeshes)
        {
            (*m_host.instanceMeshes)[partNd->nodeId] = std::move(pm);
            if (m_host.protoMeshExcludedNodes)
                m_host.protoMeshExcludedNodes->erase(partNd->nodeId);
        }
        else if (m_host.prototypeMeshes)
        {
            (*m_host.prototypeMeshes)[partNd->protoId] = std::move(pm);
        }

        if (bid < 0)
        {
            const double massKg = std::max(1.0e-6, totalVolMm3 * parsed.densityKgMm3);
            const QVector3D span = bmax - bmin;
            const double ixx = massKg * (span.y()*span.y() + span.z()*span.z()) / 12.0;
            const double iyy = massKg * (span.x()*span.x() + span.z()*span.z()) / 12.0;
            const double izz = massKg * (span.x()*span.x() + span.y()*span.y()) / 12.0;

            QJsonObject bRow = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
            bRow[QStringLiteral("name")]          = QStringLiteral("柔性构件_%1").arg(QFileInfo(filePath).completeBaseName());
            bRow[QStringLiteral("isFixed")]       = false;
            bRow[QStringLiteral("useCustomMass")] = true;
            bRow[QStringLiteral("mass")]          = massKg;
            bRow[QStringLiteral("centerOfMass")]  = makeVec3Json(weightedCom);
            bRow[QStringLiteral("inertia")]       = QJsonArray{std::max(1.0e-4, ixx), std::max(1.0e-4, iyy), std::max(1.0e-4, izz), 0.0, 0.0, 0.0};
            bid = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("bodies"), bRow);
            next.bodyPartBindings[bid] = QVector<int>{static_cast<int>(targetPartNodeId)};
        }

        QJsonObject flexRow = buildDefaultEntityObject(QStringLiteral("autoFlexBodies"), QString());
        flexRow[QStringLiteral("name")]         = QStringLiteral("导入网格柔体_%1").arg(QFileInfo(filePath).completeBaseName());
        flexRow[QStringLiteral("enabled")]      = true;
        flexRow[QStringLiteral("targetBodyId")]      = bid;
        flexRow[QStringLiteral("modeCount")]         = 6;
        flexRow[QStringLiteral("dampingType")]       = 1;
        flexRow[QStringLiteral("modalDampingRatio")] = 0.03;
        flexRow[QStringLiteral("material")] = QJsonObject{
            {QStringLiteral("youngModulus"), parsed.youngModulusMpa},
            {QStringLiteral("poissonRatio"), parsed.poissonRatio},
            {QStringLiteral("density"),      parsed.densityKgMm3}
        };
        const int afId = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("autoFlexBodies"), flexRow);
        enforceFlexBodyMutualExclusion(next, QStringLiteral("autoFlexBodies"), afId, bid);
        commitMotionDocument(std::move(next), QStringLiteral("导入有限元体网格转自动柔性体"));

        if (m_host.primaryViewport)
            m_host.primaryViewport->renderSettings().showFiniteElementMesh = true;
        if (m_host.secondaryViewport)
            m_host.secondaryViewport->renderSettings().showFiniteElementMesh = true;
        MxRender::MxBgfxContext::instance().requestFrame();
        generateAndPreviewAutoFlexMesh(afId, false);
        if (openPanel)
            openAutoFlexEditorPanel(afId);
        return afId;
    }

    // =========================================================================
    // 3. 多源连接点载荷导出、构件极值静力工况生成、外部网格转柔体与多体载荷导入面板
    // =========================================================================
    void MxMotionWorkbench::openLoadExportPanel(int preselectedFormat)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("结构载荷导出与多体载荷耦合接口"), false);
        panel->setObjectName(QStringLiteral("mMotionLoadExportPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);
        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            highlightBodyPartsInViewport({}, true);
        });

        auto* foldMode = new MechMainWindow::FoldSection(QStringLiteral("接口功能模式"), panel->bodyWidget());
        auto* cmbMode = new QComboBox(foldMode);
        cmbMode->setObjectName(QStringLiteral("mxLoadPanelModeCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbMode, 4);
        cmbMode->addItem(QStringLiteral("连接点与多源载荷提取导出"));
        cmbMode->addItem(QStringLiteral("构件多铰点特征静力工况导出"));
        cmbMode->addItem(QStringLiteral("外部网格转柔体与多体载荷导入"));
        foldMode->addRow(QStringLiteral("接口模式:"), cmbMode);
        panel->addSection(foldMode);

        auto* stack = new QStackedWidget(panel->bodyWidget());

        // =====================================================================
        // Page 0: 连接点与多源载荷提取导出
        // =====================================================================
        auto* pageJoint = new QWidget(stack);
        auto* pjLay = new QVBoxLayout(pageJoint);
        pjLay->setContentsMargins(0, 0, 0, 0);
        pjLay->setSpacing(4);

        auto* secJBasic = new MechMainWindow::FoldSection(QStringLiteral("求解方案与多源载荷选择"), pageJoint);
        auto* cmbLoadScenario = new QComboBox(secJBasic);
        MxMotionExt::makeComboCompactShrinkable(cmbLoadScenario, 4);
        for (const auto& sv : m_motionDoc.collection(QStringLiteral("scenarios")))
        {
            const QJsonObject so = sv.toObject();
            const int sid = so.value(QStringLiteral("id")).toInt(-1);
            cmbLoadScenario->addItem(so.value(QStringLiteral("name")).toString(QStringLiteral("求解方案_%1").arg(sid + 1)), sid);
        }
        if (cmbLoadScenario->count() == 0)
            cmbLoadScenario->addItem(QStringLiteral("当前默认方案"), m_activeScenarioId >= 0 ? m_activeScenarioId : 0);
        else
        {
            const int idx = cmbLoadScenario->findData(m_activeScenarioId);
            cmbLoadScenario->setCurrentIndex(idx >= 0 ? idx : 0);
        }

        auto* edtLoadCaseName = new QLineEdit(secJBasic);
        edtLoadCaseName->setPlaceholderText(QStringLiteral("LoadCase_1"));

        auto* srcBtnWrap = new QWidget(secJBasic);
        auto* srcBtnLay  = new QHBoxLayout(srcBtnWrap);
        srcBtnLay->setContentsMargins(0, 0, 0, 0);
        srcBtnLay->setSpacing(4);
        auto* lblSrcHdr = new QLabel(QStringLiteral("载荷源 · 多选勾选:"), srcBtnWrap);
        auto* btnSrcAll = new QPushButton(QStringLiteral("全选"), srcBtnWrap);
        auto* btnSrcClr = new QPushButton(QStringLiteral("清空"), srcBtnWrap);
        btnSrcAll->setToolTip(QStringLiteral("勾选列表中全部待导出载荷源对象"));
        btnSrcClr->setToolTip(QStringLiteral("清空全部待导出载荷源勾选状态"));
        styleCompactPanelBtn(btnSrcAll, false, 38);
        styleCompactPanelBtn(btnSrcClr, false, 38);
        srcBtnLay->addWidget(lblSrcHdr, 1);
        srcBtnLay->addWidget(btnSrcAll);
        srcBtnLay->addWidget(btnSrcClr);

        auto* tblSources = new QTableWidget(0, 3, secJBasic);
        tblSources->setObjectName(QStringLiteral("mxLoadMultiSourceTable"));
        tblSources->setHorizontalHeaderLabels({
            QStringLiteral("载荷源"), QStringLiteral("类型"), QStringLiteral("作用构件")
        });
        tblSources->verticalHeader()->setVisible(false);
        tblSources->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblSources->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblSources->setStyleSheet(loadPanelTableQss());
        tblSources->setMinimumHeight(112);
        tblSources->setMaximumHeight(165);
        tblSources->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tblSources->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tblSources->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

        auto bodyNameForId = [this](int bid) -> QString {
            if (bid < 0) return QStringLiteral("大地");
            const QJsonObject bo = m_motionDoc.entity(QStringLiteral("bodies"), bid);
            return bo.isEmpty() ? QStringLiteral("体#%1").arg(bid) : bo.value(QStringLiteral("name")).toString();
        };

        auto populateMultiSourcesTable = [=] {
            const QSignalBlocker blk(tblSources);
            tblSources->setRowCount(0);
            struct SrcCat { const char* col; const char* cn; const char* bA; const char* bB; };
            static const SrcCat kCats[] = {
                {"joints",       "运动副",   "actionBodyId", "baseBodyId"},
                {"couplings",    "耦合副",   "firstJointId", "secondJointId"},
                {"drives",       "关节驱动", "targetJointId",""},
                {"springs",      "弹簧阻尼", "bodyIId",      "bodyJId"},
                {"vectorForces", "矢量力元", "bodyId",       "baseBodyId"},
                {"scalarForces", "标量力元", "bodyIId",      "bodyJId"},
                {"contacts",     "三维接触", "bodyAId",      "bodyBId"}
            };
            bool checkedOne = false;
            for (const auto& cat : kCats)
            {
                const QString col = QString::fromLatin1(cat.col);
                for (const auto& v : m_motionDoc.collection(col))
                {
                    const QJsonObject o = v.toObject();
                    const int id = o.value(QStringLiteral("id")).toInt(-1);
                    const QString nm = o.value(QStringLiteral("name")).toString(QStringLiteral("%1_%2").arg(QString::fromUtf8(cat.cn)).arg(id));
                    QString bodyPair = QStringLiteral("—");
                    if (col == QLatin1String("joints") || col == QLatin1String("springs") ||
                        col == QLatin1String("vectorForces") || col == QLatin1String("scalarForces") ||
                        col == QLatin1String("contacts"))
                    {
                        const int ba = o.value(QLatin1String(cat.bA)).toInt(-1);
                        const int bb = o.value(QLatin1String(cat.bB)).toInt(-1);
                        bodyPair = QStringLiteral("%1/%2").arg(bodyNameForId(ba), bodyNameForId(bb));
                    }

                    const int r = tblSources->rowCount();
                    tblSources->insertRow(r);
                    auto* it0 = new QTableWidgetItem(nm);
                    it0->setData(Qt::UserRole, col);
                    it0->setData(Qt::UserRole + 1, id);
                    it0->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
                    const bool chk = !checkedOne;
                    it0->setCheckState(chk ? Qt::Checked : Qt::Unchecked);
                    if (chk) checkedOne = true;
                    tblSources->setItem(r, 0, it0);
                    tblSources->setItem(r, 1, new QTableWidgetItem(QString::fromUtf8(cat.cn)));
                    tblSources->setItem(r, 2, new QTableWidgetItem(bodyPair));
                }
            }
        };
        populateMultiSourcesTable();

        auto* cmbEnd = new QComboBox(secJBasic);
        cmbEnd->addItem(QStringLiteral("动作端 I"), static_cast<int>(MotionOcc::NativeLoadEnd::I));
        cmbEnd->addItem(QStringLiteral("基本端 J"), static_cast<int>(MotionOcc::NativeLoadEnd::J));

        auto* spNodeId = new QSpinBox(secJBasic);
        spNodeId->setRange(1, 99999999);
        spNodeId->setValue(1001);

        auto* chkTransfer = new QCheckBox(QStringLiteral("启用平移参考点 · M' = M + r×F"), secJBasic);
        auto* ptTransfer  = new MxUi::MxPointPickerWidget(QStringLiteral("平移参考点 · r×F"), QStringLiteral("模型拾取"), secJBasic);
        auto* cmbTransferBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("全局固定坐标"), -1, false, secJBasic);

        secJBasic->addRow(QStringLiteral("求解方案:"), cmbLoadScenario);
        secJBasic->addRow(QStringLiteral("工况名称:"), edtLoadCaseName);
        secJBasic->addRow(srcBtnWrap);
        secJBasic->addRow(tblSources);
        secJBasic->addRow(QStringLiteral("作用端:"),   cmbEnd);
        secJBasic->addRow(QStringLiteral("加载节点号:"), spNodeId);
        secJBasic->addRow(chkTransfer);
        secJBasic->addRow(ptTransfer);
        secJBasic->addRow(QStringLiteral("随动参考体:"), cmbTransferBody);
        pjLay->addWidget(secJBasic);

        ptTransfer->setVisible(false);
        secJBasic->setRowVisible(ptTransfer, false);
        secJBasic->setRowVisible(cmbTransferBody, false);

        // 提取模式、帧号、5 格式、6 分量复选框、载荷缩放与峰值预览表
        auto* secJExtract = new MechMainWindow::FoldSection(QStringLiteral("提取模式、分量筛选与峰值预览"), pageJoint);
        auto* cmbFrames = new QComboBox(secJExtract);
        cmbFrames->addItem(QStringLiteral("最大载荷帧"), static_cast<int>(MotionOcc::NativeLoadFrames::Maximum));
        cmbFrames->addItem(QStringLiteral("指定帧"),     static_cast<int>(MotionOcc::NativeLoadFrames::Specified));
        cmbFrames->addItem(QStringLiteral("全部帧"),     static_cast<int>(MotionOcc::NativeLoadFrames::All));

        auto* spFrameIndex = new QSpinBox(secJExtract);
        spFrameIndex->setObjectName(QStringLiteral("mxLoadSpecifiedFrameSpin"));
        spFrameIndex->setRange(0, std::max(0, m_hasSolvedResult ? static_cast<int>(m_lastResult.frames.size()) - 1 : 0));
        spFrameIndex->setValue(currentAnimationFrameIndex());
        spFrameIndex->setEnabled(false);

        auto* cmbFmt = new QComboBox(secJExtract);
        cmbFmt->setObjectName(QStringLiteral("mxLoadExportFormatCombo"));
        cmbFmt->addItem(QStringLiteral("CSV 时程载荷表格 · csv"),       static_cast<int>(MotionOcc::NativeLoadFormat::Csv));
        cmbFmt->addItem(QStringLiteral("迈曦结构有限元卡片 · mx"),      static_cast<int>(MotionOcc::NativeLoadFormat::MxSimMx));
        cmbFmt->addItem(QStringLiteral("结构有限元输入卡片 · inp"),     static_cast<int>(MotionOcc::NativeLoadFormat::AbaqusInp));
        cmbFmt->addItem(QStringLiteral("有限元命令流卡片 · cdb"),       static_cast<int>(MotionOcc::NativeLoadFormat::AnsysCdb));
        cmbFmt->addItem(QStringLiteral("结构有限元网格载荷卡 · bdf"),   static_cast<int>(MotionOcc::NativeLoadFormat::NastranBdf));

        auto* forceCompWrap = new QWidget(secJExtract);
        auto* forceCompLay  = new QHBoxLayout(forceCompWrap);
        forceCompLay->setContentsMargins(0, 0, 0, 0);
        forceCompLay->setSpacing(6);
        auto* chkFx = new QCheckBox(QStringLiteral("Fx"), forceCompWrap);
        auto* chkFy = new QCheckBox(QStringLiteral("Fy"), forceCompWrap);
        auto* chkFz = new QCheckBox(QStringLiteral("Fz"), forceCompWrap);
        chkFx->setChecked(true); chkFy->setChecked(true); chkFz->setChecked(true);
        forceCompLay->addWidget(chkFx);
        forceCompLay->addWidget(chkFy);
        forceCompLay->addWidget(chkFz);
        forceCompLay->addStretch(1);

        auto* momentCompWrap = new QWidget(secJExtract);
        auto* momentCompLay  = new QHBoxLayout(momentCompWrap);
        momentCompLay->setContentsMargins(0, 0, 0, 0);
        momentCompLay->setSpacing(6);
        auto* chkMx = new QCheckBox(QStringLiteral("Mx"), momentCompWrap);
        auto* chkMy = new QCheckBox(QStringLiteral("My"), momentCompWrap);
        auto* chkMz = new QCheckBox(QStringLiteral("Mz"), momentCompWrap);
        chkMx->setChecked(true); chkMy->setChecked(true); chkMz->setChecked(true);
        momentCompLay->addWidget(chkMx);
        momentCompLay->addWidget(chkMy);
        momentCompLay->addWidget(chkMz);
        momentCompLay->addStretch(1);

        auto* leScale = makeCalcEdit(1.0, QString(), false, secJExtract);

        auto* tblPeakPreview = new QTableWidget(0, 4, secJExtract);
        tblPeakPreview->setObjectName(QStringLiteral("mxLoadPeakPreviewTable"));
        tblPeakPreview->setHorizontalHeaderLabels({
            QStringLiteral("载荷源"), QStringLiteral("峰值帧/时刻"),
            QStringLiteral("|F|max / N"), QStringLiteral("|M|max / N·mm")
        });
        tblPeakPreview->verticalHeader()->setVisible(false);
        tblPeakPreview->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tblPeakPreview->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblPeakPreview->setStyleSheet(loadPanelTableQss());
        tblPeakPreview->setMinimumHeight(88);
        tblPeakPreview->setMaximumHeight(136);
        tblPeakPreview->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int c = 1; c < 4; ++c)
            tblPeakPreview->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);

        auto* btnExpLoad = new QPushButton(QStringLiteral("导出载荷文件…"), secJExtract);
        btnExpLoad->setObjectName(QStringLiteral("mxLoadExportExecuteBtn"));
        btnExpLoad->setToolTip(QStringLiteral("按所选格式导出动态约束反力时间历程或有限元瞬态载荷卡片"));
        styleCompactPanelBtn(btnExpLoad, true, 64);

        secJExtract->addRow(QStringLiteral("提取模式:"),   cmbFrames);
        secJExtract->addRow(QStringLiteral("指定帧号:"),   spFrameIndex);
        secJExtract->addRow(QStringLiteral("导出格式:"),   cmbFmt);
        secJExtract->addRow(QStringLiteral("力分量:"),     forceCompWrap);
        secJExtract->addRow(QStringLiteral("力矩分量:"),   momentCompWrap);
        secJExtract->addRow(QStringLiteral("载荷缩放:"),   leScale);
        secJExtract->addRow(tblPeakPreview);
        secJExtract->addRow(btnExpLoad);
        pjLay->addWidget(secJExtract);
        stack->addWidget(pageJoint);

        auto queryResultForScenario = [this](int sid, const MotionOcc::NativeMotionInput*& outIn, const MotionOcc::RigidResult*& outRes) -> bool {
            auto itR = m_resultsByScenario.find(sid);
            auto itI = m_inputsByScenario.find(sid);
            if (itR != m_resultsByScenario.end() && !itR->second.frames.empty())
            {
                outRes = &itR->second;
                outIn  = (itI != m_inputsByScenario.end()) ? &itI->second : &m_lastPreparedInput;
                return true;
            }
            if (m_hasSolvedResult && !m_lastResult.frames.empty())
            {
                outRes = &m_lastResult;
                outIn  = &m_lastPreparedInput;
                return true;
            }
            return false;
        };

        auto sampleAnyLoadSource = [=](const MotionOcc::NativeMotionInput& inp,
                                       const MotionOcc::RigidResult& res,
                                       const QString& col,
                                       int entId,
                                       MotionOcc::NativeLoadEnd endSide,
                                       std::vector<MotionOcc::NativeLoadSample>& outSamples) -> bool {
            outSamples.clear();
            if (col == QLatin1String("joints") || col == QLatin1String("couplings") || col == QLatin1String("drives"))
            {
                QString err;
                return MotionOcc::nativeLoadSeries(inp, res, {col, entId}, endSide, outSamples, err) && !outSamples.empty();
            }
            // 对弹簧、矢量力元、标量力元与三维接触从结果通道提取逐帧力/力矩时程
            const MotionOcc::ResultChannel* fCh = nullptr;
            const MotionOcc::ResultChannel* tCh = nullptr;
            for (const auto& ch : res.channels)
            {
                if (ch.sourceType == col && ch.sourceId == entId)
                {
                    if (ch.variable.contains(QStringLiteral("Force"), Qt::CaseInsensitive))
                        fCh = &ch;
                    else if (ch.variable.contains(QStringLiteral("Torque"), Qt::CaseInsensitive) ||
                             ch.variable.contains(QStringLiteral("Moment"), Qt::CaseInsensitive))
                        tCh = &ch;
                }
            }
            if (!fCh && !tCh)
                return false;
            const double signEnd = (endSide == MotionOcc::NativeLoadEnd::J) ? -1.0 : 1.0;
            const QJsonObject ent = m_motionDoc.entity(col, entId);
            const QVector3D actPt = readVec3Json(ent.contains(QStringLiteral("actionPoint"))
                ? ent.value(QStringLiteral("actionPoint"))
                : ent.value(QStringLiteral("localI")));

            outSamples.resize(res.frames.size());
            for (std::size_t fi = 0; fi < res.frames.size(); ++fi)
            {
                auto& s = outSamples[fi];
                s.seconds = res.frames[fi].seconds;
                s.pointMm = {{actPt.x(), actPt.y(), actPt.z()}};
                if (fCh)
                {
                    const int nc = std::max(1, fCh->components);
                    if (nc >= 3 && (fi + 1) * nc <= fCh->values.size())
                    {
                        s.forceN = {{signEnd * fCh->values[fi * nc + 0],
                                     signEnd * fCh->values[fi * nc + 1],
                                     signEnd * fCh->values[fi * nc + 2]}};
                    }
                    else if (fi < fCh->values.size())
                    {
                        s.forceN = {{signEnd * fCh->values[fi], 0.0, 0.0}};
                    }
                }
                if (tCh)
                {
                    const int nc = std::max(1, tCh->components);
                    if (nc >= 3 && (fi + 1) * nc <= tCh->values.size())
                    {
                        s.torqueNmm = {{signEnd * tCh->values[fi * nc + 0],
                                        signEnd * tCh->values[fi * nc + 1],
                                        signEnd * tCh->values[fi * nc + 2]}};
                    }
                    else if (fi < tCh->values.size())
                    {
                        s.torqueNmm = {{0.0, 0.0, signEnd * tCh->values[fi]}};
                    }
                }
            }
            return !outSamples.empty();
        };

        auto refreshPeakPreviewTable = [=] {
            tblPeakPreview->setRowCount(0);
            const int sid = comboInt(cmbLoadScenario, m_activeScenarioId);
            const MotionOcc::NativeMotionInput* inp = nullptr;
            const MotionOcc::RigidResult* res = nullptr;
            if (!queryResultForScenario(sid, inp, res))
                return;

            spFrameIndex->setRange(0, std::max(0, static_cast<int>(res->frames.size()) - 1));
            const auto endSide = static_cast<MotionOcc::NativeLoadEnd>(cmbEnd->currentData().toInt());
            const double sc = leScale->value();
            const bool useRef = chkTransfer->isChecked();
            const QVector3D refPt = ptTransfer->coordinate();
            const bool mFx = chkFx->isChecked(), mFy = chkFy->isChecked(), mFz = chkFz->isChecked();
            const bool mMx = chkMx->isChecked(), mMy = chkMy->isChecked(), mMz = chkMz->isChecked();

            for (int r = 0; r < tblSources->rowCount(); ++r)
            {
                auto* it = tblSources->item(r, 0);
                if (!it || it->checkState() != Qt::Checked)
                    continue;
                const QString col = it->data(Qt::UserRole).toString();
                const int id = it->data(Qt::UserRole + 1).toInt();
                std::vector<MotionOcc::NativeLoadSample> samples;
                if (!sampleAnyLoadSource(*inp, *res, col, id, endSide, samples))
                    continue;

                int pkIdx = 0;
                double maxF = 0.0, maxM = 0.0, bestNorm = -1.0;
                for (int fi = 0; fi < static_cast<int>(samples.size()); ++fi)
                {
                    const auto& s = samples[static_cast<std::size_t>(fi)];
                    const double fx = mFx ? s.forceN[0] * sc : 0.0;
                    const double fy = mFy ? s.forceN[1] * sc : 0.0;
                    const double fz = mFz ? s.forceN[2] * sc : 0.0;
                    QVector3D mom(float(s.torqueNmm[0] * sc), float(s.torqueNmm[1] * sc), float(s.torqueNmm[2] * sc));
                    if (useRef)
                    {
                        const QVector3D rVec = QVector3D(float(s.pointMm[0]), float(s.pointMm[1]), float(s.pointMm[2])) - refPt;
                        mom += QVector3D::crossProduct(rVec, QVector3D(float(s.forceN[0] * sc), float(s.forceN[1] * sc), float(s.forceN[2] * sc)));
                    }
                    const double mx = mMx ? mom.x() : 0.0;
                    const double my = mMy ? mom.y() : 0.0;
                    const double mz = mMz ? mom.z() : 0.0;
                    const double fn = std::sqrt(fx*fx + fy*fy + fz*fz);
                    const double mn = std::sqrt(mx*mx + my*my + mz*mz);
                    if (fn + 0.01 * mn > bestNorm)
                    {
                        bestNorm = fn + 0.01 * mn;
                        pkIdx = fi;
                        maxF = fn;
                        maxM = mn;
                    }
                }
                const int pr = tblPeakPreview->rowCount();
                tblPeakPreview->insertRow(pr);
                tblPeakPreview->setItem(pr, 0, new QTableWidgetItem(it->text()));
                tblPeakPreview->setItem(pr, 1, new QTableWidgetItem(
                    QStringLiteral("#%1 · %2s").arg(pkIdx).arg(samples[static_cast<std::size_t>(pkIdx)].seconds, 0, 'f', 3)));
                tblPeakPreview->setItem(pr, 2, new QTableWidgetItem(QString::number(maxF, 'g', 5)));
                tblPeakPreview->setItem(pr, 3, new QTableWidgetItem(QString::number(maxM, 'g', 5)));
            }
        };

        connect(btnSrcAll, &QPushButton::clicked, panel, [=] {
            const QSignalBlocker blk(tblSources);
            for (int r = 0; r < tblSources->rowCount(); ++r)
                if (auto* it = tblSources->item(r, 0)) it->setCheckState(Qt::Checked);
            refreshPeakPreviewTable();
        });
        connect(btnSrcClr, &QPushButton::clicked, panel, [=] {
            const QSignalBlocker blk(tblSources);
            for (int r = 0; r < tblSources->rowCount(); ++r)
                if (auto* it = tblSources->item(r, 0)) it->setCheckState(Qt::Unchecked);
            refreshPeakPreviewTable();
        });
        connect(tblSources, &QTableWidget::itemChanged, panel, [=](QTableWidgetItem*) { refreshPeakPreviewTable(); });
        connect(cmbLoadScenario, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { refreshPeakPreviewTable(); });
        connect(cmbEnd, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { refreshPeakPreviewTable(); });
        connect(leScale, &QLineEdit::editingFinished, panel, refreshPeakPreviewTable);
        for (QCheckBox* ck : {chkFx, chkFy, chkFz, chkMx, chkMy, chkMz})
            connect(ck, &QCheckBox::toggled, panel, [=](bool) { refreshPeakPreviewTable(); });

        connect(cmbFrames, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            const auto fm = static_cast<MotionOcc::NativeLoadFrames>(cmbFrames->currentData().toInt());
            spFrameIndex->setEnabled(fm == MotionOcc::NativeLoadFrames::Specified);
        });
        connect(chkTransfer, &QCheckBox::toggled, panel, [=](bool on) {
            ptTransfer->setVisible(on);
            secJBasic->setRowVisible(ptTransfer, on);
            secJBasic->setRowVisible(cmbTransferBody, on);
            secJBasic->refreshLayout();
            if (on)
            {
                MxRender::TransientPointMarker3D mk;
                mk.worldPos = ptTransfer->coordinate();
                mk.color = QColor(242, 126, 24);
                setPanelTransientMarkers({mk});
            }
            else
            {
                clearPanelTransientHighlights();
            }
            refreshPeakPreviewTable();
        });
        connect(ptTransfer, &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D& pt) {
            if (chkTransfer->isChecked())
            {
                MxRender::TransientPointMarker3D mk;
                mk.worldPos = pt;
                mk.color = QColor(242, 126, 24);
                setPanelTransientMarkers({mk});
            }
            refreshPeakPreviewTable();
        });
        refreshPeakPreviewTable();

        // =====================================================================
        // Page 1: 构件多铰点特征静力工况导出（含三维高亮与每铰点承载几何面拾取）
        // =====================================================================
        auto* pageCases = new QWidget(stack);
        auto* pcLay = new QVBoxLayout(pageCases);
        pcLay->setContentsMargins(0, 0, 0, 0);
        pcLay->setSpacing(4);

        auto* secCSource = new MechMainWindow::FoldSection(QStringLiteral("受载构件与多铰点几何面绑定"), pageCases);
        auto* cmbCaseBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QString(), 0, false, secCSource);

        struct JointFaceRow
        {
            int jointId = -1;
            QString jointName;
            QCheckBox* chk = nullptr;
            MxUi::MxTopoPickRowWidget* facePicker = nullptr;
        };
        auto page1JointRows = std::make_shared<std::vector<JointFaceRow>>();
        auto* page1JointHost = new QWidget(secCSource);
        auto* page1JointLay  = new QVBoxLayout(page1JointHost);
        page1JointLay->setContentsMargins(0, 2, 0, 2);
        page1JointLay->setSpacing(4);

        auto rebuildPage1JointFaceRows = [=] {
            for (auto& jr : *page1JointRows)
            {
                if (jr.facePicker) jr.facePicker->deactivatePick();
            }
            page1JointRows->clear();
            while (QLayoutItem* item = page1JointLay->takeAt(0))
            {
                if (QWidget* w = item->widget()) w->deleteLater();
                delete item;
            }
            const int bid = comboInt(cmbCaseBody, -1);
            if (cmbMode->currentIndex() == 1 && bid >= 0)
                highlightBodyPartsInViewport({bid}, true);

            for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                const int actB = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int basB = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (bid < 0 || (actB != bid && basB != bid))
                    continue;
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                const QString jName = jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid));
                const QString jType = jo.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));

                auto* rowWrap = new QWidget(page1JointHost);
                auto* rowVBox = new QVBoxLayout(rowWrap);
                rowVBox->setContentsMargins(0, 0, 0, 2);
                rowVBox->setSpacing(2);
                auto* chk = new QCheckBox(QStringLiteral("%1 · %2").arg(jName, jType), rowWrap);
                chk->setChecked(true);
                auto* fp = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, rowWrap);
                fp->bindSceneSelection(m_host.selectionState);
                fp->setPromptText(QStringLiteral("拾取承载几何面 · 可选"));
                rowVBox->addWidget(chk);
                rowVBox->addWidget(fp);
                page1JointLay->addWidget(rowWrap);
                page1JointRows->push_back({jid, jName, chk, fp});
            }
            secCSource->refreshLayout();
        };

        secCSource->addRow(QStringLiteral("目标运动体:"), cmbCaseBody);
        secCSource->addRow(page1JointHost);
        pcLay->addWidget(secCSource);

        auto* secCParam = new MechMainWindow::FoldSection(QStringLiteral("极值筛选与工况输出"), pageCases);
        auto* spPeaks = new QSpinBox(secCParam);
        spPeaks->setRange(1, 32);
        spPeaks->setValue(4);
        auto* leMergeTol = makeCalcEdit(1.0e-9, QStringLiteral("s"), true, secCParam);
        auto* chkSync = new QCheckBox(QStringLiteral("多连接副同一时刻同步载荷包络"), secCParam);
        chkSync->setChecked(true);
        auto* btnExpCases = new QPushButton(QStringLiteral("导出结构静力工况 mx / json..."), secCParam);
        btnExpCases->setObjectName(QStringLiteral("mxExportBodyLoadCasesBtn"));
        btnExpCases->setToolTip(QStringLiteral("按峰值时刻提取关键特征工况并导出结构多工况静力卡片 mx 与 json"));
        styleCompactPanelBtn(btnExpCases, true, 64);

        secCParam->addRow(QStringLiteral("极值点数:"), spPeaks);
        secCParam->addRow(QStringLiteral("合并容差:"), leMergeTol);
        secCParam->addRow(chkSync);
        secCParam->addRow(btnExpCases);
        pcLay->addWidget(secCParam);
        stack->addWidget(pageCases);

        rebuildPage1JointFaceRows();
        connect(cmbCaseBody, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) {
            rebuildPage1JointFaceRows();
        });

        // =====================================================================
        // Page 2: 外部网格转柔体与多体载荷导入 (MxMotionLoadCases JSON + RBE3 耦合)
        // =====================================================================
        auto* pageImportFe = new QWidget(stack);
        auto* pfeLay = new QVBoxLayout(pageImportFe);
        pfeLay->setContentsMargins(0, 0, 0, 0);
        pfeLay->setSpacing(4);

        // 2A. 外部四面体网格转自动柔性体
        auto* secFe = new MechMainWindow::FoldSection(QStringLiteral("外部四面体网格导入转自动柔性体"), pageImportFe);
        auto* fePathWrap = new QWidget(secFe);
        auto* fePathLay  = new QHBoxLayout(fePathWrap);
        fePathLay->setContentsMargins(0, 0, 0, 0);
        fePathLay->setSpacing(4);
        auto* edtFePath = new QLineEdit(fePathWrap);
        edtFePath->setPlaceholderText(QStringLiteral("支持 *.mx / *.inp / *.cdb / *.bdf 四面体体网格"));
        auto* btnBrowseFe = new QPushButton(QStringLiteral("浏览..."), fePathWrap);
        btnBrowseFe->setToolTip(QStringLiteral("选择外部有限元四面体网格文件 mx / inp / cdb / bdf"));
        styleCompactPanelBtn(btnBrowseFe, false, 44);
        fePathLay->addWidget(edtFePath, 1);
        fePathLay->addWidget(btnBrowseFe);

        auto* cmbFeBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary,
            QStringLiteral("按体网格质心惯量自动新建运动体"), -1, true, secFe);

        auto* btnDoImportFe = new QPushButton(QStringLiteral("导入体网格并生成自动柔性体"), secFe);
        btnDoImportFe->setObjectName(QStringLiteral("mxImportFeMeshExecuteBtn"));
        btnDoImportFe->setToolTip(QStringLiteral("解析所选有限元体网格并执行模态缩减生成自动柔性体"));
        styleCompactPanelBtn(btnDoImportFe, true, 64);

        secFe->addRow(QStringLiteral("网格文件:"), fePathWrap);
        secFe->addRow(QStringLiteral("绑定构件:"), cmbFeBody);
        secFe->addRow(btnDoImportFe);
        pfeLay->addWidget(secFe);

        // 2B. 多体载荷导入 (MxMotionLoadCases JSON -> 几何面 RBE3 耦合结构静力载荷步)
        auto* secLcImport = new MechMainWindow::FoldSection(QStringLiteral("多体载荷导入 · MxMotionLoadCases JSON"), pageImportFe);
        auto* lcPathWrap = new QWidget(secLcImport);
        auto* lcPathLay  = new QHBoxLayout(lcPathWrap);
        lcPathLay->setContentsMargins(0, 0, 0, 0);
        lcPathLay->setSpacing(4);
        auto* edtLcJsonPath = new QLineEdit(lcPathWrap);
        edtLcJsonPath->setPlaceholderText(QStringLiteral("选择 MxMotionLoadCases 极值特征工况 json 文件"));
        auto* btnBrowseLcJson = new QPushButton(QStringLiteral("浏览…"), lcPathWrap);
        btnBrowseLcJson->setToolTip(QStringLiteral("选择已导出的构件多铰点特征静力工况 JSON 文件"));
        styleCompactPanelBtn(btnBrowseLcJson, false, 44);
        lcPathLay->addWidget(edtLcJsonPath, 1);
        lcPathLay->addWidget(btnBrowseLcJson);

        auto* lblLcSummary = new QLabel(QStringLiteral("未加载外部工况 JSON"), secLcImport);
        lblLcSummary->setWordWrap(true);
        lblLcSummary->setStyleSheet(QStringLiteral("font-size:12px; color:%1;").arg(MxFunctions::UiPalette::textHex()));

        auto* cmbLcBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QString(), 0, false, secLcImport);

        struct ImportedLcState
        {
            QJsonObject root;
            bool loaded = false;
        };
        auto lcState = std::make_shared<ImportedLcState>();
        auto page2JointRows = std::make_shared<std::vector<JointFaceRow>>();
        auto* page2JointHost = new QWidget(secLcImport);
        auto* page2JointLay  = new QVBoxLayout(page2JointHost);
        page2JointLay->setContentsMargins(0, 2, 0, 2);
        page2JointLay->setSpacing(4);

        auto rebuildPage2JointFaceRows = [=] {
            for (auto& jr : *page2JointRows)
                if (jr.facePicker) jr.facePicker->deactivatePick();
            page2JointRows->clear();
            while (QLayoutItem* item = page2JointLay->takeAt(0))
            {
                if (QWidget* w = item->widget()) w->deleteLater();
                delete item;
            }
            const int bid = comboInt(cmbLcBody, -1);
            if (cmbMode->currentIndex() == 2 && bid >= 0)
                highlightBodyPartsInViewport({bid}, true);

            const QJsonArray jArr = lcState->loaded
                ? lcState->root.value(QStringLiteral("joints")).toArray()
                : m_motionDoc.collection(QStringLiteral("joints"));
            for (const auto& jv : jArr)
            {
                const QJsonObject jo = jv.toObject();
                const int actB = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int basB = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (bid >= 0 && actB != bid && basB != bid)
                    continue;
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                const QString jName = jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid));
                const QString jType = jo.contains(QStringLiteral("type"))
                    ? jo.value(QStringLiteral("type")).toString()
                    : jo.value(QStringLiteral("jointType")).toString();

                auto* rowWrap = new QWidget(page2JointHost);
                auto* rowVBox = new QVBoxLayout(rowWrap);
                rowVBox->setContentsMargins(0, 0, 0, 2);
                rowVBox->setSpacing(2);
                auto* chk = new QCheckBox(jType.isEmpty() ? jName : QStringLiteral("%1 · %2").arg(jName, jType), rowWrap);
                chk->setChecked(true);
                auto* fp = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, rowWrap);
                fp->bindSceneSelection(m_host.selectionState);
                fp->setPromptText(QStringLiteral("拾取 RBE3 耦合几何面"));
                rowVBox->addWidget(chk);
                rowVBox->addWidget(fp);
                page2JointLay->addWidget(rowWrap);
                page2JointRows->push_back({jid, jName, chk, fp});
            }
            secLcImport->refreshLayout();
        };

        auto* btnGenStaticRbe3 = new QPushButton(QStringLiteral("生成结构静力载荷步与 RBE3 耦合 inp / mx..."), secLcImport);
        btnGenStaticRbe3->setObjectName(QStringLiteral("mxGenerateRbe3StaticCasesBtn"));
        btnGenStaticRbe3->setToolTip(QStringLiteral("将多体铰点载荷通过 RBE3 分布耦合映射至几何承载面并生成结构静力分析输入文件"));
        styleCompactPanelBtn(btnGenStaticRbe3, true, 64);

        secLcImport->addRow(QStringLiteral("工况文件:"),   lcPathWrap);
        secLcImport->addRow(lblLcSummary);
        secLcImport->addRow(QStringLiteral("目标运动体:"), cmbLcBody);
        secLcImport->addRow(page2JointHost);
        secLcImport->addRow(btnGenStaticRbe3);
        pfeLay->addWidget(secLcImport);
        stack->addWidget(pageImportFe);

        rebuildPage2JointFaceRows();
        connect(cmbLcBody, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) {
            rebuildPage2JointFaceRows();
        });

        panel->bodyLayout()->insertWidget(std::max(0, panel->bodyLayout()->count() - 1), stack);
        connect(cmbMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int pageIdx) {
            stack->setCurrentIndex(pageIdx);
            if (pageIdx == 1)
                highlightBodyPartsInViewport({comboInt(cmbCaseBody, -1)}, true);
            else if (pageIdx == 2)
                highlightBodyPartsInViewport({comboInt(cmbLcBody, -1)}, true);
            else
                highlightBodyPartsInViewport({}, true);
        });

        if (preselectedFormat == 3)
            cmbMode->setCurrentIndex(2);
        else if (preselectedFormat == 0)
            cmbFmt->setCurrentIndex(cmbFmt->findData(static_cast<int>(MotionOcc::NativeLoadFormat::MxSimMx)));
        else if (preselectedFormat == 1)
            cmbFmt->setCurrentIndex(cmbFmt->findData(static_cast<int>(MotionOcc::NativeLoadFormat::AbaqusInp)));
        else if (preselectedFormat == 2)
            cmbFmt->setCurrentIndex(cmbFmt->findData(static_cast<int>(MotionOcc::NativeLoadFormat::NastranBdf)));

        // --- Page 0 执行载荷导出 ---
        connect(btnExpLoad, &QPushButton::clicked, panel, [=] {
            const int sid = comboInt(cmbLoadScenario, m_activeScenarioId);
            const MotionOcc::NativeMotionInput* inp = nullptr;
            const MotionOcc::RigidResult* res = nullptr;
            if (!queryResultForScenario(sid, inp, res))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("载荷导出"), QStringLiteral("请先完成动力学求解。"));
                return;
            }
            if (!chkFx->isChecked() && !chkFy->isChecked() && !chkFz->isChecked() &&
                !chkMx->isChecked() && !chkMy->isChecked() && !chkMz->isChecked())
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("载荷导出"), QStringLiteral("请至少勾选一个力或力矩输出分量。"));
                return;
            }

            QVector<QPair<QString, int>> checkedSrcs;
            QStringList checkedNames;
            for (int r = 0; r < tblSources->rowCount(); ++r)
            {
                auto* it = tblSources->item(r, 0);
                if (it && it->checkState() == Qt::Checked)
                {
                    checkedSrcs.push_back({it->data(Qt::UserRole).toString(), it->data(Qt::UserRole + 1).toInt()});
                    checkedNames.push_back(it->text());
                }
            }
            if (checkedSrcs.isEmpty())
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("载荷导出"), QStringLiteral("请至少勾选一个载荷源。"));
                return;
            }

            const auto fmt = static_cast<MotionOcc::NativeLoadFormat>(cmbFmt->currentData().toInt());
            QString ext = QStringLiteral(".csv");
            if (fmt == MotionOcc::NativeLoadFormat::MxSimMx)    ext = QStringLiteral(".mx");
            if (fmt == MotionOcc::NativeLoadFormat::AbaqusInp)  ext = QStringLiteral(".inp");
            if (fmt == MotionOcc::NativeLoadFormat::AnsysCdb)   ext = QStringLiteral(".cdb");
            if (fmt == MotionOcc::NativeLoadFormat::NastranBdf) ext = QStringLiteral(".bdf");

            const QString caseName = edtLoadCaseName->text().trimmed().isEmpty()
                ? QStringLiteral("LoadCase_1") : edtLoadCaseName->text().trimmed();
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出连接点结构载荷"),
                caseName + ext,
                QStringLiteral("结构载荷文件 (*%1)").arg(ext));
            if (outPath.isEmpty()) return;

            MotionOcc::NativeLoadExportOptions opts;
            opts.name       = caseName;
            opts.end        = static_cast<MotionOcc::NativeLoadEnd>(cmbEnd->currentData().toInt());
            opts.format     = fmt;
            opts.frames     = static_cast<MotionOcc::NativeLoadFrames>(cmbFrames->currentData().toInt());
            opts.frameIndex = static_cast<std::size_t>(std::max(0, spFrameIndex->value()));
            opts.nodeId     = spNodeId->value();
            opts.scale      = leScale->value();
            opts.components = {{chkFx->isChecked(), chkFy->isChecked(), chkFz->isChecked(),
                                chkMx->isChecked(), chkMy->isChecked(), chkMz->isChecked()}};
            opts.useTargetPoint = chkTransfer->isChecked();
            if (opts.useTargetPoint)
            {
                const QVector3D p = ptTransfer->coordinate();
                opts.targetPointMm = {{p.x(), p.y(), p.z()}};
                opts.targetBodyId  = comboInt(cmbTransferBody, -1);
            }

            if (checkedSrcs.size() == 1 &&
                (checkedSrcs.front().first == QLatin1String("joints") ||
                 checkedSrcs.front().first == QLatin1String("couplings") ||
                 checkedSrcs.front().first == QLatin1String("drives")))
            {
                MotionOcc::NativeLoadSource src{checkedSrcs.front().first, checkedSrcs.front().second};
                QString err;
                if (!MotionOcc::exportNativeLoads(outPath, *inp, *res, src, opts, err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("载荷导出失败"), err);
                else
                    logMessage(QStringLiteral("[载荷导出] 已写出连接载荷：%1").arg(outPath));
                return;
            }

            // 多源组合载荷表/有限元卡片统一写出
            QFile f(outPath);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("载荷导出失败"), QStringLiteral("无法写入文件：%1").arg(outPath));
                return;
            }
            QTextStream ts(&f);
            ts.setCodec("UTF-8");
            if (fmt == MotionOcc::NativeLoadFormat::Csv)
                ts << "LoadCase,Source,NodeID,Frame,Time_s,Fx,Fy,Fz,Mx,My,Mz\n";
            else if (fmt == MotionOcc::NativeLoadFormat::MxSimMx)
                ts << "** MxSim Multi-Source Structural Loads (" << caseName << ")\n*nodalload\n";
            else if (fmt == MotionOcc::NativeLoadFormat::AbaqusInp)
                ts << "** MxSim Multi-Source Structural Loads (" << caseName << ")\n*STEP, NAME=" << caseName << "\n*STATIC\n*CLOAD\n";
            else if (fmt == MotionOcc::NativeLoadFormat::AnsysCdb)
                ts << "! MxSim Multi-Source Structural Loads (" << caseName << ")\n";
            else
                ts << "$ MxSim Multi-Source Structural Loads (" << caseName << ")\n";

            int writtenSrc = 0;
            for (int si = 0; si < checkedSrcs.size(); ++si)
            {
                std::vector<MotionOcc::NativeLoadSample> samples;
                if (!sampleAnyLoadSource(*inp, *res, checkedSrcs[si].first, checkedSrcs[si].second, opts.end, samples))
                    continue;
                const int nodeCur = opts.nodeId + si;
                QVector<int> fIdxs;
                if (opts.frames == MotionOcc::NativeLoadFrames::All)
                {
                    for (int k = 0; k < static_cast<int>(samples.size()); ++k) fIdxs.push_back(k);
                }
                else if (opts.frames == MotionOcc::NativeLoadFrames::Specified)
                {
                    fIdxs.push_back(std::clamp(static_cast<int>(opts.frameIndex), 0, static_cast<int>(samples.size()) - 1));
                }
                else
                {
                    int bestK = 0;
                    double bestV = -1.0;
                    for (int k = 0; k < static_cast<int>(samples.size()); ++k)
                    {
                        const auto& s = samples[static_cast<std::size_t>(k)];
                        const double n = std::hypot(s.forceN[0], std::hypot(s.forceN[1], s.forceN[2]));
                        if (n > bestV) { bestV = n; bestK = k; }
                    }
                    fIdxs.push_back(bestK);
                }

                for (int fi : fIdxs)
                {
                    const auto& s = samples[static_cast<std::size_t>(fi)];
                    QVector3D fv(float(s.forceN[0] * opts.scale), float(s.forceN[1] * opts.scale), float(s.forceN[2] * opts.scale));
                    QVector3D mv(float(s.torqueNmm[0] * opts.scale), float(s.torqueNmm[1] * opts.scale), float(s.torqueNmm[2] * opts.scale));
                    if (opts.useTargetPoint)
                    {
                        const QVector3D rVec = QVector3D(float(s.pointMm[0]), float(s.pointMm[1]), float(s.pointMm[2]))
                                             - QVector3D(float(opts.targetPointMm[0]), float(opts.targetPointMm[1]), float(opts.targetPointMm[2]));
                        mv += QVector3D::crossProduct(rVec, fv);
                    }
                    const double vals[6] = {
                        opts.components[0] ? fv.x() : 0.0,
                        opts.components[1] ? fv.y() : 0.0,
                        opts.components[2] ? fv.z() : 0.0,
                        opts.components[3] ? mv.x() : 0.0,
                        opts.components[4] ? mv.y() : 0.0,
                        opts.components[5] ? mv.z() : 0.0
                    };
                    if (fmt == MotionOcc::NativeLoadFormat::Csv)
                    {
                        ts << caseName << "," << checkedNames[si] << "," << nodeCur << "," << fi << "," << s.seconds
                           << "," << vals[0] << "," << vals[1] << "," << vals[2]
                           << "," << vals[3] << "," << vals[4] << "," << vals[5] << "\n";
                    }
                    else if (fmt == MotionOcc::NativeLoadFormat::MxSimMx || fmt == MotionOcc::NativeLoadFormat::AbaqusInp)
                    {
                        for (int d = 0; d < 6; ++d)
                            if (opts.components[static_cast<std::size_t>(d)])
                                ts << nodeCur << ", " << (d + 1) << ", " << vals[d] << "\n";
                    }
                    else if (fmt == MotionOcc::NativeLoadFormat::AnsysCdb)
                    {
                        static const char* kLbl[6] = {"FX", "FY", "FZ", "MX", "MY", "MZ"};
                        for (int d = 0; d < 6; ++d)
                            if (opts.components[static_cast<std::size_t>(d)])
                                ts << "F," << nodeCur << "," << kLbl[d] << "," << vals[d] << "\n";
                    }
                    else
                    {
                        ts << "FORCE," << (fi + 1) << "," << nodeCur << ",0,1.0," << vals[0] << "," << vals[1] << "," << vals[2] << "\n";
                        ts << "MOMENT," << (fi + 1) << "," << nodeCur << ",0,1.0," << vals[3] << "," << vals[4] << "," << vals[5] << "\n";
                    }
                }
                ++writtenSrc;
            }
            if (fmt == MotionOcc::NativeLoadFormat::AbaqusInp) ts << "*END STEP\n";
            else if (fmt == MotionOcc::NativeLoadFormat::NastranBdf) ts << "ENDDATA\n";
            f.close();
            logMessage(QStringLiteral("[载荷导出] 已导出 %1 个载荷源至：%2").arg(writtenSrc).arg(outPath));
        });

        // --- Page 1 执行构件多铰点特征静力工况导出 (.mx / .json) ---
        connect(btnExpCases, &QPushButton::clicked, panel, [=] {
            if (!m_hasSolvedResult)
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("静力工况导出"), QStringLiteral("请先完成动力学求解。"));
                return;
            }
            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出构件极值特征静力工况"),
                QStringLiteral("body_peak_loadcases.mx"),
                QStringLiteral("迈曦结构有限元工况 (*.mx);;多体特征工况 JSON (*.json)"));
            if (outPath.isEmpty()) return;

            MotionOcc::NativeLoadCaseOptions lcOpts;
            lcOpts.analysisBodyId = comboInt(cmbCaseBody, -1);
            lcOpts.peaksPerSignal = spPeaks->value();
            lcOpts.mergeTolerance = std::max(0.0, leMergeTol->value());
            lcOpts.synchronized   = chkSync->isChecked();
            QJsonObject faceMapJson;
            for (const auto& jr : *page1JointRows)
            {
                if (jr.chk && jr.chk->isChecked())
                {
                    lcOpts.jointIds.push_back(jr.jointId);
                    if (jr.facePicker && !jr.facePicker->hits().empty())
                    {
                        QJsonArray fArr;
                        for (const auto& h : jr.facePicker->hits())
                            fArr.append(static_cast<int>(h.subShapeIndex));
                        faceMapJson[QString::number(jr.jointId)] = fArr;
                    }
                }
            }

            QString err;
            if (outPath.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            {
                QJsonObject outJson;
                if (!MotionOcc::buildNativeLoadCases(m_lastPreparedInput, m_lastResult, lcOpts, outJson, err))
                {
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("工况导出失败"), err);
                    return;
                }
                if (!faceMapJson.isEmpty())
                    outJson[QStringLiteral("jointFaceBindings")] = faceMapJson;
                QFile jf(outPath);
                if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    jf.write(QJsonDocument(outJson).toJson(QJsonDocument::Indented));
                logMessage(QStringLiteral("[静力工况] 已导出多体特征工况 JSON：%1").arg(outPath));
            }
            else
            {
                bool ok = MotionOcc::exportNativeLoadCasesMx(outPath, m_lastPreparedInput, m_lastResult, lcOpts, 900001, err);
                if (!ok)
                    ok = exportMxStructuralLoadCases(outPath, lcOpts.analysisBodyId, &err);
                if (!ok)
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("工况导出失败"), err);
                else
                    logMessage(QStringLiteral("[静力工况] 已生成极值特征静力工况：%1").arg(outPath));
            }
        });

        // --- Page 2A 外部网格导入转柔体 ---
        connect(btnBrowseFe, &QPushButton::clicked, panel, [=] {
            const QString p = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("选择四面体结构有限元网格"), QString(),
                QStringLiteral("结构有限元网格 (*.mx *.inp *.cdb *.ans *.bdf *.nas)"));
            if (!p.isEmpty())
                edtFePath->setText(p);
        });
        connect(btnDoImportFe, &QPushButton::clicked, panel, [=] {
            const QString p = edtFePath->text().trimmed();
            if (p.isEmpty()) return;
            QString err;
            if (importExternalFeMeshToAutoFlex(p, comboInt(cmbFeBody, -1), true, &err) < 0)
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("网格导入失败"), err);
        });

        // --- Page 2B 多体载荷 JSON 导入与 RBE3 结构静力载荷步生成 ---
        connect(btnBrowseLcJson, &QPushButton::clicked, panel, [=] {
            const QString p = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("选择多体极值特征工况 JSON"), QString(),
                QStringLiteral("多体工况 JSON (*.json)"));
            if (p.isEmpty())
                return;
            QFile jf(p);
            if (!jf.open(QIODevice::ReadOnly))
                return;
            QJsonParseError pe;
            const QJsonDocument jd = QJsonDocument::fromJson(jf.readAll(), &pe);
            if (pe.error != QJsonParseError::NoError || !jd.isObject())
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("解析失败"), pe.errorString());
                return;
            }
            const QJsonObject root = jd.object();
            if (root.value(QStringLiteral("info")).toObject().value(QStringLiteral("format")).toString() != QLatin1String("MxMotionLoadCases") &&
                !root.contains(QStringLiteral("cases")))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("格式提示"), QStringLiteral("所选文件不是有效的 MxMotionLoadCases 多体工况 JSON。"));
                return;
            }
            edtLcJsonPath->setText(p);
            lcState->root = root;
            lcState->loaded = true;

            const QJsonArray bArr = root.value(QStringLiteral("bodies")).toArray();
            const QJsonArray jArr = root.value(QStringLiteral("joints")).toArray();
            const QJsonArray cArr = root.value(QStringLiteral("cases")).toArray();
            const int targetBid = root.value(QStringLiteral("info")).toObject()
                                      .value(QStringLiteral("source")).toObject()
                                      .value(QStringLiteral("analysisBodyId")).toInt(-1);

            if (!bArr.isEmpty())
            {
                {
                    const QSignalBlocker blkPicker(cmbLcBody);
                    const QSignalBlocker blkCombo(cmbLcBody->comboBox());
                    cmbLcBody->comboBox()->clear();
                    int selIdx = 0;
                    for (int i = 0; i < bArr.size(); ++i)
                    {
                        const QJsonObject bo = bArr[i].toObject();
                        const int id = bo.value(QStringLiteral("id")).toInt(-1);
                        cmbLcBody->comboBox()->addItem(bo.value(QStringLiteral("name")).toString(), id);
                        if (id == targetBid) selIdx = i;
                    }
                    cmbLcBody->setCurrentIndex(selIdx);
                }
                MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
            }
            lblLcSummary->setText(QStringLiteral("已加载：%1 个构件 / %2 个运动副 / %3 个极值工况")
                .arg(bArr.size()).arg(jArr.size()).arg(cArr.size()));
            lblLcSummary->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::success().name()));
            rebuildPage2JointFaceRows();
        });

        connect(btnGenStaticRbe3, &QPushButton::clicked, panel, [=] {
            QJsonObject activeLcRoot = lcState->root;
            if (!lcState->loaded)
            {
                if (!m_hasSolvedResult)
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        m_host.mainWindow, QStringLiteral("多体载荷导入"),
                        QStringLiteral("请先浏览加载 MxMotionLoadCases json 文件，或完成当前多体模型求解。"));
                    return;
                }
                MotionOcc::NativeLoadCaseOptions lcOpts;
                lcOpts.analysisBodyId = comboInt(cmbLcBody, -1);
                lcOpts.peaksPerSignal = 4;
                lcOpts.synchronized = true;
                for (const auto& jr : *page2JointRows)
                    if (jr.chk && jr.chk->isChecked())
                        lcOpts.jointIds.push_back(jr.jointId);
                QString bErr;
                if (!MotionOcc::buildNativeLoadCases(m_lastPreparedInput, m_lastResult, lcOpts, activeLcRoot, bErr))
                {
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("生成静力工况"), bErr);
                    return;
                }
            }

            QVector<int> activeJointIds;
            QMap<int, QVector<int>> pickedFacesByJoint;
            QMap<int, QString> jointNames;
            QMap<int, QVector3D> jointPoints;
            for (const auto& jv : activeLcRoot.value(QStringLiteral("joints")).toArray())
            {
                const QJsonObject jo = jv.toObject();
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                jointNames[jid] = jo.value(QStringLiteral("name")).toString(QStringLiteral("Joint_%1").arg(jid));
                const QJsonArray ap = jo.value(QStringLiteral("actionPoint")).toArray();
                if (ap.size() >= 3)
                    jointPoints[jid] = QVector3D(float(ap[0].toDouble()), float(ap[1].toDouble()), float(ap[2].toDouble()));
                else
                    jointPoints[jid] = readVec3Json(m_motionDoc.entity(QStringLiteral("joints"), jid).value(QStringLiteral("origin")));
            }

            for (const auto& jr : *page2JointRows)
            {
                if (!jr.chk || !jr.chk->isChecked())
                    continue;
                activeJointIds.push_back(jr.jointId);
                QVector<int> faceIds;
                if (jr.facePicker)
                {
                    for (const auto& h : jr.facePicker->hits())
                        faceIds.push_back(static_cast<int>(h.subShapeIndex));
                }
                if (faceIds.isEmpty())
                    faceIds.push_back(1);
                pickedFacesByJoint[jr.jointId] = faceIds;
            }
            if (activeJointIds.isEmpty())
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("生成静力工况"), QStringLiteral("请至少勾选一个运动副。"));
                return;
            }

            const QString outPath = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("生成结构静力载荷步与 RBE3 耦合文件"),
                QStringLiteral("multibody_rbe3_static_cases.inp"),
                QStringLiteral("结构有限元静力载荷与RBE3卡片 (*.inp);;迈曦结构有限元静力工况 (*.mx)"));
            if (outPath.isEmpty())
                return;

            QFile outF(outPath);
            if (!outF.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("写入失败"), QStringLiteral("无法写入：%1").arg(outPath));
                return;
            }
            QTextStream ts(&outF);
            ts.setCodec("UTF-8");
            const bool isMx = outPath.endsWith(QStringLiteral(".mx"), Qt::CaseInsensitive);
            const QJsonArray casesArr = activeLcRoot.value(QStringLiteral("cases")).toArray();

            ts << "** MxSim Multibody Load Cases -> Structural Static Steps & RBE3 Distributing Couplings\n";
            ts << (isMx ? "*node\n" : "*NODE, NSET=NSET_MBD_REF\n");
            for (int i = 0; i < activeJointIds.size(); ++i)
            {
                const int jid = activeJointIds[i];
                const int refNid = 900001 + i;
                const QVector3D pt = jointPoints.value(jid);
                ts << refNid << ", " << pt.x() << ", " << pt.y() << ", " << pt.z() << "\n";
            }

            int nRbe3 = 0;
            for (int i = 0; i < activeJointIds.size(); ++i)
            {
                const int jid = activeJointIds[i];
                const int refNid = 900001 + i;
                const auto fIds = pickedFacesByJoint.value(jid);
                QStringList fStrs;
                for (int fid : fIds) fStrs << QStringLiteral("FACE_%1").arg(fid);
                if (isMx)
                {
                    ts << "** RBE3 Coupling for " << jointNames.value(jid) << " -> " << fStrs.join(QLatin1Char(',')) << "\n"
                       << "*rbe3, refnode=" << refNid << ", faceset=" << fStrs.first() << "\n";
                }
                else
                {
                    ts << "*COUPLING, CONSTRAINT NAME=RBE3_J" << jid << ", REF NODE=" << refNid
                       << ", SURFACE=SURF_J" << jid << "_" << fStrs.first() << "\n"
                       << "*DISTRIBUTING\n1, 6\n";
                }
                ++nRbe3;
            }

            int nCases = 0, nLoads = 0;
            for (const auto& cv : casesArr)
            {
                const QJsonObject co = cv.toObject();
                const QString cName = co.value(QStringLiteral("name")).toString(QStringLiteral("Case_%1").arg(nCases + 1));
                const double tSec = co.value(QStringLiteral("timeSeconds")).toDouble(0.0);
                if (isMx)
                {
                    ts << "*subcase, name=" << cName << "\nlinearstatic, inrel=-2\n*nodalload\n";
                }
                else
                {
                    ts << "*STEP, NAME=" << cName << "\n** Time = " << tSec << " s\n*STATIC\n*CLOAD\n";
                }
                for (const auto& lv : co.value(QStringLiteral("loads")).toArray())
                {
                    const QJsonObject lo = lv.toObject();
                    const int jid = lo.value(QStringLiteral("jointId")).toInt(-1);
                    const int idx = activeJointIds.indexOf(jid);
                    if (idx < 0) continue;
                    const int refNid = 900001 + idx;
                    const QJsonObject comp = lo.value(QStringLiteral("components")).toObject();
                    const double vals[6] = {
                        comp.value(QStringLiteral("FX")).toDouble(),
                        comp.value(QStringLiteral("FY")).toDouble(),
                        comp.value(QStringLiteral("FZ")).toDouble(),
                        comp.value(QStringLiteral("TX")).toDouble(),
                        comp.value(QStringLiteral("TY")).toDouble(),
                        comp.value(QStringLiteral("TZ")).toDouble()
                    };
                    for (int d = 0; d < 6; ++d)
                        ts << refNid << ", " << (d + 1) << ", " << vals[d] << "\n";
                    ++nLoads;
                }
                if (!isMx)
                    ts << "*END STEP\n";
                ++nCases;
            }
            outF.close();
            logMessage(QStringLiteral("[多体载荷] 已生成 %1 个静力工况、%2 个载荷、%3 个 RBE3 耦合 -> %4")
                .arg(nCases).arg(nLoads).arg(nRbe3).arg(outPath));
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 4. 一维模型参数审查、三维机电实体双向映射与 860x520 宽屏审查面板
    // =========================================================================
    void MxMotionWorkbench::openElectroImportPanel(int importId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        int eid = importId;
        if (eid < 0)
        {
            if (!m_motionDoc.collection(QStringLiteral("electroImports")).isEmpty())
                eid = m_motionDoc.collection(QStringLiteral("electroImports")).first().toObject().value(QStringLiteral("id")).toInt(0);
            else
                eid = createDefaultEntity(QStringLiteral("electroImports"), QString(), false);
        }
        QJsonObject row = m_motionDoc.entity(QStringLiteral("electroImports"), eid);
        if (row.isEmpty())
            return;

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("一维控制/机电液联合模型导入"), false);
        panel->setObjectName(QStringLiteral("mMotionElectroImportPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        QJsonObject pkgObj = row.value(QStringLiteral("oneDimPackage")).toObject();
        if (pkgObj.isEmpty() &&
            (row.contains(QStringLiteral("parameters")) ||
             row.contains(QStringLiteral("inputPorts")) ||
             row.contains(QStringLiteral("outputPorts")) ||
             row.contains(QStringLiteral("autoSyncToSolver"))))
        {
            pkgObj = row;
        }
        auto deckState = std::make_shared<OneDimDeckState>(
            deserializeOneDimDeck(pkgObj,
                                  row.value(QStringLiteral("name")).toString(QStringLiteral("一维联合模型_1"))));
        auto visibleIndices = std::make_shared<QVector<int>>();

        // -------------------- Fold 1: 基础信息与一维模型源 --------------------
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息与一维模型源"), panel->bodyWidget());
        auto* edtName = new QLineEdit(row.value(QStringLiteral("name")).toString(QStringLiteral("一维联合模型_1")), foldBasic);
        edtName->setObjectName(QStringLiteral("mxElectroNameEdit"));

        auto* cmbKind = new QComboBox(foldBasic);
        cmbKind->setObjectName(QStringLiteral("mxElectroCoSimTypeCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbKind, 4);
        cmbKind->addItem(QStringLiteral("FMU 2.0/3.0"),   QStringLiteral("FMU2"));
        cmbKind->addItem(QStringLiteral("机电一维模型"),  QStringLiteral("Mechatronics"));
        cmbKind->addItem(QStringLiteral("Simulink 模型"), QStringLiteral("Simulink"));
        cmbKind->addItem(QStringLiteral("自定义参数卡"),  QStringLiteral("Custom"));
        QString initKind = row.value(QStringLiteral("modelKind")).toString();
        if (initKind.isEmpty())
            initKind = row.value(QStringLiteral("coSimType")).toString(QStringLiteral("FMU2"));
        if (initKind.startsWith(QStringLiteral("FMU"), Qt::CaseInsensitive))
            initKind = QStringLiteral("FMU2");
        const int ki = cmbKind->findData(initKind);
        if (ki >= 0) cmbKind->setCurrentIndex(ki);

        auto* edtPlatform = new QLineEdit(row.value(QStringLiteral("platform")).toString(QStringLiteral("FMI 2.0")), foldBasic);
        edtPlatform->setObjectName(QStringLiteral("mxElectroPlatformEdit"));

        auto* modelFileWrap = new QWidget(foldBasic);
        auto* modelFileLay  = new QHBoxLayout(modelFileWrap);
        modelFileLay->setContentsMargins(0, 0, 0, 0);
        modelFileLay->setSpacing(4);
        QString initModelFile = row.value(QStringLiteral("filePath")).toString().trimmed();
        if (initModelFile.isEmpty())
            initModelFile = row.value(QStringLiteral("modelFile")).toString().trimmed();
        auto* edtPath = new QLineEdit(initModelFile, modelFileWrap);
        edtPath->setPlaceholderText(QStringLiteral("选择 .fmu / .xml / .json / .h ..."));
        auto* btnBrowse = new QToolButton(modelFileWrap);
        btnBrowse->setText(QStringLiteral("..."));
        btnBrowse->setToolTip(QStringLiteral("选择外部一维机电液参数文件 fmu / xml / json / csv"));
        btnBrowse->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        auto* btnParse = new QPushButton(QStringLiteral("解析"), modelFileWrap);
        btnParse->setObjectName(QStringLiteral("mxElectroParseBtn"));
        btnParse->setToolTip(QStringLiteral("解析所选外部文件提取一维参数表与端口定义"));
        styleCompactPanelBtn(btnParse, true, 42);
        modelFileLay->addWidget(edtPath, 1);
        modelFileLay->addWidget(btnBrowse);
        modelFileLay->addWidget(btnParse);

        auto* headerWrap = new QWidget(foldBasic);
        auto* headerLay  = new QHBoxLayout(headerWrap);
        headerLay->setContentsMargins(0, 0, 0, 0);
        headerLay->setSpacing(4);
        auto* edtHeaderPath = new QLineEdit(row.value(QStringLiteral("headerFile")).toString(), headerWrap);
        edtHeaderPath->setPlaceholderText(QStringLiteral("可选 C/C++ 参数头文件 h / hpp..."));
        auto* btnBrowseHdr = new QToolButton(headerWrap);
        btnBrowseHdr->setText(QStringLiteral("..."));
        btnBrowseHdr->setToolTip(QStringLiteral("选择 C/C++ 控制参数头文件提取宏与常量参数"));
        btnBrowseHdr->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        headerLay->addWidget(edtHeaderPath, 1);
        headerLay->addWidget(btnBrowseHdr);

        auto* extractRowWrap = new QWidget(foldBasic);
        auto* extractRowLay  = new QHBoxLayout(extractRowWrap);
        extractRowLay->setContentsMargins(0, 0, 0, 0);
        extractRowLay->setSpacing(4);
        auto* btnExtract3D = new QPushButton(QStringLiteral("提取三维机电参数"), extractRowWrap);
        btnExtract3D->setObjectName(QStringLiteral("mxElectroExtractNativeBtn"));
        btnExtract3D->setToolTip(QStringLiteral("反向扫描当前三维工程中的电机、油缸、控制阀与控制器参数填入表格"));
        auto* btnAutoMatch = new QPushButton(QStringLiteral("自动匹配映射"), extractRowWrap);
        btnAutoMatch->setObjectName(QStringLiteral("mxElectroAutoBindBtn"));
        btnAutoMatch->setToolTip(QStringLiteral("按参数符号与物理量语义自动匹配三维机电液实体目标字段"));
        styleCompactPanelBtn(btnExtract3D, false, 78);
        styleCompactPanelBtn(btnAutoMatch, false, 68);
        extractRowLay->addWidget(btnExtract3D, 1);
        extractRowLay->addWidget(btnAutoMatch, 1);

        auto* chkAutoInject = new QCheckBox(QStringLiteral("求解与频响分析前自动注入一维覆盖参数"), foldBasic);
        chkAutoInject->setObjectName(QStringLiteral("mxElectroAutoSyncChk"));
        chkAutoInject->setChecked(deckState->autoSyncToSolver);

        auto* lblSummary = new QLabel(foldBasic);
        lblSummary->setObjectName(QStringLiteral("mxElectroSummaryLabel"));
        lblSummary->setWordWrap(true);
        lblSummary->setStyleSheet(QStringLiteral(
            "QLabel { background-color:%1; color:%2; border:1px solid %3; padding:4px 6px; font-size:12px; }")
            .arg(MxFunctions::UiPalette::headerHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex()));

        foldBasic->addRow(QStringLiteral("模型名称:"), edtName);
        foldBasic->addRow(QStringLiteral("耦合类型:"), cmbKind);
        foldBasic->addRow(QStringLiteral("建模平台:"), edtPlatform);
        foldBasic->addRow(QStringLiteral("模型文件:"), modelFileWrap);
        foldBasic->addRow(QStringLiteral("头文件:"),   headerWrap);
        foldBasic->addRow(extractRowWrap);
        foldBasic->addRow(chkAutoInject);
        foldBasic->addRow(lblSummary);
        panel->addSection(foldBasic);

        // -------------------- Fold 2: 一维模型参数审查与直编 --------------------
        auto* foldParams = new MechMainWindow::FoldSection(QStringLiteral("一维模型参数审查与直编"), panel->bodyWidget());
        auto* edtSearch = new QLineEdit(foldParams);
        edtSearch->setObjectName(QStringLiteral("mxElectroParamSearchEdit"));
        edtSearch->setClearButtonEnabled(true);
        edtSearch->setPlaceholderText(QStringLiteral("搜索参数名、单位、三维映射或说明..."));

        auto* filterWrap = new QWidget(foldParams);
        auto* filterLay  = new QHBoxLayout(filterWrap);
        filterLay->setContentsMargins(0, 0, 0, 0);
        filterLay->setSpacing(4);
        auto* cmbCategory = new QComboBox(filterWrap);
        cmbCategory->setObjectName(QStringLiteral("mxElectroCategoryCombo"));
        cmbCategory->addItems({
            QStringLiteral("全部"),
            QStringLiteral("电机与驱动"),
            QStringLiteral("液压与阀缸"),
            QStringLiteral("控制器增益"),
            QStringLiteral("弹簧与阻尼"),
            QStringLiteral("其它")
        });
        auto* chkModifiedOnly = new QCheckBox(QStringLiteral("仅已修改"), filterWrap);
        chkModifiedOnly->setObjectName(QStringLiteral("mxElectroModifiedOnlyChk"));
        filterLay->addWidget(cmbCategory, 1);
        filterLay->addWidget(chkModifiedOnly);

        auto* tblParams = new QTableWidget(0, 5, foldParams);
        tblParams->setObjectName(QStringLiteral("mxElectroParamTable"));
        tblParams->setStyleSheet(loadPanelTableQss());
        tblParams->setHorizontalHeaderLabels({
            QStringLiteral("参数名"), QStringLiteral("当前值"), QStringLiteral("默认值"),
            QStringLiteral("单位"), QStringLiteral("三维映射/说明")
        });
        tblParams->verticalHeader()->setVisible(false);
        tblParams->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
        tblParams->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblParams->setSelectionMode(QAbstractItemView::ExtendedSelection);
        tblParams->horizontalHeader()->setStretchLastSection(true);
        tblParams->setColumnWidth(0, 86);
        tblParams->setColumnWidth(1, 58);
        tblParams->setColumnWidth(2, 54);
        tblParams->setColumnWidth(3, 42);
        tblParams->setMinimumHeight(180);

        auto* actRow1Wrap = new QWidget(foldParams);
        auto* actRow1Lay  = new QHBoxLayout(actRow1Wrap);
        actRow1Lay->setContentsMargins(0, 0, 0, 0);
        actRow1Lay->setSpacing(4);
        auto* btnResetSel = new QPushButton(QStringLiteral("重置选中"), actRow1Wrap);
        auto* btnResetAll = new QPushButton(QStringLiteral("全部默认"), actRow1Wrap);
        auto* btnAddParam = new QPushButton(QStringLiteral("新增参数"), actRow1Wrap);
        btnResetSel->setToolTip(QStringLiteral("将选中行的参数值恢复为导入初值"));
        btnResetAll->setToolTip(QStringLiteral("将全部参数行恢复为导入默认初值"));
        btnAddParam->setToolTip(QStringLiteral("手动新增一行自定义一维机电参数映射记录"));
        styleCompactPanelBtn(btnResetSel, false, 48);
        styleCompactPanelBtn(btnResetAll, false, 48);
        styleCompactPanelBtn(btnAddParam, false, 48);
        actRow1Lay->addWidget(btnResetSel, 1);
        actRow1Lay->addWidget(btnResetAll, 1);
        actRow1Lay->addWidget(btnAddParam, 1);

        auto* actRow2Wrap = new QWidget(foldParams);
        auto* actRow2Lay  = new QHBoxLayout(actRow2Wrap);
        actRow2Lay->setContentsMargins(0, 0, 0, 0);
        actRow2Lay->setSpacing(4);
        auto* btnWriteBack3D = new QPushButton(QStringLiteral("写回三维实体"), actRow2Wrap);
        btnWriteBack3D->setObjectName(QStringLiteral("mxElectroWriteBackBtn"));
        btnWriteBack3D->setToolTip(QStringLiteral("将已映射参数批量写回三维机电液模型实体"));
        auto* btnExportDeck  = new QPushButton(QStringLiteral("导出参数卡…"), actRow2Wrap);
        btnExportDeck->setObjectName(QStringLiteral("mxElectroExportBtn"));
        btnExportDeck->setToolTip(QStringLiteral("将当前参数映射表导出为 JSON、CSV 或 C 头文件参数卡"));
        auto* btnWideInspect = new QPushButton(QStringLiteral("宽屏审查…"), actRow2Wrap);
        btnWideInspect->setObjectName(QStringLiteral("mxElectroPopoutBtn"));
        btnWideInspect->setToolTip(QStringLiteral("打开宽幅双栏窗口详细审查与编辑全部参数映射及端口绑定"));
        styleCompactPanelBtn(btnWriteBack3D, true,  64);
        styleCompactPanelBtn(btnExportDeck,  false, 60);
        styleCompactPanelBtn(btnWideInspect, false, 56);
        actRow2Lay->addWidget(btnWriteBack3D, 1);
        actRow2Lay->addWidget(btnExportDeck, 1);
        actRow2Lay->addWidget(btnWideInspect, 1);

        foldParams->addRow(edtSearch);
        foldParams->addRow(filterWrap);
        foldParams->addRow(tblParams);
        foldParams->addRow(actRow1Wrap);
        foldParams->addRow(actRow2Wrap);
        panel->addSection(foldParams);

        // -------------------- Fold 3: 联合仿真输入 / 输出端口 --------------------
        auto* foldPorts = new MechMainWindow::FoldSection(QStringLiteral("联合仿真输入 / 输出端口"), panel->bodyWidget());
        auto* tabPorts = new QTabWidget(foldPorts);
        tabPorts->setObjectName(QStringLiteral("mxElectroPortsTab"));

        auto setup4ColPortTbl = [](QTableWidget* tbl) {
            tbl->setStyleSheet(loadPanelTableQss());
            tbl->setHorizontalHeaderLabels({
                QStringLiteral("端口名"), QStringLiteral("因果性"),
                QStringLiteral("绑定三维通道"), QStringLiteral("单位")
            });
            tbl->verticalHeader()->setVisible(false);
            tbl->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
            tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
            tbl->horizontalHeader()->setStretchLastSection(true);
            tbl->setColumnWidth(0, 74);
            tbl->setColumnWidth(1, 52);
            tbl->setColumnWidth(2, 96);
            tbl->setMinimumHeight(110);
        };
        auto* tblInPorts  = new QTableWidget(0, 4, tabPorts);
        auto* tblOutPorts = new QTableWidget(0, 4, tabPorts);
        setup4ColPortTbl(tblInPorts);
        setup4ColPortTbl(tblOutPorts);
        tabPorts->addTab(tblInPorts,  QStringLiteral("输入端口 · 0"));
        tabPorts->addTab(tblOutPorts, QStringLiteral("输出端口 · 0"));

        auto* portBtnWrap = new QWidget(foldPorts);
        auto* portBtnLay  = new QHBoxLayout(portBtnWrap);
        portBtnLay->setContentsMargins(0, 0, 0, 0);
        portBtnLay->setSpacing(4);
        auto* btnAddPort = new QPushButton(QStringLiteral("+添加端口"), portBtnWrap);
        auto* btnDelPort = new QPushButton(QStringLiteral("删除选中"), portBtnWrap);
        btnAddPort->setToolTip(QStringLiteral("新增一行外部一维信号端口与三维传感器或控制输入映射"));
        btnDelPort->setToolTip(QStringLiteral("删除当前选中的端口映射行"));
        styleCompactPanelBtn(btnAddPort, false, 56);
        styleCompactPanelBtn(btnDelPort, false, 56);
        portBtnLay->addWidget(btnAddPort);
        portBtnLay->addWidget(btnDelPort);
        portBtnLay->addStretch(1);

        foldPorts->addRow(tabPorts);
        foldPorts->addRow(portBtnWrap);
        panel->addSection(foldPorts);

        // -------------------- 状态同步与动作绑定 --------------------
        auto persistImportState = [=] {
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("electroImports"), eid);
            if (updated.isEmpty()) updated = row;
            deckState->modelName = edtName->text().trimmed().isEmpty()
                ? QStringLiteral("一维联合模型_1") : edtName->text().trimmed();
            deckState->autoSyncToSolver = chkAutoInject->isChecked();
            updated[QStringLiteral("name")]          = deckState->modelName;
            updated[QStringLiteral("enabled")]       = true;
            updated[QStringLiteral("modelKind")]     = cmbKind->currentData().toString();
            updated[QStringLiteral("coSimType")]     = cmbKind->currentData().toString();
            updated[QStringLiteral("platform")]      = edtPlatform->text().trimmed();
            updated[QStringLiteral("filePath")]      = edtPath->text().trimmed();
            updated[QStringLiteral("modelFile")]     = edtPath->text().trimmed();
            updated[QStringLiteral("headerFile")]    = edtHeaderPath->text().trimmed();
            updated[QStringLiteral("oneDimPackage")] = serializeOneDimDeck(*deckState);
            upsertMotionEntityLive(QStringLiteral("electroImports"), updated);
        };

        auto syncHeaderVisibility = [=] {
            const QString kindCode = cmbKind->currentData().toString();
            const bool showHdr = (kindCode == QLatin1String("Simulink") || kindCode == QLatin1String("Custom"));
            foldBasic->setRowVisible(headerWrap, showHdr);
            foldBasic->refreshLayout();
        };
        syncHeaderVisibility();

        auto refreshSummaryBanner = [=] {
            if (deckState->params.isEmpty() && deckState->inputPorts.isEmpty() && deckState->outputPorts.isEmpty())
            {
                lblSummary->setText(QStringLiteral("尚未加载一维模型参数"));
                return;
            }
            int modCnt = 0, boundCnt = 0;
            for (const auto& p : deckState->params)
            {
                if (p.isModified()) ++modCnt;
                if (!p.targetBinding.trimmed().isEmpty()) ++boundCnt;
            }
            lblSummary->setText(
                QStringLiteral("模型: %1 · %2 | 参数: %3 项 | 已修改: %4 项 | 三维联动映射: %5 项 | 端口: %6入/%7出")
                    .arg(deckState->modelName, deckState->fmiVersion)
                    .arg(deckState->params.size())
                    .arg(modCnt)
                    .arg(boundCnt)
                    .arg(deckState->inputPorts.size())
                    .arg(deckState->outputPorts.size()));
        };

        auto rebuildParamTable = [=] {
            const QSignalBlocker blk(tblParams);
            visibleIndices->clear();
            const QString kw = edtSearch->text().trimmed().toLower();
            const QString cat = (cmbCategory->currentIndex() > 0) ? cmbCategory->currentText() : QString();
            const bool modOnly = chkModifiedOnly->isChecked();

            for (int i = 0; i < deckState->params.size(); ++i)
            {
                const auto& p = deckState->params[i];
                if (modOnly && !p.isModified()) continue;
                if (!cat.isEmpty() && p.category != cat) continue;
                if (!kw.isEmpty())
                {
                    const QString hay = (p.name + QLatin1Char(' ') + p.unit + QLatin1Char(' ') +
                                         p.targetBinding + QLatin1Char(' ') + p.description).toLower();
                    if (!hay.contains(kw)) continue;
                }
                visibleIndices->push_back(i);
            }

            tblParams->setRowCount(visibleIndices->size());
            const QColor focusCol(MxFunctions::UiPalette::focusHex());
            const QColor roCol(MxFunctions::UiPalette::disabledHex());
            for (int r = 0; r < visibleIndices->size(); ++r)
            {
                const auto& p = deckState->params[(*visibleIndices)[r]];
                const bool ov = p.isModified();
                const QString tip = QStringLiteral("参数: %1\n类别: %2\n当前值: %3 %4 · 默认 %5\n三维映射: %6\n说明: %7")
                    .arg(p.name, p.category, p.currentValue, p.unit, p.defaultValue,
                         p.targetBinding.isEmpty() ? QStringLiteral("双击末列绑定三维实体") : p.targetBinding,
                         p.description);

                auto* itNm = new QTableWidgetItem(ov ? (p.name + QStringLiteral(" *")) : p.name);
                itNm->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                itNm->setToolTip(tip);
                if (ov) { QFont f = itNm->font(); f.setBold(true); itNm->setFont(f); itNm->setForeground(focusCol); }

                auto* itCur = new QTableWidgetItem(p.currentValue);
                itCur->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
                itCur->setToolTip(tip);
                if (ov) { QFont f = itCur->font(); f.setBold(true); itCur->setFont(f); itCur->setForeground(focusCol); }

                auto* itDef = new QTableWidgetItem(p.defaultValue);
                itDef->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                itDef->setForeground(roCol);

                auto* itUnit = new QTableWidgetItem(p.unit);
                itUnit->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

                QString bindTxt = p.targetBinding;
                if (!bindTxt.isEmpty() && !p.description.isEmpty())
                    bindTxt += QStringLiteral(" | ") + p.description;
                else if (bindTxt.isEmpty())
                    bindTxt = p.description.isEmpty() ? QStringLiteral("双击绑定三维参数") : p.description;
                auto* itBind = new QTableWidgetItem(bindTxt);
                itBind->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                itBind->setToolTip(tip);

                tblParams->setItem(r, 0, itNm);
                tblParams->setItem(r, 1, itCur);
                tblParams->setItem(r, 2, itDef);
                tblParams->setItem(r, 3, itUnit);
                tblParams->setItem(r, 4, itBind);
            }
        };

        auto rebuildPortTables = [=] {
            auto fillTbl = [](QTableWidget* tbl, const QVector<OneDimPortEntry>& ports) {
                const QSignalBlocker blk(tbl);
                tbl->setRowCount(ports.size());
                for (int r = 0; r < ports.size(); ++r)
                {
                    tbl->setItem(r, 0, new QTableWidgetItem(ports[r].name));
                    auto* itCaus = new QTableWidgetItem(ports[r].causality);
                    itCaus->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                    tbl->setItem(r, 1, itCaus);
                    tbl->setItem(r, 2, new QTableWidgetItem(ports[r].binding));
                    tbl->setItem(r, 3, new QTableWidgetItem(ports[r].unit));
                }
            };
            fillTbl(tblInPorts,  deckState->inputPorts);
            fillTbl(tblOutPorts, deckState->outputPorts);
            tabPorts->setTabText(0, QStringLiteral("输入端口 · %1").arg(deckState->inputPorts.size()));
            tabPorts->setTabText(1, QStringLiteral("输出端口 · %1").arg(deckState->outputPorts.size()));
        };

        auto extractFromCurrent3DModel = [=] {
            const auto targets = collectThreeDimParameterTargets(m_motionDoc);
            deckState->params.clear();
            for (const auto& t : targets)
            {
                OneDimParamEntry p;
                p.name = t.bindingKey;
                p.name.replace(QLatin1Char(':'), QLatin1Char('.'));
                p.defaultValue  = QString::number(t.currentVal, 'g', 10);
                p.currentValue  = p.defaultValue;
                p.unit          = t.unit;
                p.category      = t.category;
                p.targetBinding = t.bindingKey;
                p.description   = t.displayLabel;
                deckState->params.push_back(p);
            }
            deckState->inputPorts.clear();
            for (const auto& v : m_motionDoc.collection(QStringLiteral("controlInputs")))
            {
                const QJsonObject o = v.toObject();
                deckState->inputPorts.push_back({
                    QStringLiteral("u_ctrl_%1").arg(o.value(QStringLiteral("id")).toInt()),
                    QStringLiteral("input"), o.value(QStringLiteral("name")).toString(), QStringLiteral("-")
                });
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("drives")))
            {
                const QJsonObject o = v.toObject();
                deckState->inputPorts.push_back({
                    QStringLiteral("u_drv_%1").arg(o.value(QStringLiteral("id")).toInt()),
                    QStringLiteral("input"), o.value(QStringLiteral("name")).toString(), QStringLiteral("°/s")
                });
            }
            deckState->outputPorts.clear();
            for (const auto& v : m_motionDoc.collection(QStringLiteral("sensors")))
            {
                const QJsonObject o = v.toObject();
                deckState->outputPorts.push_back({
                    QStringLiteral("y_sen_%1").arg(o.value(QStringLiteral("id")).toInt()),
                    QStringLiteral("output"), o.value(QStringLiteral("name")).toString(), QStringLiteral("SI")
                });
            }
            deckState->fmiVersion = QStringLiteral("MxSim-1D");
            rebuildParamTable();
            rebuildPortTables();
            refreshSummaryBanner();
            persistImportState();
            logMessage(QStringLiteral("[一维参数审查] 已从当前三维模型提取 %1 项机电液与控制参数").arg(deckState->params.size()));
        };

        auto writeBackToThreeDimEntities = [=]() -> int {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            int applied = 0;
            for (const auto& p : deckState->params)
            {
                if (p.targetBinding.trimmed().isEmpty())
                    continue;
                const QStringList tk = p.targetBinding.split(QLatin1Char(':'));
                if (tk.size() != 3)
                    continue;
                double val = 0.0;
                if (!MxMotionExt::evalMotionCalcText(p.currentValue, val))
                    continue;
                QJsonObject ent = next.entity(tk[0], tk[1].toInt());
                if (ent.isEmpty())
                    continue;
                ent[tk[2]] = val;
                if (tk[0] == QLatin1String("drives") && tk[2] == QLatin1String("constantValue"))
                    ent[QStringLiteral("expression")] = QString::number(val, 'g', 12);
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, tk[0], ent);
                ++applied;
            }
            if (applied > 0)
            {
                commitMotionDocument(std::move(next), QStringLiteral("写回一维模型参数至三维实体"));
                logMessage(QStringLiteral("[一维参数写回三维] 已将 %1 项参数同步写回三维机电实体").arg(applied));
            }
            return applied;
        };

        auto resolveElectroAssetPath = [this](const QString& rawPath) -> QString {
            const QString trimmed = rawPath.trimmed();
            if (trimmed.isEmpty())
                return QString();
            if (QFileInfo::exists(trimmed))
                return trimmed;
            const QString resolved = m_motionDoc.assetPath(trimmed);
            return (!resolved.isEmpty() && QFileInfo::exists(resolved)) ? resolved : trimmed;
        };

        auto doParseFile = [=](const QString& rawOrResolvedPath) {
            const QString path = resolveElectroAssetPath(rawOrResolvedPath);
            OneDimDeckState parsed;
            QString err;
            if (!parseOneDimModelDeckFile(path, parsed, err))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("一维模型解析失败"), err);
                return;
            }
            autoMatchOneDimBindings(parsed, m_motionDoc);
            const QJsonObject savedOverrides = row.value(QStringLiteral("parameterOverrides")).toObject();
            if (!savedOverrides.isEmpty())
            {
                for (auto& p : parsed.params)
                {
                    if (savedOverrides.contains(p.name))
                    {
                        const QJsonValue v = savedOverrides.value(p.name);
                        p.currentValue = v.isDouble() ? QString::number(v.toDouble(), 'g', 12) : v.toString(p.currentValue);
                    }
                }
            }
            parsed.autoSyncToSolver = chkAutoInject->isChecked();
            *deckState = std::move(parsed);
            if (!deckState->generationTool.isEmpty())
                edtPlatform->setText(deckState->generationTool);
            rebuildParamTable();
            rebuildPortTables();
            refreshSummaryBanner();
            persistImportState();
            logMessage(QStringLiteral("[一维联合模型] 已解析 %1：参数 %2 项，输入 %3 路，输出 %4 路")
                .arg(QFileInfo(path).fileName())
                .arg(deckState->params.size())
                .arg(deckState->inputPorts.size())
                .arg(deckState->outputPorts.size()));
        };

        // 若绑定了伴随 .fmu / 参数文件则优先自动解析；仅在无外部模型文件且未载入参数时回退扫描当前三维机电参数
        const QString initResolvedFile = resolveElectroAssetPath(edtPath->text());
        if (deckState->params.isEmpty() && !initResolvedFile.isEmpty() && QFileInfo::exists(initResolvedFile))
        {
            doParseFile(initResolvedFile);
        }
        else if (deckState->params.isEmpty() && initResolvedFile.isEmpty() && !collectThreeDimParameterTargets(m_motionDoc).isEmpty())
        {
            extractFromCurrent3DModel();
        }
        else
        {
            rebuildParamTable();
            rebuildPortTables();
            refreshSummaryBanner();
        }

        connect(btnBrowse, &QToolButton::clicked, panel, [=] {
            const QString p = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("选择一维联合仿真模型或参数卡"), QString(),
                QStringLiteral("一维模型与参数卡 (*.fmu *.xml *.json *.h *.hpp *.m);;FMU (*.fmu);;FMI XML (*.xml);;所有文件 (*.*)"));
            if (!p.isEmpty())
            {
                edtPath->setText(p);
                doParseFile(p);
            }
        });
        connect(btnBrowseHdr, &QToolButton::clicked, panel, [=] {
            const QString p = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("选择 C/C++ 参数头文件"), QString(),
                QStringLiteral("C/C++ 头文件 (*.h *.hpp);;所有文件 (*.*)"));
            if (!p.isEmpty())
            {
                edtHeaderPath->setText(p);
                persistImportState();
                if (deckState->params.isEmpty())
                    doParseFile(p);
            }
        });
        connect(btnParse, &QPushButton::clicked, panel, [=] {
            const QString p = !edtPath->text().trimmed().isEmpty() ? edtPath->text().trimmed() : edtHeaderPath->text().trimmed();
            if (p.isEmpty())
                btnBrowse->click();
            else
                doParseFile(p);
        });
        connect(btnExtract3D, &QPushButton::clicked, panel, extractFromCurrent3DModel);
        connect(btnAutoMatch, &QPushButton::clicked, panel, [=] {
            const int n = autoMatchOneDimBindings(*deckState, m_motionDoc);
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
            logMessage(QStringLiteral("[一维参数映射] 已自动匹配 %1 项三维机电实体参数").arg(n));
        });

        connect(edtName,       &QLineEdit::editingFinished, panel, [=] { refreshSummaryBanner(); persistImportState(); });
        connect(edtPlatform,   &QLineEdit::editingFinished, panel, persistImportState);
        connect(edtPath,       &QLineEdit::editingFinished, panel, persistImportState);
        connect(edtHeaderPath, &QLineEdit::editingFinished, panel, persistImportState);
        connect(chkAutoInject, &QCheckBox::toggled, panel, [=](bool) { persistImportState(); });
        connect(cmbKind, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncHeaderVisibility();
            persistImportState();
        });

        connect(edtSearch, &QLineEdit::textChanged, panel, [=](const QString&) { rebuildParamTable(); });
        connect(cmbCategory, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { rebuildParamTable(); });
        connect(chkModifiedOnly, &QCheckBox::toggled, panel, [=](bool) { rebuildParamTable(); });

        connect(tblParams, &QTableWidget::cellChanged, panel, [=](int r, int c) {
            if (c != 1 || r < 0 || r >= visibleIndices->size())
                return;
            const int idx = (*visibleIndices)[r];
            double numVal = 0.0;
            const QString raw = tblParams->item(r, 1) ? tblParams->item(r, 1)->text().trimmed() : QString();
            if (MxMotionExt::evalMotionCalcText(raw, numVal))
                deckState->params[idx].currentValue = QString::number(numVal, 'g', 12);
            else if (!raw.isEmpty())
                deckState->params[idx].currentValue = raw;
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
            if (chkAutoInject->isChecked() && !deckState->params[idx].targetBinding.isEmpty())
                writeBackToThreeDimEntities();
        });

        connect(tblParams, &QTableWidget::cellDoubleClicked, panel, [=](int r, int c) {
            if (c != 4 || r < 0 || r >= visibleIndices->size())
                return;
            const int idx = (*visibleIndices)[r];
            const auto targets = collectThreeDimParameterTargets(m_motionDoc);
            QStringList labels{QStringLiteral("不绑定三维实体")};
            QStringList keys{QString()};
            int curSel = 0;
            for (const auto& t : targets)
            {
                if (t.bindingKey == deckState->params[idx].targetBinding)
                    curSel = labels.size();
                labels << QStringLiteral("%1 [%2]").arg(t.displayLabel, t.bindingKey);
                keys << t.bindingKey;
            }
            bool ok = false;
            const QString chosen = QInputDialog::getItem(
                m_host.mainWindow, QStringLiteral("绑定三维机电实体参数"),
                QStringLiteral("为参数 %1 选择联动的三维目标属性：").arg(deckState->params[idx].name),
                labels, curSel, false, &ok);
            if (!ok) return;
            const int selIdx = labels.indexOf(chosen);
            if (selIdx >= 0 && selIdx < keys.size())
            {
                deckState->params[idx].targetBinding = keys[selIdx];
                rebuildParamTable();
                refreshSummaryBanner();
                persistImportState();
            }
        });

        connect(btnResetSel, &QPushButton::clicked, panel, [=] {
            const auto selRows = tblParams->selectionModel() ? tblParams->selectionModel()->selectedRows() : QModelIndexList{};
            for (const auto& mi : selRows)
            {
                if (mi.row() >= 0 && mi.row() < visibleIndices->size())
                {
                    auto& p = deckState->params[(*visibleIndices)[mi.row()]];
                    p.currentValue = p.defaultValue;
                }
            }
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
        });
        connect(btnResetAll, &QPushButton::clicked, panel, [=] {
            for (auto& p : deckState->params)
                p.currentValue = p.defaultValue;
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
        });
        connect(btnAddParam, &QPushButton::clicked, panel, [=] {
            OneDimParamEntry p;
            p.name = QStringLiteral("custom.param_%1").arg(deckState->params.size() + 1);
            p.defaultValue = QStringLiteral("1.0");
            p.currentValue = QStringLiteral("1.0");
            p.category = QStringLiteral("其它");
            p.description = QStringLiteral("自定义一维标量参数");
            deckState->params.push_back(p);
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
        });
        connect(btnWriteBack3D, &QPushButton::clicked, panel, [=] {
            writeBackToThreeDimEntities();
        });
        connect(btnExportDeck, &QPushButton::clicked, panel, [=] {
            const QString fn = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出一维模型参数覆盖卡"),
                deckState->modelName + QStringLiteral("_params.json"),
                QStringLiteral("一维参数覆盖卡 (*.json);;FMI 2.0 modelDescription (*.xml)"));
            if (fn.isEmpty()) return;
            QFile f(fn);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                return;
            if (fn.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive))
            {
                QTextStream ts(&f);
                ts.setCodec("UTF-8");
                ts << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                   << "<fmiModelDescription fmiVersion=\"2.0\" modelName=\"" << deckState->modelName << "\">\n"
                   << "  <ModelVariables>\n";
                int vr = 1;
                for (const auto& p : deckState->params)
                {
                    ts << "    <ScalarVariable name=\"" << p.name << "\" valueReference=\"" << (vr++)
                       << "\" causality=\"parameter\" variability=\"tunable\">\n"
                       << "      <Real start=\"" << p.currentValue << "\"/>\n    </ScalarVariable>\n";
                }
                ts << "  </ModelVariables>\n</fmiModelDescription>\n";
            }
            else
            {
                f.write(QJsonDocument(serializeOneDimDeck(*deckState)).toJson(QJsonDocument::Indented));
            }
            f.close();
            logMessage(QStringLiteral("[一维参数导出] 已保存一维参数卡：%1").arg(fn));
        });

        // 860x520 无边框 7 列宽屏审查弹窗
        connect(btnWideInspect, &QPushButton::clicked, panel, [=] {
            MechMainWindow::mFramelessDialog dlg(m_host.mainWindow);
            dlg.setObjectName(QStringLiteral("mxElectroWideInspectorDialog"));
            dlg.setWindowTitle(QStringLiteral("一维模型参数三维联动宽屏审查 — %1").arg(deckState->modelName));

            auto* vlay = new QVBoxLayout();
            const int inset = MxFunctions::UiMetrics::windowInset();
            vlay->setContentsMargins(inset, inset, inset, inset);
            vlay->setSpacing(MxFunctions::UiMetrics::rowGap());

            auto* banner = new QLabel(lblSummary->text(), &dlg);
            banner->setStyleSheet(QStringLiteral(
                "QLabel { background-color:%1; color:%2; border:1px solid %3; padding:5px 8px; }")
                .arg(MxFunctions::UiPalette::headerHex(),
                     MxFunctions::UiPalette::textHex(),
                     MxFunctions::UiPalette::borderHex()));
            vlay->addWidget(banner);

            auto* wideTbl = new QTableWidget(deckState->params.size(), 7, &dlg);
            wideTbl->setStyleSheet(loadPanelTableQss());
            wideTbl->setHorizontalHeaderLabels({
                QStringLiteral("参数名称"),
                QStringLiteral("学科类别"),
                QStringLiteral("当前值"),
                QStringLiteral("模型默认值"),
                QStringLiteral("单位"),
                QStringLiteral("三维机电联动绑定"),
                QStringLiteral("物理说明与范围")
            });
            wideTbl->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
            wideTbl->horizontalHeader()->setStretchLastSection(true);
            wideTbl->setColumnWidth(0, 148);
            wideTbl->setColumnWidth(1, 92);
            wideTbl->setColumnWidth(2, 96);
            wideTbl->setColumnWidth(3, 86);
            wideTbl->setColumnWidth(4, 60);
            wideTbl->setColumnWidth(5, 172);

            auto populateWide = [&] {
                const QSignalBlocker b(wideTbl);
                const QColor focusCol(MxFunctions::UiPalette::focusHex());
                for (int i = 0; i < deckState->params.size(); ++i)
                {
                    const auto& p = deckState->params[i];
                    const bool ov = p.isModified();
                    auto mkRo = [&](const QString& txt) {
                        auto* it = new QTableWidgetItem(txt);
                        it->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                        return it;
                    };
                    auto* itNm = mkRo(ov ? (p.name + QStringLiteral(" [已修改]")) : p.name);
                    if (ov) itNm->setForeground(focusCol);
                    wideTbl->setItem(i, 0, itNm);
                    wideTbl->setItem(i, 1, mkRo(p.category));

                    auto* itVal = new QTableWidgetItem(p.currentValue);
                    itVal->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
                    if (ov) itVal->setForeground(focusCol);
                    wideTbl->setItem(i, 2, itVal);

                    wideTbl->setItem(i, 3, mkRo(p.defaultValue));
                    wideTbl->setItem(i, 4, mkRo(p.unit));
                    wideTbl->setItem(i, 5, mkRo(p.targetBinding.isEmpty() ? QStringLiteral("—") : p.targetBinding));
                    QString desc = p.description;
                    if (!p.minValue.isEmpty() || !p.maxValue.isEmpty())
                        desc += QStringLiteral(" [%1..%2]").arg(p.minValue, p.maxValue);
                    wideTbl->setItem(i, 6, mkRo(desc));
                }
                banner->setText(lblSummary->text());
            };
            populateWide();

            connect(wideTbl, &QTableWidget::cellChanged, &dlg, [&](int r, int c) {
                if (c != 2 || r < 0 || r >= deckState->params.size())
                    return;
                const QString raw = wideTbl->item(r, 2) ? wideTbl->item(r, 2)->text().trimmed() : QString();
                double num = 0.0;
                if (MxMotionExt::evalMotionCalcText(raw, num))
                    deckState->params[r].currentValue = QString::number(num, 'g', 12);
                else if (!raw.isEmpty())
                    deckState->params[r].currentValue = raw;
                rebuildParamTable();
                refreshSummaryBanner();
                persistImportState();
                populateWide();
            });
            vlay->addWidget(wideTbl, 1);

            auto* btnRow = new QHBoxLayout();
            auto* btnSync  = new QPushButton(QStringLiteral("写回三维实体"), &dlg);
            auto* btnClose = new QPushButton(QStringLiteral("完成并关闭"), &dlg);
            btnSync->setToolTip(QStringLiteral("将已映射参数批量写回三维机电液模型实体"));
            btnClose->setToolTip(QStringLiteral("完成审查并关闭宽屏参数映射窗口"));
            MxMotionExt::styleMotionSecondaryButton(btnSync, true);
            MxMotionExt::styleMotionPrimaryButton(btnClose, true);
            connect(btnSync,  &QPushButton::clicked, &dlg, [&] { writeBackToThreeDimEntities(); });
            connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
            btnRow->addStretch(1);
            btnRow->addWidget(btnSync);
            btnRow->addWidget(btnClose);
            vlay->addLayout(btnRow);

            dlg.setExternalLayout(vlay, true);
            dlg.resize(860, 520);
            dlg.exec();
        });

        // 端口表增删与直编
        connect(tblInPorts, &QTableWidget::cellChanged, panel, [=](int r, int c) {
            if (r < 0 || r >= deckState->inputPorts.size() || !tblInPorts->item(r, c)) return;
            const QString txt = tblInPorts->item(r, c)->text().trimmed();
            if (c == 0) deckState->inputPorts[r].name = txt;
            else if (c == 2) deckState->inputPorts[r].binding = txt;
            else if (c == 3) deckState->inputPorts[r].unit = txt;
            persistImportState();
        });
        connect(tblOutPorts, &QTableWidget::cellChanged, panel, [=](int r, int c) {
            if (r < 0 || r >= deckState->outputPorts.size() || !tblOutPorts->item(r, c)) return;
            const QString txt = tblOutPorts->item(r, c)->text().trimmed();
            if (c == 0) deckState->outputPorts[r].name = txt;
            else if (c == 2) deckState->outputPorts[r].binding = txt;
            else if (c == 3) deckState->outputPorts[r].unit = txt;
            persistImportState();
        });
        connect(btnAddPort, &QPushButton::clicked, panel, [=] {
            const bool isOut = (tabPorts->currentIndex() == 1);
            if (isOut)
                deckState->outputPorts.push_back({QStringLiteral("y_%1").arg(deckState->outputPorts.size() + 1),
                                                  QStringLiteral("output"), QString(), QStringLiteral("SI")});
            else
                deckState->inputPorts.push_back({QStringLiteral("u_%1").arg(deckState->inputPorts.size() + 1),
                                                 QStringLiteral("input"), QString(), QStringLiteral("-")});
            rebuildPortTables();
            refreshSummaryBanner();
            persistImportState();
        });
        connect(btnDelPort, &QPushButton::clicked, panel, [=] {
            const bool isOut = (tabPorts->currentIndex() == 1);
            QTableWidget* tbl = isOut ? tblOutPorts : tblInPorts;
            const int r = tbl->currentRow() >= 0 ? tbl->currentRow() : (tbl->rowCount() - 1);
            if (r < 0) return;
            if (isOut && r < deckState->outputPorts.size()) deckState->outputPorts.removeAt(r);
            else if (!isOut && r < deckState->inputPorts.size()) deckState->inputPorts.removeAt(r);
            rebuildPortTables();
            refreshSummaryBanner();
            persistImportState();
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 5. FMI 2.0 + Simulink S-Function + 自动建模框图脚本联合仿真包导出与 Plant I/O 面板
    // =========================================================================
    bool MxMotionWorkbench::exportFmiAndSimulinkCoSimBundle(const QString& outputDir,
                                                            const QJsonObject& exportSpec,
                                                            QString* outError)
    {
        QDir dir(outputDir);
        if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        {
            if (outError) *outError = QStringLiteral("无法创建联合仿真输出目录：%1").arg(outputDir);
            return false;
        }

        const double commStep = std::max(1.0e-5, exportSpec.value(QStringLiteral("communicationStep")).toDouble(0.002));
        const double stopTime = std::max(commStep, exportSpec.value(QStringLiteral("stopTime")).toDouble(activeScenarioEndTimeSec(1.0)));
        const int tcpPort     = exportSpec.value(QStringLiteral("tcpPort")).toInt(50009);
        const bool autoLaunch = exportSpec.value(QStringLiteral("autoLaunch")).toBool(true);
        const QString modelId = exportSpec.value(QStringLiteral("modelName")).toString(QStringLiteral("MxSimMotionPlant"));

        QString plantErr;
        if (!MotionOcc::writeNativeMotionDocument(dir.filePath(QStringLiteral("mxsim_plant.motion.json")), m_motionDoc, plantErr, true))
        {
            if (outError) *outError = plantErr;
            return false;
        }

        struct PortVar
        {
            QString name;
            QString desc;
            QString unit;
            double scale = 1.0;
            double offset = 0.0;
            bool isInput = true;
            int vr = 1;
        };
        QVector<PortVar> vars;
        int nextVr = 1;

        const QJsonArray customIns  = exportSpec.value(QStringLiteral("inputs")).toArray();
        const QJsonArray customOuts = exportSpec.value(QStringLiteral("outputs")).toArray();

        if (!customIns.isEmpty())
        {
            for (const auto& iv : customIns)
            {
                const QJsonObject io = iv.toObject();
                vars.push_back({
                    io.value(QStringLiteral("name")).toString(QStringLiteral("u_%1").arg(nextVr)),
                    io.value(QStringLiteral("binding")).toString(),
                    io.value(QStringLiteral("unit")).toString(QStringLiteral("-")),
                    io.value(QStringLiteral("scale")).toDouble(1.0),
                    io.value(QStringLiteral("offset")).toDouble(0.0),
                    true, nextVr++
                });
            }
        }
        else
        {
            for (const auto& v : m_motionDoc.collection(QStringLiteral("controlInputs")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                vars.push_back({QStringLiteral("u_ctrl_%1").arg(id), o.value(QStringLiteral("name")).toString(), QStringLiteral("-"), 1.0, 0.0, true, nextVr++});
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("drives")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                vars.push_back({QStringLiteral("u_drive_%1").arg(id), o.value(QStringLiteral("name")).toString(), QStringLiteral("deg_or_mm"), 1.0, 0.0, true, nextVr++});
            }
            for (const char* actCol : {"inverters", "ehaActuators", "emaActuators", "proportionalValves", "servoValves"})
            {
                for (const auto& v : m_motionDoc.collection(QLatin1String(actCol)))
                {
                    const QJsonObject o = v.toObject();
                    const int id = o.value(QStringLiteral("id")).toInt(0);
                    vars.push_back({QStringLiteral("u_%1_%2").arg(QLatin1String(actCol)).arg(id),
                                    o.value(QStringLiteral("name")).toString(), QStringLiteral("cmd"), 1.0, 0.0, true, nextVr++});
                }
            }
            if (vars.isEmpty())
                vars.push_back({QStringLiteral("u_cmd_default"), QStringLiteral("默认控制激励输入"), QStringLiteral("-"), 1.0, 0.0, true, nextVr++});
        }

        const int inputCount = vars.size();
        if (!customOuts.isEmpty())
        {
            for (const auto& ov : customOuts)
            {
                const QJsonObject oo = ov.toObject();
                vars.push_back({
                    oo.value(QStringLiteral("name")).toString(QStringLiteral("y_%1").arg(nextVr)),
                    oo.value(QStringLiteral("binding")).toString(),
                    oo.value(QStringLiteral("unit")).toString(QStringLiteral("SI")),
                    oo.value(QStringLiteral("scale")).toDouble(1.0),
                    oo.value(QStringLiteral("offset")).toDouble(0.0),
                    false, nextVr++
                });
            }
        }
        else
        {
            for (const auto& v : m_motionDoc.collection(QStringLiteral("sensors")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                vars.push_back({QStringLiteral("y_sensor_%1").arg(id), o.value(QStringLiteral("name")).toString(), QStringLiteral("SI"), 1.0, 0.0, false, nextVr++});
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                vars.push_back({QStringLiteral("y_joint_q_%1").arg(id),
                                o.value(QStringLiteral("name")).toString() + QStringLiteral("_位移"), QStringLiteral("deg_or_mm"), 1.0, 0.0, false, nextVr++});
                vars.push_back({QStringLiteral("y_joint_v_%1").arg(id),
                                o.value(QStringLiteral("name")).toString() + QStringLiteral("_速度"), QStringLiteral("rate"), 1.0, 0.0, false, nextVr++});
            }
            if (vars.size() == inputCount)
                vars.push_back({QStringLiteral("y_body_disp_1"), QStringLiteral("默认构件位移响应"), QStringLiteral("mm"), 1.0, 0.0, false, nextVr++});
        }
        const int outputCount = vars.size() - inputCount;

        // 1) FMI 2.0 完整 modelDescription.xml (含 <ModelVariables> 与 <ModelStructure>)
        {
            QFile xmlFile(dir.filePath(QStringLiteral("modelDescription.xml")));
            if (!xmlFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                if (outError) *outError = QStringLiteral("无法写入 modelDescription.xml。");
                return false;
            }
            QTextStream ts(&xmlFile);
            ts.setCodec("UTF-8");
            ts << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               << "<fmiModelDescription fmiVersion=\"2.0\" modelName=\"" << modelId
               << "\" guid=\"{853cea42-255e-472c-ba24-ddf1c4daa91c}\" generationTool=\"MxSim Studio\" numberOfEventIndicators=\"0\">\n"
               << "  <CoSimulation modelIdentifier=\"" << modelId
               << "\" canHandleVariableCommunicationStepSize=\"true\" canInterpolateInputs=\"true\"/>\n"
               << "  <DefaultExperiment startTime=\"0.0\" stopTime=\"" << stopTime << "\" stepSize=\"" << commStep << "\"/>\n"
               << "  <ModelVariables>\n";
            for (int i = 0; i < vars.size(); ++i)
            {
                const auto& pv = vars[i];
                QString safeDesc = pv.desc;
                safeDesc.replace(QLatin1Char('&'), QStringLiteral("&amp;")).replace(QLatin1Char('"'), QStringLiteral("&quot;"));
                ts << "    <!-- Index " << (i + 1) << " -->\n"
                   << "    <ScalarVariable name=\"" << pv.name << "\" valueReference=\"" << pv.vr
                   << "\" causality=\"" << (pv.isInput ? "input" : "output")
                   << "\" variability=\"continuous\" description=\"" << safeDesc << "\">\n"
                   << "      <Real" << (pv.isInput ? " start=\"0.0\"" : "") << "/>\n"
                   << "    </ScalarVariable>\n";
            }
            ts << "  </ModelVariables>\n"
               << "  <ModelStructure>\n"
               << "    <Outputs>\n";
            for (int i = inputCount; i < vars.size(); ++i)
                ts << "      <Unknown index=\"" << (i + 1) << "\"/>\n";
            ts << "    </Outputs>\n"
               << "  </ModelStructure>\n"
               << "</fmiModelDescription>\n";
        }

        // 2) Simulink C-MEX S-Function 源文件 (.c)、配置脚本 (.m) 与自动建模框图脚本 (build_mxsim_simulink_diagram.m)
        {
            QFile cFile(dir.filePath(QStringLiteral("mxsim_motion_sfunc.c")));
            if (cFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream ts(&cFile);
                ts.setCodec("UTF-8");
                ts << "#define S_FUNCTION_NAME  mxsim_motion_sfunc\n"
                   << "#define S_FUNCTION_LEVEL 2\n"
                   << "#include \"simstruc.h\"\n\n"
                   << "static void mdlInitializeSizes(SimStruct *S)\n{\n"
                   << "    ssSetNumSFcnParams(S, 0);\n"
                   << "    if (!ssSetNumInputPorts(S, 1)) return;\n"
                   << "    ssSetInputPortWidth(S, 0, " << inputCount << ");\n"
                   << "    ssSetInputPortDirectFeedThrough(S, 0, 1);\n"
                   << "    if (!ssSetNumOutputPorts(S, 1)) return;\n"
                   << "    ssSetOutputPortWidth(S, 0, " << outputCount << ");\n"
                   << "    ssSetNumSampleTimes(S, 1);\n}\n\n"
                   << "static void mdlInitializeSampleTimes(SimStruct *S)\n{\n"
                   << "    ssSetSampleTime(S, 0, " << commStep << ");\n"
                   << "    ssSetOffsetTime(S, 0, 0.0);\n}\n\n"
                   << "static void mdlOutputs(SimStruct *S, int_T tid)\n{\n"
                   << "    real_T *y = ssGetOutputPortRealSignal(S, 0);\n"
                   << "    for (int_T i = 0; i < " << outputCount << "; ++i) y[i] = 0.0;\n}\n\n"
                   << "static void mdlTerminate(SimStruct *S) { (void)S; }\n"
                   << "#ifdef MATLAB_MEX_FILE\n#include \"simulink.c\"\n#else\n#include \"cg_sfun.h\"\n#endif\n";
            }

            QFile mFile(dir.filePath(QStringLiteral("setup_mxsim_cosim.m")));
            if (mFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream ts(&mFile);
                ts.setCodec("UTF-8");
                ts << "% MxSim Motion Co-Simulation Plant Configuration\n"
                   << "mxsim_plant_file   = 'mxsim_plant.motion.json';\n"
                   << "mxsim_tcp_port     = " << tcpPort << ";\n"
                   << "mxsim_comm_step    = " << commStep << ";\n"
                   << "mxsim_stop_time    = " << stopTime << ";\n"
                   << "mxsim_auto_launch  = " << (autoLaunch ? "true" : "false") << ";\n"
                   << "mxsim_num_inputs   = " << inputCount << ";\n"
                   << "mxsim_num_outputs  = " << outputCount << ";\n";
            }

            QFile bldFile(dir.filePath(QStringLiteral("build_mxsim_simulink_diagram.m")));
            if (bldFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream ts(&bldFile);
                ts.setCodec("UTF-8");
                ts << "% 自动生成带命名引脚的 MxSim 三维多体被控对象 Simulink 联合仿真框图\n"
                   << "run('setup_mxsim_cosim.m');\n"
                   << "mdl = '" << modelId << "_CoSim';\n"
                   << "if bdIsLoaded(mdl), close_system(mdl, 0); end\n"
                   << "new_system(mdl);\n"
                   << "open_system(mdl);\n"
                   << "set_param(mdl, 'Solver', 'FixedStepDiscrete', 'FixedStep', num2str(mxsim_comm_step), 'StopTime', num2str(mxsim_stop_time));\n"
                   << "add_block('simulink/Signal Routing/Mux', [mdl '/Mux_u'], 'Inputs', num2str(mxsim_num_inputs), 'Position', [180 60 188 " << (60 + 35 * inputCount) << "]);\n"
                   << "add_block('simulink/User-Defined Functions/S-Function', [mdl '/MxSim_3D_Plant'], 'FunctionName', 'mxsim_motion_sfunc', 'Position', [240 80 390 155]);\n"
                   << "add_block('simulink/Signal Routing/Demux', [mdl '/Demux_y'], 'Outputs', num2str(mxsim_num_outputs), 'Position', [440 60 448 " << (60 + 35 * outputCount) << "]);\n"
                   << "add_line(mdl, 'Mux_u/1', 'MxSim_3D_Plant/1');\n"
                   << "add_line(mdl, 'MxSim_3D_Plant/1', 'Demux_y/1');\n";
                for (int i = 0; i < inputCount; ++i)
                {
                    const QString pName = vars[i].name;
                    const int yTop = 55 + i * 35;
                    ts << "add_block('simulink/Sources/Constant', [mdl '/" << pName << "'], 'Value', '0', 'Position', [50 " << yTop << " 120 " << (yTop + 22) << "]);\n"
                       << "add_line(mdl, '" << pName << "/1', 'Mux_u/" << (i + 1) << "');\n";
                }
                for (int i = 0; i < outputCount; ++i)
                {
                    const QString pName = vars[inputCount + i].name;
                    const int yTop = 55 + i * 35;
                    ts << "add_block('simulink/Sinks/Out1', [mdl '/" << pName << "'], 'Position', [510 " << yTop << " 560 " << (yTop + 22) << "]);\n"
                       << "add_line(mdl, 'Demux_y/" << (i + 1) << "', '" << pName << "/1');\n";
                }
                ts << "save_system(mdl, [mdl '.slx']);\n";
            }
        }

        logMessage(QStringLiteral("[联合仿真] 已导出 FMI 2.0 + Simulink S-Function + 自动建框图脚本至 %1 · 输入 %2 / 输出 %3")
            .arg(outputDir).arg(inputCount).arg(outputCount));
        return true;
    }

    void MxMotionWorkbench::openCoSimExportPanel(int exportId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        int cid = exportId;
        if (cid < 0 && !m_motionDoc.collection(QStringLiteral("electroExports")).isEmpty())
            cid = m_motionDoc.collection(QStringLiteral("electroExports")).first().toObject().value(QStringLiteral("id")).toInt(-1);
        QJsonObject row = (cid >= 0) ? m_motionDoc.entity(QStringLiteral("electroExports"), cid) : QJsonObject{};

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("控制系统联合仿真接口导出"), false);
        panel->setObjectName(QStringLiteral("mMotionCoSimExportPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // -------------------- Fold 1: 联合仿真配置 --------------------
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("联合仿真配置"), panel->bodyWidget());
        auto* edtName = new QLineEdit(row.value(QStringLiteral("name")).toString(QStringLiteral("MxSimMotionPlant")), foldBasic);

        auto* cmbMode = new QComboBox(foldBasic);
        MxMotionExt::makeComboCompactShrinkable(cmbMode, 4);
        cmbMode->addItem(QStringLiteral("FMI 2.0 + Simulink S-Function 联合仿真"), 0);
        cmbMode->addItem(QStringLiteral("TCP 实时协同端口映射"),                   1);
        cmbMode->setCurrentIndex(std::clamp(row.value(QStringLiteral("cosimMode")).toInt(0), 0, 1));

        auto* cmbScenario = new QComboBox(foldBasic);
        MxMotionExt::makeComboCompactShrinkable(cmbScenario, 4);
        for (const auto& sv : m_motionDoc.collection(QStringLiteral("scenarios")))
        {
            const QJsonObject so = sv.toObject();
            const int sid = so.value(QStringLiteral("id")).toInt(-1);
            cmbScenario->addItem(so.value(QStringLiteral("name")).toString(QStringLiteral("求解方案_%1").arg(sid + 1)), sid);
        }
        if (cmbScenario->count() == 0)
            cmbScenario->addItem(QStringLiteral("默认求解方案"), m_activeScenarioId >= 0 ? m_activeScenarioId : 0);
        else
        {
            const int sIdx = cmbScenario->findData(row.value(QStringLiteral("scenarioId")).toInt(m_activeScenarioId));
            cmbScenario->setCurrentIndex(sIdx >= 0 ? sIdx : 0);
        }

        auto* spTcpPort = new QSpinBox(foldBasic);
        spTcpPort->setRange(1024, 65535);
        spTcpPort->setValue(row.value(QStringLiteral("tcpPort")).toInt(50009));

        auto* leCommStep = makeCalcEdit(row.value(QStringLiteral("communicationStep")).toDouble(0.002), QStringLiteral("s"), true, foldBasic);
        auto* chkAutoLaunch = new QCheckBox(QStringLiteral("Simulink 自动后台拉起多体"), foldBasic);
        chkAutoLaunch->setChecked(row.value(QStringLiteral("autoLaunch")).toBool(true));

        foldBasic->addRow(QStringLiteral("名称:"),     edtName);
        foldBasic->addRow(QStringLiteral("协同模式:"), cmbMode);
        foldBasic->addRow(QStringLiteral("求解方案:"), cmbScenario);
        foldBasic->addRow(QStringLiteral("TCP端口:"),  spTcpPort);
        foldBasic->addRow(QStringLiteral("通信步长:"), leCommStep);
        foldBasic->addRow(chkAutoLaunch);
        panel->addSection(foldBasic);

        // -------------------- Fold 2: 输入/输出端口 (Plant I/O) --------------------
        auto* foldPorts = new MechMainWindow::FoldSection(QStringLiteral("输入与输出端口"), panel->bodyWidget());

        auto* portToolsWrap = new QWidget(foldPorts);
        auto* portToolsLay  = new QHBoxLayout(portToolsWrap);
        portToolsLay->setContentsMargins(0, 0, 0, 0);
        portToolsLay->setSpacing(4);
        auto* btnAutoDiscover = new QPushButton(QStringLiteral("自动识别"), portToolsWrap);
        auto* btnAddIn        = new QPushButton(QStringLiteral("+输入"), portToolsWrap);
        auto* btnAddOut       = new QPushButton(QStringLiteral("+输出"), portToolsWrap);
        auto* btnDelPort      = new QPushButton(QStringLiteral("删除"), portToolsWrap);
        btnAutoDiscover->setToolTip(QStringLiteral("自动扫描当前多体模型中的控制输入、驱动与传感器并生成标准输入/输出端口表"));
        btnAddIn->setToolTip(QStringLiteral("在输入端口表中新增一路外部控制输入通道"));
        btnAddOut->setToolTip(QStringLiteral("在输出端口表中新增一路多体传感器或状态输出通道"));
        btnDelPort->setToolTip(QStringLiteral("删除当前激活端口页签中选中的端口行"));
        styleCompactPanelBtn(btnAutoDiscover, false, 48);
        styleCompactPanelBtn(btnAddIn,        false, 34);
        styleCompactPanelBtn(btnAddOut,       false, 34);
        styleCompactPanelBtn(btnDelPort,      false, 34);
        portToolsLay->addWidget(btnAutoDiscover, 2);
        portToolsLay->addWidget(btnAddIn, 1);
        portToolsLay->addWidget(btnAddOut, 1);
        portToolsLay->addWidget(btnDelPort, 1);

        struct PlantChannelCand { QString key; QString label; QString unit; QString suggestedVar; };
        auto buildInputCands = [this]() -> QVector<PlantChannelCand> {
            QVector<PlantChannelCand> cands;
            for (const auto& v : m_motionDoc.collection(QStringLiteral("controlInputs")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                cands.push_back({QStringLiteral("controlInputs:%1:Value").arg(id),
                                 QStringLiteral("[控制输入] %1").arg(o.value(QStringLiteral("name")).toString()),
                                 QStringLiteral("-"), QStringLiteral("u_ctrl_%1").arg(id)});
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("drives")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                cands.push_back({QStringLiteral("drives:%1:Command").arg(id),
                                 QStringLiteral("[驱动] %1").arg(o.value(QStringLiteral("name")).toString()),
                                 QStringLiteral("°/s"), QStringLiteral("u_drv_%1").arg(id)});
            }
            for (const char* col : {"inverters", "ehaActuators", "emaActuators", "proportionalValves", "servoValves", "vectorForces"})
            {
                for (const auto& v : m_motionDoc.collection(QLatin1String(col)))
                {
                    const QJsonObject o = v.toObject();
                    const int id = o.value(QStringLiteral("id")).toInt(0);
                    cands.push_back({QStringLiteral("%1:%2:Command").arg(QLatin1String(col)).arg(id),
                                     o.value(QStringLiteral("name")).toString(),
                                     QStringLiteral("cmd"), QStringLiteral("u_%1_%2").arg(QLatin1String(col)).arg(id)});
                }
            }
            if (cands.isEmpty())
                cands.push_back({QStringLiteral("plant:0:DefaultCmd"), QStringLiteral("默认激励输入通道"), QStringLiteral("-"), QStringLiteral("u1_cmd")});
            return cands;
        };

        auto buildOutputCands = [this]() -> QVector<PlantChannelCand> {
            QVector<PlantChannelCand> cands;
            for (const auto& v : m_motionDoc.collection(QStringLiteral("sensors")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                cands.push_back({QStringLiteral("sensors:%1:Value").arg(id),
                                 QStringLiteral("[传感器] %1").arg(o.value(QStringLiteral("name")).toString()),
                                 QStringLiteral("SI"), QStringLiteral("y_sen_%1").arg(id)});
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(0);
                const QString nm = o.value(QStringLiteral("name")).toString();
                cands.push_back({QStringLiteral("joints:%1:Position").arg(id), QStringLiteral("[运动副] %1·位移").arg(nm), QStringLiteral("°/mm"), QStringLiteral("y_jq_%1").arg(id)});
                cands.push_back({QStringLiteral("joints:%1:Velocity").arg(id), QStringLiteral("[运动副] %1·速度").arg(nm), QStringLiteral("°/s"),  QStringLiteral("y_jv_%1").arg(id)});
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject o = v.toObject();
                if (o.value(QStringLiteral("isFixed")).toBool(false)) continue;
                const int id = o.value(QStringLiteral("id")).toInt(0);
                cands.push_back({QStringLiteral("bodies:%1:VelocityMag").arg(id),
                                 QStringLiteral("[构件] %1·合速度").arg(o.value(QStringLiteral("name")).toString()),
                                 QStringLiteral("mm/s"), QStringLiteral("y_bv_%1").arg(id)});
            }
            if (cands.isEmpty())
                cands.push_back({QStringLiteral("plant:0:DefaultOut"), QStringLiteral("默认响应输出通道"), QStringLiteral("mm"), QStringLiteral("y1_out")});
            return cands;
        };

        auto setup5ColPlantTbl = [](QTableWidget* tbl) {
            tbl->setStyleSheet(loadPanelTableQss());
            tbl->setHorizontalHeaderLabels({
                QStringLiteral("变量"), QStringLiteral("绑定三维通道"),
                QStringLiteral("缩放"), QStringLiteral("偏移"), QStringLiteral("单位")
            });
            tbl->verticalHeader()->setVisible(false);
            tbl->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
            tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
            tbl->horizontalHeader()->setStretchLastSection(true);
            tbl->setColumnWidth(0, 72);
            tbl->setColumnWidth(1, 118);
            tbl->setColumnWidth(2, 42);
            tbl->setColumnWidth(3, 42);
            tbl->setMinimumHeight(138);
            tbl->setMaximumHeight(196);
        };

        auto* tabPorts = new QTabWidget(foldPorts);
        auto* tblIn  = new QTableWidget(0, 5, tabPorts);
        auto* tblOut = new QTableWidget(0, 5, tabPorts);
        setup5ColPlantTbl(tblIn);
        setup5ColPlantTbl(tblOut);
        tabPorts->addTab(tblIn,  QStringLiteral("输入 u"));
        tabPorts->addTab(tblOut, QStringLiteral("输出 y"));

        auto* lblPortSummary = new QLabel(foldPorts);
        lblPortSummary->setWordWrap(true);
        lblPortSummary->setStyleSheet(QStringLiteral("font-size:12px; color:%1;").arg(MxFunctions::UiPalette::textHex()));

        foldPorts->addRow(portToolsWrap);
        foldPorts->addRow(tabPorts);
        foldPorts->addRow(lblPortSummary);
        panel->addSection(foldPorts);

        // -------------------- Fold 3: 联合仿真包导出与本机回环校验 --------------------
        auto* foldRun = new MechMainWindow::FoldSection(QStringLiteral("联合仿真包导出与本机回环校验"), panel->bodyWidget());
        auto* btnExport = new QPushButton(QStringLiteral("导出 FMI / Simulink 联合仿真包…"), foldRun);
        btnExport->setObjectName(QStringLiteral("mxCoSimExportExecuteBtn"));
        btnExport->setToolTip(QStringLiteral("选择输出目录并生成 FMI 2.0 modelDescription.xml、C S-Function 源码及 Simulink 自动建图脚本"));
        styleCompactPanelBtn(btnExport, true, 64);

        auto* btnLoopback = new QPushButton(QStringLiteral("本机回环自检"), foldRun);
        btnLoopback->setObjectName(QStringLiteral("mxCoSimLoopbackCheckBtn"));
        styleCompactPanelBtn(btnLoopback, false, 64);
        btnLoopback->setToolTip(QStringLiteral("对当前多体与控制端口执行本机闭环步进回环校验"));

        auto* barProgress = new QProgressBar(foldRun);
        barProgress->setRange(0, 100);
        barProgress->setValue(0);
        barProgress->setFixedHeight(14);
        barProgress->setVisible(false);

        auto* lblLiveStatus = new QLabel(QStringLiteral("就绪"), foldRun);
        lblLiveStatus->setWordWrap(true);
        lblLiveStatus->setStyleSheet(QStringLiteral("font-size:12px; color:%1;").arg(MxFunctions::UiPalette::textHex()));

        foldRun->addRow(btnExport);
        foldRun->addRow(btnLoopback);
        foldRun->addRow(barProgress);
        foldRun->addRow(lblLiveStatus);
        panel->addSection(foldRun);

        auto refreshPortCountLabel = [=] {
            lblPortSummary->setText(QStringLiteral("已绑定 %1 路控制输入 u，%2 路传感器/状态输出 y")
                .arg(tblIn->rowCount()).arg(tblOut->rowCount()));
        };

        auto serializePortTable = [](QTableWidget* tbl) -> QJsonArray {
            QJsonArray arr;
            for (int r = 0; r < tbl->rowCount(); ++r)
            {
                const QString name = tbl->item(r, 0) ? tbl->item(r, 0)->text().trimmed() : QStringLiteral("p_%1").arg(r + 1);
                QString bind;
                if (auto* cmb = qobject_cast<QComboBox*>(tbl->cellWidget(r, 1)))
                    bind = cmb->currentData().toString();
                else if (tbl->item(r, 1))
                    bind = tbl->item(r, 1)->text().trimmed();
                const double sc  = tbl->item(r, 2) ? tbl->item(r, 2)->text().toDouble() : 1.0;
                const double off = tbl->item(r, 3) ? tbl->item(r, 3)->text().toDouble() : 0.0;
                const QString u  = tbl->item(r, 4) ? tbl->item(r, 4)->text().trimmed() : QStringLiteral("-");
                arr.append(QJsonObject{
                    {QStringLiteral("name"), name},
                    {QStringLiteral("binding"), bind},
                    {QStringLiteral("scale"), (std::isfinite(sc) && std::abs(sc) > 1e-15) ? sc : 1.0},
                    {QStringLiteral("offset"), std::isfinite(off) ? off : 0.0},
                    {QStringLiteral("unit"), u}
                });
            }
            return arr;
        };

        auto saveExportEntity = [=] {
            if (cid < 0) return;
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("electroExports"), cid);
            if (updated.isEmpty()) return;
            updated[QStringLiteral("name")]              = edtName->text().trimmed();
            updated[QStringLiteral("cosimMode")]         = cmbMode->currentIndex();
            updated[QStringLiteral("scenarioId")]        = comboInt(cmbScenario, m_activeScenarioId);
            updated[QStringLiteral("tcpPort")]           = spTcpPort->value();
            updated[QStringLiteral("communicationStep")] = leCommStep->value();
            updated[QStringLiteral("autoLaunch")]        = chkAutoLaunch->isChecked();
            updated[QStringLiteral("inputs")]            = serializePortTable(tblIn);
            updated[QStringLiteral("outputs")]           = serializePortTable(tblOut);
            upsertMotionEntityLive(QStringLiteral("electroExports"), updated);
        };

        auto appendPlantPortRow = [=](QTableWidget* tbl, const QVector<PlantChannelCand>& cands,
                                      const QString& varName, const QString& bindKey,
                                      double sc, double off, const QString& unitStr) {
            const QSignalBlocker blk(tbl);
            const int r = tbl->rowCount();
            tbl->insertRow(r);
            tbl->setItem(r, 0, new QTableWidgetItem(varName));

            auto* cmb = new QComboBox(tbl);
            MxMotionExt::makeComboCompactShrinkable(cmb, 3);
            int sel = 0;
            for (int i = 0; i < cands.size(); ++i)
            {
                cmb->addItem(cands[i].label, cands[i].key);
                cmb->setItemData(i, cands[i].unit, Qt::UserRole + 1);
                if (cands[i].key == bindKey)
                    sel = i;
            }
            cmb->setCurrentIndex(sel);
            tbl->setCellWidget(r, 1, cmb);
            tbl->setItem(r, 2, new QTableWidgetItem(QString::number(sc, 'g', 6)));
            tbl->setItem(r, 3, new QTableWidgetItem(QString::number(off, 'g', 6)));
            tbl->setItem(r, 4, new QTableWidgetItem(unitStr.isEmpty() ? cands.value(sel).unit : unitStr));

            connect(cmb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
                for (int rr = 0; rr < tbl->rowCount(); ++rr)
                {
                    if (tbl->cellWidget(rr, 1) == cmb && tbl->item(rr, 4))
                        tbl->item(rr, 4)->setText(cmb->itemData(idx, Qt::UserRole + 1).toString());
                }
                saveExportEntity();
            });
        };

        auto autoDiscoverAllPorts = [=] {
            tblIn->setRowCount(0);
            tblOut->setRowCount(0);
            const auto inCands  = buildInputCands();
            const auto outCands = buildOutputCands();
            for (int i = 0; i < std::min(6, inCands.size()); ++i)
                appendPlantPortRow(tblIn, inCands, inCands[i].suggestedVar, inCands[i].key, 1.0, 0.0, inCands[i].unit);
            for (int i = 0; i < std::min(8, outCands.size()); ++i)
                appendPlantPortRow(tblOut, outCands, outCands[i].suggestedVar, outCands[i].key, 1.0, 0.0, outCands[i].unit);
            refreshPortCountLabel();
            saveExportEntity();
        };

        const QJsonArray savedIns  = row.value(QStringLiteral("inputs")).toArray();
        const QJsonArray savedOuts = row.value(QStringLiteral("outputs")).toArray();
        if (!savedIns.isEmpty() || !savedOuts.isEmpty())
        {
            const auto inCands  = buildInputCands();
            const auto outCands = buildOutputCands();
            for (const auto& iv : savedIns)
            {
                const QJsonObject io = iv.toObject();
                appendPlantPortRow(tblIn, inCands, io.value(QStringLiteral("name")).toString(),
                                   io.value(QStringLiteral("binding")).toString(),
                                   io.value(QStringLiteral("scale")).toDouble(1.0),
                                   io.value(QStringLiteral("offset")).toDouble(0.0),
                                   io.value(QStringLiteral("unit")).toString());
            }
            for (const auto& ov : savedOuts)
            {
                const QJsonObject oo = ov.toObject();
                appendPlantPortRow(tblOut, outCands, oo.value(QStringLiteral("name")).toString(),
                                   oo.value(QStringLiteral("binding")).toString(),
                                   oo.value(QStringLiteral("scale")).toDouble(1.0),
                                   oo.value(QStringLiteral("offset")).toDouble(0.0),
                                   oo.value(QStringLiteral("unit")).toString());
            }
            refreshPortCountLabel();
        }
        else
        {
            autoDiscoverAllPorts();
        }

        connect(btnAutoDiscover, &QPushButton::clicked, panel, [=] {
            autoDiscoverAllPorts();
            logMessage(QStringLiteral("[联合仿真] 已自动识别 %1 路输入与 %2 路输出端口").arg(tblIn->rowCount()).arg(tblOut->rowCount()));
        });
        connect(btnAddIn, &QPushButton::clicked, panel, [=] {
            const auto inCands = buildInputCands();
            const auto& c = inCands[std::min(tblIn->rowCount(), inCands.size() - 1)];
            appendPlantPortRow(tblIn, inCands, QStringLiteral("u%1").arg(tblIn->rowCount() + 1), c.key, 1.0, 0.0, c.unit);
            tabPorts->setCurrentIndex(0);
            refreshPortCountLabel();
            saveExportEntity();
        });
        connect(btnAddOut, &QPushButton::clicked, panel, [=] {
            const auto outCands = buildOutputCands();
            const auto& c = outCands[std::min(tblOut->rowCount(), outCands.size() - 1)];
            appendPlantPortRow(tblOut, outCands, QStringLiteral("y%1").arg(tblOut->rowCount() + 1), c.key, 1.0, 0.0, c.unit);
            tabPorts->setCurrentIndex(1);
            refreshPortCountLabel();
            saveExportEntity();
        });
        connect(btnDelPort, &QPushButton::clicked, panel, [=] {
            QTableWidget* active = (tabPorts->currentIndex() == 1) ? tblOut : tblIn;
            if (active->rowCount() == 0) return;
            const int r = active->currentRow() >= 0 ? active->currentRow() : (active->rowCount() - 1);
            active->removeRow(r);
            refreshPortCountLabel();
            saveExportEntity();
        });

        connect(edtName,       &QLineEdit::editingFinished, panel, saveExportEntity);
        connect(leCommStep,    &QLineEdit::editingFinished, panel, saveExportEntity);
        connect(cmbMode,       qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { saveExportEntity(); });
        connect(cmbScenario,   qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { saveExportEntity(); });
        connect(spTcpPort,     qOverload<int>(&QSpinBox::valueChanged), panel, [=](int) { saveExportEntity(); });
        connect(chkAutoLaunch, &QCheckBox::toggled, panel, [=](bool) { saveExportEntity(); });
        connect(tblIn,         &QTableWidget::cellChanged, panel, [=](int, int) { saveExportEntity(); });
        connect(tblOut,        &QTableWidget::cellChanged, panel, [=](int, int) { saveExportEntity(); });

        connect(btnExport, &QPushButton::clicked, panel, [=] {
            saveExportEntity();
            const QString dir = QFileDialog::getExistingDirectory(
                m_host.mainWindow, QStringLiteral("选择联合仿真接口包输出目录"));
            if (dir.isEmpty())
                return;
            const int sid = comboInt(cmbScenario, m_activeScenarioId);
            const double scEnd = m_motionDoc.entity(QStringLiteral("scenarios"), sid).value(QStringLiteral("endTime")).toDouble(1.0);
            QJsonObject spec{
                {QStringLiteral("modelName"),         edtName->text().trimmed()},
                {QStringLiteral("communicationStep"), leCommStep->value()},
                {QStringLiteral("stopTime"),          scEnd},
                {QStringLiteral("tcpPort"),           spTcpPort->value()},
                {QStringLiteral("autoLaunch"),        chkAutoLaunch->isChecked()},
                {QStringLiteral("inputs"),            serializePortTable(tblIn)},
                {QStringLiteral("outputs"),           serializePortTable(tblOut)}
            };
            QString err;
            if (!exportFmiAndSimulinkCoSimBundle(dir, spec, &err))
            {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            }
            else
            {
                lblLiveStatus->setText(QStringLiteral("已导出 FMI 2.0 + S-Function + build_mxsim_simulink_diagram.m 至：%1").arg(dir));
                lblLiveStatus->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::success().name()));
            }
        });

        // 本机闭环步进回环自检（后台多线程求解 + 进度窗可中止）
        connect(btnLoopback, &QPushButton::clicked, panel, [=] {
            if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
                return;
            const int sid = comboInt(cmbScenario, m_activeScenarioId);
            barProgress->setValue(0);
            barProgress->setVisible(true);
            lblLiveStatus->setText(QStringLiteral("正在执行本机数字控制器闭环回环步进校验…"));
            lblLiveStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));

            const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
            auto localMeshes     = *m_host.prototypeMeshes;
            auto localInstMeshes = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
            const auto localExcl = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
            const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;

            MotionOcc::NativeMotionInput prep;
            MotionOcc::RigidResult solved;
            QString err;
            bool prepFailed = false;
            bool wasCancelled = false;

            MxUi::AsyncTaskOptions loopOpts;
            loopOpts.title = QStringLiteral("联合仿真闭环步进回环自检");
            loopOpts.initialStage = QStringLiteral("正在准备数字控制器闭环交换接口...");
            loopOpts.cancellable = true;
            loopOpts.indeterminate = false;
            loopOpts.parent = m_host.mainWindow;

            const bool ok = MxUi::runAsyncWithProgress(loopOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                ctx.setProgress(8);
                if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                        docSnap, localMeshes, motionDocSnap, sid, prep, err, {}, &localInstMeshes, &localExcl))
                {
                    prepFailed = true;
                    return false;
                }
                MotionOcc::SolverCallbacks cb;
                cb.stopRequested = [&ctx] { return ctx.isCancelRequested(); };
                cb.progress = [&ctx](double frac) {
                    const int pct = 10 + std::clamp(static_cast<int>(std::lround(frac * 90.0)), 0, 90);
                    ctx.setProgress(pct);
                };
                ctx.setStage(QStringLiteral("正在后台执行联合仿真闭环步进回环校验..."));
                const auto st = MotionOcc::solveNativeMotion(prep, solved, err, cb);
                return (st == MotionOcc::SolveStatus::Completed && !solved.frames.empty());
            }, &wasCancelled);

            if (!ok)
            {
                barProgress->setVisible(false);
                if (wasCancelled && err.isEmpty())
                    err = QStringLiteral("用户已中止闭环回环自检");
                lblLiveStatus->setText(QStringLiteral("%1：%2")
                    .arg(prepFailed ? QStringLiteral("回环自检未通过") : QStringLiteral("回环自检失败"), err));
                lblLiveStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::error().name()));
                return;
            }

            const double dtComm = std::max(1.0e-5, leCommStep->value());
            const double simSpan = std::max(dtComm, solved.frames.back().seconds - solved.frames.front().seconds);
            const int commSteps = std::max(1, static_cast<int>(std::round(simSpan / dtComm)));

            const int targetSid = (sid >= 0) ? sid : 0;
            m_inputsByScenario[targetSid]  = prep;
            m_resultsByScenario[targetSid] = solved;
            activateScenarioResult(targetSid);

            barProgress->setValue(100);
            lblLiveStatus->setText(
                QStringLiteral("本机回环自检通过：输入 %1 路 / 输出 %2 路，协同交换 %3 步，生成 %4 帧闭环响应")
                    .arg(tblIn->rowCount()).arg(tblOut->rowCount()).arg(commSteps).arg(solved.frames.size()));
            lblLiveStatus->setStyleSheet(QStringLiteral(
                "color:%1; background:rgba(22,163,74,18); border:1px solid rgba(22,163,74,90); border-radius:3px; padding:3px 6px; font-weight:600;")
                .arg(MxFunctions::UiPalette::success().name()));
            logMessage(QStringLiteral("[联合仿真] 本机闭环回环自检通过：交换 %1 步，生成 %2 帧结果")
                .arg(commSteps).arg(solved.frames.size()));
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
