#include "MotionCore/MxNativeParameterBinding.h"
#include "NativeMotionTypedPanels.h"
#include "NativePhysicalInput.h"
#include "MxParameterXml.h"
#include "MxParameterMatch.h"
#include "MxParameterValue.h"
#include "MxParameterDeck.h"
#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MotionCore/MxMotionCadLinks.h"
#include "UiShell/MxAsyncTaskRunner.h"

#include "NativeMnfPreview.h"
#include "NativeMotionLoadExport.h"
#include "MotionLoadPage.h"
#include "MotionStructuralPages.h"
#include "NativeMotionSolver.h"
#include "NativeMotionGeometry.h"
#include "NativeCablePartArchive.h"
#include <QSaveFile>
#include <QUuid>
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
#include "MotionParameterPicker.h"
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
#include <memory>
#include <QPointer>
#include <QSet>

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
            // 文件行中输入框带拉伸权重。忽略按钮尺寸提示时，布局会把浏览按钮压到行外。
            btn->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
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
                    .arg(qMax(1,h-2))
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
                    .arg(qMax(1,h-2))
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
            QJsonArray interfaces;
            int modeCount=6;
            double cutoff=0;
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

            const bool tonne=content.startsWith("$ MX_UNITS=N,MM,S,TONNE") || content.startsWith("** MX_UNITS=N,MM,S,TONNE");
            std::map<int,std::vector<int>> patchIds;
            if (tonne) for (const auto& line:lines) {
                if (!line.startsWith("$ MX_") && !line.startsWith("** MX_")) continue;
                const auto fields=line.simplified().split(' ');
                if (fields.size()<4) continue;
                if (fields[1]=="MX_PATCH") {
                    const int group=fields[2].toInt();
                    for (int k=3;k<fields.size();++k) patchIds[group].push_back(fields[k].toInt());
                } else if (fields[1]=="MX_MODES") {
                    out.modeCount=std::clamp(fields[2].toInt(),1,1000);
                    out.cutoff=std::max(0.,fields[3].toDouble());
                }
            }
            std::map<int, QVector3D> nodeById;
            std::vector<std::array<int, 4>> rawTets;

            if (suffix == QLatin1String("bdf") || suffix == QLatin1String("nas"))
            {
                for (int li = 0; li < lines.size(); ++li)
                {
                    const QString ln = lines[li].trimmed();
                    if (ln.startsWith(QLatin1Char('$')))
                        continue;
                    if (ln.startsWith("GRID*",Qt::CaseInsensitive) || ln.startsWith("MAT1*",Qt::CaseInsensitive)) {
                        const auto continuation=lines.value(li+1);
                        if (!continuation.startsWith("*")) {outErr="大字段网格或材料卡片缺少续行。";return false;}
                        ++li;
                        double x,y,z;
                        if (ln.startsWith("GRID*",Qt::CaseInsensitive)) {
                            const int id=ln.mid(8,16).trimmed().toInt();
                            if (id<=0 || ln.mid(24,16).trimmed().toInt()!=0 || !parseFeFloatToken(ln.mid(40,16),x) ||
                                !parseFeFloatToken(ln.mid(56,16),y) || !parseFeFloatToken(continuation.mid(8,16),z)) {
                                outErr="大字段网格坐标无效，或节点未转换至全局坐标系。";return false;
                            }
                            nodeById[id]=QVector3D(float(x),float(y),float(z));
                        } else {
                            if (parseFeFloatToken(ln.mid(24,16),x) && x>0) out.youngModulusMpa=x;
                            if (parseFeFloatToken(ln.mid(56,16),y) && y>-1 && y<.5) out.poissonRatio=y;
                            if (parseFeFloatToken(continuation.mid(8,16),z) && z>0) out.densityKgMm3=z;
                        }
                    }
                    else if (ln.startsWith(QStringLiteral("GRID"), Qt::CaseInsensitive))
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

            if (tonne) out.densityKgMm3*=1000.;
            for (const auto& group:patchIds) {
                QJsonArray nodes;
                for (int id:group.second) {
                    auto it=idTo1Based.find(id);
                    if (it==idTo1Based.end()) {outErr="接口节点号不在网格中。";return false;}
                    nodes.append(int(it->second)-1);
                }
                out.interfaces.append(nodes);
            }
            out.tets1Based.clear();
            for (const auto& rt : rawTets)
            {
                auto i0 = idTo1Based.find(rt[0]);
                auto i1 = idTo1Based.find(rt[1]);
                auto i2 = idTo1Based.find(rt[2]);
                auto i3 = idTo1Based.find(rt[3]);
                if (i0 == idTo1Based.end() || i1 == idTo1Based.end() ||
                    i2 == idTo1Based.end() || i3 == idTo1Based.end()) {
                    outErr="四面体引用未知节点，无法还原完整模型。";return false;
                }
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
            QString valueType = "Real";
            QString valueReference;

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
            QString dataType = "Real";
            QString description;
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
            MotionOcc::ParameterExchange::SourcePolicy policy;
        };

        void readOneDimPorts(const QJsonObject& data,OneDimDeckState& deck)
        {
            for(bool output:{false,true}){
                const auto rows=MotionOcc::ParameterExchange::portRows(data,output).toArray();
                auto& ports=output?deck.outputPorts:deck.inputPorts;
                for (const auto& v:rows){
                    const auto row=v.toObject();
                    const auto name=MotionOcc::ParameterExchange::portName(row);
                    if(name.isEmpty())continue;
                    ports.push_back({name,output?"output":"input",MotionOcc::ParameterExchange::portChannel(row),
                                     row["unit"].toString(),row["dataType"].toString("Real"),row["description"].toString()});
                }
            }
        }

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

        struct PlantChannelCand { QString key,label,unit,suggestedVar; };
        QVector<PlantChannelCand> plantCandidates(const MotionOcc::NativeMotionDocument& doc,bool input)
        {
            QVector<PlantChannelCand> out;
            auto add=[&](const QString& col,const QString& property,const QString& prefix,const QString& title) {
                for(const auto& v:doc.collection(col)) {
                    const auto row=v.toObject();
                    if(!row["enabled"].toBool(true) || (col=="bodies" && row["isFixed"].toBool())) continue;
                    const auto id=QString::number(row["id"].toInt());
                    const auto key=col+":"+id+":"+property;
                    const auto unit=MotionOcc::plantChannelUnit(doc,key);
                    if(unit.isEmpty() || unit=="未确定") continue;
                    const auto name=row["name"].toString(col+id);
                    out.push_back({key,name+" · "+title+" ["+unit+"]",unit,prefix+id});
                }
            };
            if(input) {
                add("controlInputs","Value","u_ctrl_","控制输入");
                add("drives","Command","u_drv_","驱动");
                for(const auto* kind:{"electricMotors","inverters","ehaActuators","emaActuators",
                    "hydraulicCylinders","hydraulicMotors","powerSupplies","vectorForces"})
                    add(kind,"Command","u_"+QString::fromLatin1(kind)+"_","指令");
            } else {
                add("sensors","Value","y_sen_","测量值");
                add("joints","Position","y_jq_","位置");
                add("joints","Velocity","y_jv_","速度");
                add("bodies","VelocityMag","y_bv_","合速度");
            }
            return out;
        }

        using MotionOcc::collectThreeDimParameterTargets;
        using MotionOcc::ThreeDimParamTarget;

        bool parseFmiModelDescriptionXml(const QByteArray& xmlBytes, OneDimDeckState& outDeck, QString& outErr)
        {
            QXmlStreamReader xr(xmlBytes);
            MotionOcc::ParameterExchange::DeclaredTypes types;
            QString element;
            OneDimDeckState parsed;
            bool sawRoot = false;
            OneDimParamEntry curVar;
            OneDimPortEntry curPort;
            QString curCausality, curVariability;
            bool inScalarVar = false;

            while (!xr.atEnd())
            {
                xr.readNext();
                if (types.visit(xr)) continue;
                if (xr.isStartElement())
                {
                    const QString tag = xr.name().toString();
                    const auto attrs = types.resolve(xr.attributes());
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
                    else if (!inScalarVar && (tag == QLatin1String("ScalarVariable") ||
                             tag == QLatin1String("Float64") || tag == QLatin1String("Float32") ||
                             tag == QLatin1String("Int32") || tag == QLatin1String("Boolean") || tag == QLatin1String("String")))
                    {
                        inScalarVar = true;
                        element = tag;
                        curVar = OneDimParamEntry{};
                        curVar.currentValue.clear();curVar.defaultValue.clear();
                        curPort = OneDimPortEntry{};
                        curVar.name = attrs.value(QStringLiteral("name")).toString();
                        curVar.valueType = tag=="ScalarVariable"?"Real":tag;
                        curVar.valueReference = attrs.value("valueReference").toString();
                        curPort.dataType=curVar.valueType;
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
                        curPort.description = curVar.description;
                        curPort.causality = curCausality;
                        curPort.unit = curVar.unit;
                    }
                    else if (inScalarVar && (tag == QLatin1String("Real") || tag == QLatin1String("Integer") ||
                                             tag == QLatin1String("Boolean") || tag == QLatin1String("String")))
                    {
                        curPort.dataType=curVar.valueType=tag;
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
                    if (inScalarVar && element==tag)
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
                        else if (MotionOcc::ParameterExchange::writableScalar(curCausality,curVariability,curVar.defaultValue))
                        {
                            curVar.category = classifyOneDimCategory(curVar.name, curVar.unit, curVar.description);
                            parsed.params.push_back(curVar);
                        }
                    }
                }
            }
            if (xr.hasError()) {
                outErr=QStringLiteral("一维模型 XML 第 %1 行有误。%2").arg(xr.lineNumber()).arg(xr.errorString());
                return false;
            }
            if (!sawRoot || (parsed.params.isEmpty() && parsed.inputPorts.isEmpty() && parsed.outputPorts.isEmpty()))
            {
                outErr = QStringLiteral("XML 中未找到有初值的可写参数或输入输出端口。");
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
                deck.policy.read(root);
                deck.autoSyncToSolver=root["autoSyncToSolver"].toBool(true);
                deck.generationTool=root["generationTool"].toString();
                deck.modelName = root.value(QStringLiteral("modelName")).toString(QFileInfo(filePath).completeBaseName());
                deck.fmiVersion = root.value(QStringLiteral("fmiVersion")).toString(QStringLiteral("JSON"));
                for (const auto& pv : root.value(QStringLiteral("parameters")).toArray())
                {
                    const QJsonObject po = pv.toObject();
                    OneDimParamEntry p;
                    p.name = po.value(QStringLiteral("name")).toString();
                    p.valueType=po.value("valueType").toString("Real");
                    MotionOcc::ParameterExchange::readFields(p,po);
                    p.targetBinding=MotionOcc::ParameterExchange::canonicalKey(po["targetBinding"].toString(po["binding"].toString()));
                    p.category = po.value(QStringLiteral("category")).toString(classifyOneDimCategory(p.name, p.unit, p.description));
                    if (!p.name.isEmpty())
                        deck.params.push_back(p);
                }
                if(!root["parameters"].isArray()){
                    for(auto it=root.begin();it!=root.end();++it) {
                        if(!MotionOcc::ParameterExchange::scalarDeckField(it.key()) ||
                           (!it.value().isDouble() && !it.value().isBool()))continue;
                        OneDimParamEntry p;
                        p.name=it.key();
                        if(it.value().isBool()){
                            p.valueType="Boolean";
                            p.defaultValue=it.value().toBool()?"true":"false";
                        } else p.defaultValue=QString::number(it.value().toDouble(),'g',15);
                        p.currentValue=p.defaultValue;
                        p.category=classifyOneDimCategory(p.name,{},{});
                        deck.params.append(p);
                    }
                }
                readOneDimPorts(root,deck);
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
                    {QStringLiteral("maxValue"), p.maxValue},
                    {QStringLiteral("valueType"), p.valueType},
                    {QStringLiteral("valueReference"), p.valueReference}
                });
            }
            for (const auto& ip : deck.inputPorts)
            {
                inArr.append(QJsonObject{
                    {QStringLiteral("name"), ip.name},
                    {QStringLiteral("causality"), ip.causality},
                    {QStringLiteral("binding"), ip.binding},
                    {QStringLiteral("motionBinding"), ip.binding},
                    {QStringLiteral("unit"), ip.unit},
                    {"dataType", ip.dataType},
                    {"description", ip.description}
                });
            }
            for (const auto& op : deck.outputPorts)
            {
                outArr.append(QJsonObject{
                    {QStringLiteral("name"), op.name},
                    {QStringLiteral("causality"), op.causality},
                    {QStringLiteral("binding"), op.binding},
                    {QStringLiteral("motionBinding"), op.binding},
                    {QStringLiteral("unit"), op.unit},
                    {"dataType", op.dataType},
                    {"description", op.description}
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
                p.valueType=po.value("valueType").toString("Real");
                MotionOcc::ParameterExchange::readFields(p,po);
                p.category=po.value("category").toString(classifyOneDimCategory(p.name,p.unit,p.description));
                p.targetBinding=MotionOcc::ParameterExchange::canonicalKey(po["targetBinding"].toString(po["binding"].toString()));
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
                        p.currentValue=MotionOcc::ParameterExchange::scalarText(v,p.currentValue);
                    }
                }
            }
            readOneDimPorts(obj,deck);
            return deck;
        }
    } // namespace

    bool ParameterDeck::readFile(const QString& path,QJsonObject& data,QString& error)
    {
        OneDimDeckState parsed;
        error.clear();
        if (!parseOneDimModelDeckFile(path,parsed,error)) return false;
        if (parsed.params.isEmpty() && parsed.inputPorts.isEmpty() && parsed.outputPorts.isEmpty()) {
            error=QStringLiteral("文件中没有可用的参数或端口。");
            return false;
        }
        data=serializeOneDimDeck(parsed);
        return true;
    }

    bool ParameterDeck::writeFile(const QString& path,const QJsonObject& data,QString& error)
    {
        error.clear();
        const auto ext=QFileInfo(path).suffix().toLower();
        if (ext!="xml" && ext!="json") {
            error=QStringLiteral("请选择 JSON 参数卡或 XML 参数说明。");
            return false;
        }
        const auto bytes=ext=="xml"?MotionOcc::ParameterExchange::modelDescription(data,error):
            QJsonDocument(data).toJson(QJsonDocument::Indented);
        if (bytes.isEmpty()) return false;
        QSaveFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes)!=bytes.size() || !output.commit()) {
            error=QStringLiteral("写出一维参数失败。%1").arg(output.errorString());
            return false;
        }
        return true;
    }


    // =========================================================================
    // 1. 仿真结果归档 (.mxmres) 导出与导入（完整保存帧、传感器通道与柔性体云图数据）
    // =========================================================================
    bool MxMotionWorkbench::exportMotionResultArchive(const QString& filePath, int scenarioId, QString* outError)
    {
        const int sid = (scenarioId >= 0) ? scenarioId : m_activeScenarioId;
        const MotionOcc::RigidResult* resPtr = solvedResultForScenario(sid);
        if (!resPtr || resPtr->frames.empty())
        {
            if (outError) *outError = QStringLiteral("当前尚无已求解的运动仿真结果可导出。");
            return false;
        }

        const MotionOcc::RigidResult resSnap = *resPtr;
        const auto found=m_inputsByScenario.find(sid);
        if(found==m_inputsByScenario.end()) {
            if(outError) *outError="未找到本次运行对应的模型快照，不能使用当前模型代替。";
            return false;
        }
        const auto input=found->second;
        auto root=input.document.root;
        root["measurementView"]=m_motionDoc.root.value("measurementView");
        const QByteArray docJsonBytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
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

            const auto surfaces=input.geometry?input.geometry->cableParts:nullptr;
            out << qint32(surfaces?3:2);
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

            out << qint32(resSnap.termination) << resSnap.runId << resSnap.attemptedTime << resSnap.diagnostics
                << QJsonDocument(resSnap.events).toJson(QJsonDocument::Compact);
            out << input.document.bodyPartBindings << qint32(input.bodies.size());
            for(const auto& b:input.bodies) {
                out << qint32(b.body.id) << b.body.name << b.body.fixed << b.properties.massKg;
                for(double x:b.properties.centerMm) out<<x;
                for(double x:b.properties.inertiaKgM2) out<<x;
            }
            out << qint32(input.geometry?input.geometry->flexBodies.size():0);
            if(input.geometry) for(const auto& fg:input.geometry->flexBodies)
                out << qint32(fg.id) << qint32(fg.bodyId) << fg.youngModulus << fg.poissonRatio;
            for(const auto& fb:resSnap.flexBodies) {
                const auto& basis=fb.modalBasis;
                out << QVector<double>(fb.contourMassFractions.begin(),fb.contourMassFractions.end())
                    << qint32(basis.requestedCount) << basis.cutoffHz << basis.diagnostics
                    << QVector<int>(basis.sourceModeIds.begin(),basis.sourceModeIds.end())
                    << QVector<int>(basis.interfaceBodyIds.begin(),basis.interfaceBodyIds.end());
                out<<qint32(basis.attachmentGroups.size());
                for(const auto& group:basis.attachmentGroups) out<<QVector<int>(group.begin(),group.end());
            }
            if (surfaces) MotionOcc::CablePartArchive::write(out,*surfaces);
            if(out.status()!=QDataStream::Ok) {writeErr="归档序列化失败，原文件未改动。";return false;}
            QSaveFile f(filePath);
            const auto compressed=qCompress(raw,5);
            if(compressed.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write("MXMR",4)!=4 ||
               f.write(compressed)!=compressed.size() || !f.commit()) {
                writeErr=QStringLiteral("结果归档未能完整保存，原文件未改动。%1").arg(f.errorString());
                return false;
            }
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
        MotionOcc::NativeMotionInput snapshot;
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
            if (ver < 1 || ver > 3)
            {
                readErr = QStringLiteral("不支持的结果归档版本号。");
                return false;
            }

            auto invalid=[&](){readErr="归档内容缺失，或结果与时间轴不匹配。";return false;};
            auto countOk=[&](int count,int bytes=4) {
                return count>=0 && in.status()==QDataStream::Ok && qint64(count)*bytes<=in.device()->bytesAvailable();
            };
            const auto model=QJsonDocument::fromJson(docJson);
            if(!model.isObject()) return invalid();
            snapshot.document.root=model.object();
            const auto scenario=snapshot.document.entity("scenarios",sid);
            snapshot.scenario.id=sid;
            snapshot.scenario.name=scenario.value("name").toString();
            snapshot.scenario.duration=scenario.value("endTime").toDouble();
            snapshot.scenario.step=scenario.value("stepSize").toDouble();
            qint32 nFrames = 0;
            in >> nFrames;
            if(nFrames==0 || !countOk(nFrames,16)) return invalid();
            loaded.frames.resize(nFrames);
            for (qint32 fi = 0; fi < nFrames; ++fi)
            {
                auto& fr = loaded.frames[static_cast<std::size_t>(fi)];
                in >> fr.seconds;
                if(!std::isfinite(fr.seconds) || (fi && fr.seconds<=loaded.frames[fi-1].seconds)) return invalid();
                qint32 nb = 0;
                in >> nb;
                if(!countOk(nb,108)) return invalid();
                fr.bodies.resize(nb);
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
                if(!countOk(nj,20)) return invalid();
                fr.joints.resize(nj);
                for (qint32 ji = 0; ji < nj; ++ji)
                {
                    qint32 jid = 0;
                    in >> jid >> fr.joints[static_cast<std::size_t>(ji)].position >> fr.joints[static_cast<std::size_t>(ji)].speed;
                    fr.joints[static_cast<std::size_t>(ji)].jointId = jid;
                }
            }

            qint32 nCh = 0;
            in >> nCh;
            if(!countOk(nCh,20)) return invalid();
            loaded.channels.resize(nCh);
            for (qint32 ci = 0; ci < nCh; ++ci)
            {
                auto& ch = loaded.channels[static_cast<std::size_t>(ci)];
                qint32 srcId = 0, comps = 1;
                QVector<double> vals;
                in >> ch.sourceType >> srcId >> ch.variable >> ch.unit >> comps >> vals;
                if(comps<1 || qint64(comps)*nFrames!=vals.size()) return invalid();
                ch.sourceId = srcId;
                ch.components = comps;
                ch.values.assign(vals.cbegin(), vals.cend());
            }

            qint32 nFlex = 0;
            in >> nFlex;
            if(!countOk(nFlex,24)) return invalid();
            loaded.flexBodies.resize(nFlex);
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
                if(!countOk(nPos,4)) return invalid();
                fb.nodePositions.resize(nPos);
                for (qint32 i = 0; i < nPos; ++i) { QVector<double> v; in >> v; fb.nodePositions[i].assign(v.cbegin(), v.cend()); }
                in >> nIp;
                if(!countOk(nIp,4)) return invalid();
                fb.interfacePoses.resize(nIp);
                for (qint32 i = 0; i < nIp; ++i) { QVector<double> v; in >> v; fb.interfacePoses[i].assign(v.cbegin(), v.cend()); }
                in >> nMc;
                if(!countOk(nMc,4)) return invalid();
                fb.modalCoordinates.resize(nMc);
                for (qint32 i = 0; i < nMc; ++i) { QVector<double> v; in >> v; fb.modalCoordinates[i].assign(v.cbegin(), v.cend()); }

                in >> fb.modalBasis.kind >> resCnt >> freqs >> shapes;
                fb.modalBasis.residualModeCount = resCnt;
                fb.modalBasis.frequenciesHz.assign(freqs.cbegin(), freqs.cend());
                fb.modalBasis.shapes.assign(shapes.cbegin(), shapes.cend());
            }
            if(ver>=2) {
                qint32 reason=-1,bodyCount=0,materialCount=0;
                QByteArray eventBytes;
                in >> reason >> loaded.runId >> loaded.attemptedTime >> loaded.diagnostics >> eventBytes;
                if(reason<0 || reason>int(MotionOcc::ResultTermination::ConstraintConflict)) return invalid();
                loaded.termination=MotionOcc::ResultTermination(reason);
                const auto events=QJsonDocument::fromJson(eventBytes);
                if(!events.isArray()) return invalid();
                loaded.events=events.array();
                in >> snapshot.document.bodyPartBindings >> bodyCount;
                if(!countOk(bodyCount,80)) return invalid();
                for(int i=0;i<bodyCount;++i) {
                    MotionOcc::PreparedBody b;
                    qint32 id=0;
                    in >> id >> b.body.name >> b.body.fixed >> b.properties.massKg;
                    b.body.id=id;
                    b.body.massKg=b.properties.massKg;
                    for(double& x:b.properties.centerMm) in>>x;
                    for(double& x:b.properties.inertiaKgM2) in>>x;
                    snapshot.bodies.push_back(b);
                }
                in>>materialCount;
                if(!countOk(materialCount,24)) return invalid();
                auto geometry=std::make_shared<MotionOcc::NativeMotionGeometry>();
                for(int i=0;i<materialCount;++i) {
                    MotionOcc::NativeFlexGeometry fg;
                    qint32 id=0,bodyId=0;in>>id>>bodyId>>fg.youngModulus>>fg.poissonRatio;
                    fg.id=id; fg.bodyId=bodyId;
                    geometry->flexBodies.push_back(std::move(fg));
                }
                snapshot.geometry=geometry;
                for(auto& fb:loaded.flexBodies) {
                    auto& basis=fb.modalBasis;
                    QVector<double> masses;QVector<int> modes,interfaces;
                    qint32 requested=0,count=0;
                    in>>masses>>requested>>basis.cutoffHz>>basis.diagnostics>>modes>>interfaces>>count;
                    if(!countOk(count)) return invalid();
                    fb.contourMassFractions.assign(masses.begin(),masses.end());
                    basis.requestedCount=requested;
                    basis.sourceModeIds.assign(modes.begin(),modes.end());
                    basis.interfaceBodyIds.assign(interfaces.begin(),interfaces.end());
                    for(int i=0;i<count;++i) {
                        QVector<int> group;in>>group;
                        basis.attachmentGroups.emplace_back(group.begin(),group.end());
                    }
                }
            } else {
                loaded.termination=MotionOcc::ResultTermination::Unspecified;
                loaded.diagnostics.append("旧版结果没有终止原因，无法据此判断工况是否完整。");
                for(const auto& bs:loaded.frames.front().bodies) {
                    MotionOcc::PreparedBody b;
                    b.body.id=bs.bodyId;b.properties.centerMm=bs.positionMm;
                    snapshot.bodies.push_back(b);
                }
            }
            if (ver==3) {
                auto parts=MotionOcc::CablePartArchive::read(in);
                if (!parts || !snapshot.geometry || !MotionOcc::CablePartArchive::bound(*parts,snapshot.document)) return invalid();
                auto imported=std::make_shared<MotionOcc::NativeMotionGeometry>(*snapshot.geometry);
                imported->cableParts=std::move(parts);
                snapshot.geometry=std::move(imported);
            }
            if(in.status()!=QDataStream::Ok || !in.atEnd()) return invalid();
            if(loaded.runId.isEmpty()) loaded.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);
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

        loaded.scenarioId=sid;
        snapshot.scenario.id=sid;
        const bool geometryChanged=snapshot.document.root.contains("_resultGeometrySource") && m_host.assemblyDoc &&
            snapshot.document.root.value("_resultGeometrySource").toString()!=
                MxMotionCore::motionAssemblySignature(*m_host.assemblyDoc,m_motionDoc,sid);
        if(geometryChanged || snapshot.document.bodyPartBindings!=m_motionDoc.bodyPartBindings ||
           snapshot.document.collection("bodies")!=m_motionDoc.collection("bodies")) {
            snapshot.document.bodyPartBindings.clear();
            loaded.diagnostics.prepend("当前装配与归档不一致，仅加载归档中的数值与曲线，未重新绑定零件。");
            logMessage(loaded.diagnostics.first());
        }
        retainPreviousRun(sid,loaded.runId);
        recordResultSource(sid,snapshot.document);
        m_inputsByScenario[sid]=std::move(snapshot);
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
            bRow["isCustomMassProps"]=true;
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
        flexRow[QStringLiteral("modeCount")]         = parsed.modeCount;
        flexRow["frequencyCutoffHz"]=parsed.cutoff;
        flexRow["freqCutoff"]=parsed.cutoff;
        if (!parsed.interfaces.isEmpty()) flexRow["attachGroups"]=parsed.interfaces;
        flexRow[QStringLiteral("dampingType")]       = 1;
        flexRow[QStringLiteral("modalDampingRatio")] = 0.03;
        flexRow[QStringLiteral("material")] = QJsonObject{
            {QStringLiteral("youngModulus"), parsed.youngModulusMpa},
            {QStringLiteral("poissonRatio"), parsed.poissonRatio},
            {QStringLiteral("density"),      parsed.densityKgMm3}
        };
        // 原始有限元网格也是工程数据。保留世界坐标及局部索引，重开无需再次读取外部文件。
        QJsonArray nodePositions,tetrahedra,nodeIds;
        for (const auto& p:parsed.nodesMm) {
            nodePositions.append(makeVec3Json(p));
            nodeIds.append(parsed.extNodeIds.at(std::size_t(nodeIds.size())));
        }
        for (const auto& t:parsed.tets1Based)
            tetrahedra.append(QJsonArray{int(t[0])-1,int(t[1])-1,int(t[2])-1,int(t[3])-1});
        flexRow["mesh"]=QJsonObject{{"nodes",nodePositions},{"nodeIds",nodeIds},{"tetrahedra",tetrahedra}};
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

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("载荷导出"), false);
        panel->setObjectName(QStringLiteral("mMotionLoadExportPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);
        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            highlightBodyPartsInViewport({}, true);
        });

        auto* foldMode = new MechMainWindow::FoldSection(QStringLiteral("输出类型"), panel->bodyWidget());
        auto* cmbMode = new QComboBox(foldMode);
        cmbMode->setObjectName(QStringLiteral("mxLoadPanelModeCombo"));
        MxMotionExt::makeComboCompactShrinkable(cmbMode, 4);
        cmbMode->addItem(QStringLiteral("连接点载荷"));
        cmbMode->addItem(QStringLiteral("构件静力工况"));
        cmbMode->addItem(QStringLiteral("全部求解通道"));
        cmbMode->addItem(QStringLiteral("网格导入"));
        cmbMode->addItem(QStringLiteral("结构载荷映射"));
        foldMode->addRow(QStringLiteral("内容:"), cmbMode);
        panel->addSection(foldMode);

        auto* stack=new QWidget(panel->bodyWidget());
        auto* pages=new QVBoxLayout(stack);
        pages->setContentsMargins(0,0,0,0);
        pages->setSpacing(4);

        // =====================================================================
        // Page 0: 连接点与多源载荷提取导出
        // =====================================================================
        MxLoadUi::Controls controls;
        controls.header=foldMode;
        controls.query=[this](int sid)->MxLoadUi::Snapshot {
            if (const auto* result=solvedResultForScenario(sid))
                return {&m_inputsByScenario.at(sid),result};
            return {};
        };
        controls.frame=currentAnimationFrameIndex();
        controls.tableStyle=loadPanelTableQss();
        controls.style=[](QPushButton* button,bool primary) {styleCompactPanelBtn(button,primary,34);};
        controls.log=[this](const QString& text) {logMessage(text);};
        auto* scale=makeCalcEdit(1.,QString(),false,stack);
        controls.scale=scale;
        controls.scaleValue=[scale](double& value) {
            if (!scale->isValid()) return false;
            value=scale->value();
            return true;
        };
        auto* point=new MxUi::MxPointPickerWidget(QStringLiteral("目标点"),QStringLiteral("模型拾取"),stack);
        controls.point=point;
        controls.position=[point]{return point->coordinate();};
        const auto showTarget=[this,point](bool on) {
            if (on) {
                MxRender::TransientPointMarker3D mark;
                mark.worldPos=point->coordinate();
                mark.color=QColor(242,126,24);
                setPanelTransientMarkers({mark});
            } else clearPanelTransientHighlights();
        };
        controls.showMarker=showTarget;
        std::vector<std::pair<int,QString>> loadCases;
        for (const auto& value:m_motionDoc.collection("scenarios")) {
            const auto def=value.toObject();
            loadCases.emplace_back(def["id"].toInt(-1),def["name"].toString());
        }
        for (const auto& entry:m_inputsByScenario)
            if (solvedResultForScenario(entry.first)) loadCases.emplace_back(entry.first,entry.second.scenario.name);
        auto preferred=MotionOcc::NativeLoadFormat::Csv;
        if (preselectedFormat==0) preferred=MotionOcc::NativeLoadFormat::MxSimMx;
        if (preselectedFormat==1) preferred=MotionOcc::NativeLoadFormat::AbaqusInp;
        if (preselectedFormat==2) preferred=MotionOcc::NativeLoadFormat::AnsysCdb;
        if (preselectedFormat==3) preferred=MotionOcc::NativeLoadFormat::NastranBdf;
        auto* pageJoint=new MxLoadUi::LoadPage(stack,std::move(controls),loadCases,m_activeScenarioId,preferred);
        pages->addWidget(pageJoint);
        connect(point,&MxUi::MxPointPickerWidget::coordinateChanged,pageJoint,[=] {
            if (point->isVisible()) showTarget(true);
            pageJoint->refresh();
        });

        // 以求解时的连接关系选择受力端。视口能匹配当前构件时，可以附上几何面供比对。
        const auto style=[](QPushButton* b,bool primary) {styleCompactPanelBtn(b,primary,34);};
        auto* body=new MxMotionBodyPickerWidget(this,BodyPickerRole::ActionPrimary,QString(),0,false,stack);
        body->setAutoCreateBodyFromUnboundPart(false);
        auto* face=new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly,true,false,false,stack);
        face->setObjectName("mxCaseGeometry");
        face->bindSceneSelection(m_host.selectionState);
        face->setPromptText("拾取当前运动副的几何面");
        face->setToolTip("可选。将构件上的几何面序号保存到工况文件，供分配结构面时比对。");
        struct GeometrySelection {
            int joint=-1;
            int body=-1;
            bool linked=false;
            std::map<int,std::vector<MxGeo::SmartPickHit>> hits;
        };
        auto saved=std::make_shared<GeometrySelection>();
        MxLoadUi::CaseHost host;
        host.style=style;
        host.tolerance=makeCalcEdit(1.e-9,"s",false,stack);
        host.body=body->comboBox();host.bodyPicker=body;
        host.geometry=face;
        host.resetGeometry=[=](const MxLoadUi::Snapshot& snapshot,int bid) {
            body->deactivatePick();
            face->deactivatePick();face->clearHits(false);
            *saved=GeometrySelection();
            saved->body=bid;
            if (snapshot.valid(pageJoint->scenarioId()) && m_host.assemblyDoc && bid>=0) {
                const auto& doc=snapshot.input->document;
                saved->linked=doc.bodyPartBindings==m_motionDoc.bodyPartBindings &&
                    doc.collection("bodies")==m_motionDoc.collection("bodies") &&
                    (!doc.root.contains("_resultGeometrySource") ||
                        doc.root["_resultGeometrySource"].toString()==MxMotionCore::motionAssemblySignature(*m_host.assemblyDoc,m_motionDoc,pageJoint->scenarioId()));
            }
            if (auto* button=body->pickButton()) button->setEnabled(saved->linked);
            if (auto* button=body->modeMenuButton()) button->setEnabled(saved->linked);
            if (cmbMode->currentIndex()==1) {
                if (saved->linked) highlightBodyPartsInViewport({bid},true);
                else highlightBodyPartsInViewport({},true);
            }
        };
        host.selectJoint=[=](int jid) {
            if (saved->joint!=jid) {
                face->deactivatePick();
                saved->joint=jid;
                const auto it=saved->hits.find(jid);
                if (it!=saved->hits.end()) face->setHits(it->second,m_host.assemblyDoc,false);
                else face->clearHits(false);
            }
            return saved->linked && !m_motionDoc.bodyPartBindings.value(saved->body).empty();
        };
        connect(face,&MxUi::MxTopoPickRowWidget::hitsChanged,panel,[=]{
            if (saved->joint>=0) saved->hits[saved->joint]=face->hits();
        });
        host.addGeometry=[=](const MotionOcc::NativeLoadCaseOptions& selected,QJsonObject& extra,QString& error) {
            QJsonObject references,indices;
            for (int id:selected.jointIds) {
                const auto it=saved->hits.find(id);
                if (it==saved->hits.end() || it->second.empty()) continue;
                QJsonArray items,numbers;
                for (const auto& hit:it->second) {
                    if (!saved->linked || !m_host.assemblyDoc || hit.subShapeIndex<1 || !hit.isValid() ||
                        !m_host.assemblyDoc->node(hit.instanceNodeId) ||
                        MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
                            *m_host.assemblyDoc,m_motionDoc,hit).bodyId!=selected.analysisBodyId) {
                        error=QString("请在所选构件上重新拾取 %1 的几何面。")
                            .arg(m_motionDoc.entity("joints",id)["name"].toString());
                        return false;
                    }
                    numbers.append(int(hit.subShapeIndex));
                    items.append(QJsonObject{{"instanceNodeId",double(hit.instanceNodeId)},{"faceIndex",int(hit.subShapeIndex)}});
                }
                references[QString::number(id)]=items;
                indices[QString::number(id)]=numbers;
            }
            if (!references.isEmpty()) {
                extra["geometryReferences"]=references;
                extra["jointFaceBindings"]=indices;
            }
            return true;
        };
        auto* cases=new MxLoadUi::CasePage(stack,pageJoint,host);
        auto* history=MxLoadUi::historyGroup(stack,pageJoint,style);
        auto* mapping=new MxLoadUi::MappingPage(stack,style);
        pages->addWidget(cases);
        pages->addWidget(history);

        auto* secFe = new MechMainWindow::FoldSection(QStringLiteral("四面体网格导入"),stack);
        secFe->setObjectName("mxMeshImportSection");
        auto* fePathWrap = new QWidget(secFe);
        auto* fePathLay  = new QHBoxLayout(fePathWrap);
        fePathLay->setContentsMargins(0, 0, 0, 0);
        fePathLay->setSpacing(4);
        auto* edtFePath = new QLineEdit(fePathWrap);
        edtFePath->setPlaceholderText(QStringLiteral("选择四面体网格"));
        auto* btnBrowseFe = new QPushButton(QStringLiteral("浏览..."), fePathWrap);
        btnBrowseFe->setToolTip(QStringLiteral("选择外部有限元四面体网格文件 mx / inp / cdb / bdf"));
        styleCompactPanelBtn(btnBrowseFe, false, 44);
        btnBrowseFe->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        btnBrowseFe->setFixedWidth(btnBrowseFe->fontMetrics().horizontalAdvance(btnBrowseFe->text())+18);
        fePathLay->addWidget(edtFePath, 1);
        fePathLay->addWidget(btnBrowseFe);

        auto* cmbFeBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary,
            QStringLiteral("新建"), -1, true, secFe);
    const auto updateFeBodyTip=[cmbFeBody] {
        auto* combo=cmbFeBody->comboBox();
        const auto tip=cmbFeBody->currentData().toInt()<0
            ? QStringLiteral("按体网格的质心和惯量新建运动体。")
            : QStringLiteral("绑定到 %1。").arg(combo->currentText());
        combo->setToolTip(tip);
        cmbFeBody->setToolTip(tip);
    };
    connect(cmbFeBody->comboBox(),qOverload<int>(&QComboBox::currentIndexChanged),cmbFeBody,updateFeBodyTip);
    updateFeBodyTip();

        auto* btnDoImportFe = new QPushButton(QStringLiteral("导入体网格并生成自动柔性体"), secFe);
        btnDoImportFe->setObjectName(QStringLiteral("mxImportFeMeshExecuteBtn"));
        btnDoImportFe->setToolTip(QStringLiteral("解析所选有限元体网格并执行模态缩减生成自动柔性体"));
        styleCompactPanelBtn(btnDoImportFe, true, 64);

        btnBrowseFe->setObjectName("mxImportFeBrowse");
        edtFePath->setMinimumWidth(0);
        edtFePath->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        secFe->addRow(fePathWrap);
        secFe->addRow(QStringLiteral("绑定构件:"), cmbFeBody);
        secFe->addRow(btnDoImportFe);
        cmbFeBody->setAutoCreateBodyFromUnboundPart(false);

        pages->addWidget(secFe);
        pages->addWidget(mapping);
        const auto select=[=] {
            const int index=cmbMode->currentIndex();
            foldMode->setRowVisible(pageJoint->scenarioSelector(),index<3);
            if (index!=0) point->deactivatePick();
            if (index!=1) {body->deactivatePick();face->deactivatePick();}
            if (index!=3) cmbFeBody->deactivatePick();
            pageJoint->setVisible(index==0);
            cases->setVisible(index==1);
            history->setVisible(index==2);
            secFe->setVisible(index==3);
            mapping->setVisible(index==4);
            if (index==0) pageJoint->refresh();
            if (index==1) cases->refreshAvailability();
            if (index==1 && saved->linked) highlightBodyPartsInViewport({saved->body},true);
            else highlightBodyPartsInViewport({},true);
            showTarget(index==0 && !point->isHidden());
            foldMode->refreshLayout();
            stack->updateGeometry();
        };
        panel->bodyLayout()->insertWidget(std::max(0,panel->bodyLayout()->count()-1),stack);
        connect(cmbMode,qOverload<int>(&QComboBox::currentIndexChanged),panel,select);
        if (preselectedFormat==4) cmbMode->setCurrentIndex(3);
        else select();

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
        if (pkgObj.isEmpty())pkgObj=row;
        if(!pkgObj.contains("parameterOverrides") && row["parameterOverrides"].isObject())
            pkgObj["parameterOverrides"]=row["parameterOverrides"];
        // 优先使用本次保存的端口。显式清空不回退到旧行。
        pkgObj["inputPorts"]=MotionOcc::ParameterExchange::portRows(row,false);
        pkgObj["outputPorts"]=MotionOcc::ParameterExchange::portRows(row,true);
        pkgObj.remove("portDetails");
        auto deckState = std::make_shared<OneDimDeckState>(
            deserializeOneDimDeck(pkgObj,
                                  row.value(QStringLiteral("name")).toString(QStringLiteral("一维联合模型_1"))));
        auto visibleIndices = std::make_shared<QVector<int>>();

        // -------------------- Fold 1: 基础信息与一维模型源 --------------------
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基础信息与一维模型源"), panel->bodyWidget());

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
        auto* btnExtract3D = new QPushButton(QStringLiteral("读取本机参数"), extractRowWrap);
        btnExtract3D->setObjectName(QStringLiteral("mxElectroExtractNativeBtn"));
        btnExtract3D->setToolTip(QStringLiteral("反向扫描当前三维工程中的电机、油缸、控制阀与控制器参数填入表格"));
        auto* btnAutoMatch = new QPushButton(QStringLiteral("自动绑定"), extractRowWrap);
        btnAutoMatch->setObjectName(QStringLiteral("mxElectroAutoBindBtn"));
        btnAutoMatch->setToolTip(QStringLiteral("按参数符号与物理量语义自动匹配三维机电液实体目标字段"));
        styleCompactPanelBtn(btnExtract3D, false, 78);
        styleCompactPanelBtn(btnAutoMatch, false, 68);
        extractRowLay->addWidget(btnExtract3D, 1);
        extractRowLay->addWidget(btnAutoMatch, 1);

        auto* chkAutoInject = new QCheckBox(QStringLiteral("求解时采用映射值"), foldBasic);
        chkAutoInject->setObjectName(QStringLiteral("mxElectroAutoSyncChk"));
        chkAutoInject->setChecked(row["autoSyncToSolver"].toBool(true) && deckState->autoSyncToSolver);
        chkAutoInject->setToolTip("仅在本次计算副本中采用一维参数。要改变原始零件参数，请使用写回。");

        auto* lblSummary = new QLabel(foldBasic);
        lblSummary->setObjectName(QStringLiteral("mxElectroSummaryLabel"));
        lblSummary->setWordWrap(true);
        lblSummary->setStyleSheet(QStringLiteral(
            "QLabel { background-color:%1; color:%2; border:1px solid %3; padding:4px 6px; }")
            .arg(MxFunctions::UiPalette::headerHex(),
                 MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::borderHex()));

        foldBasic->addRow(QStringLiteral("耦合类型:"), cmbKind);
        foldBasic->addRow(QStringLiteral("建模平台:"), edtPlatform);
        foldBasic->addRow(QStringLiteral("模型文件:"), modelFileWrap);
        foldBasic->addRow(QStringLiteral("头文件:"),   headerWrap);
        foldBasic->addRow(extractRowWrap);
        foldBasic->setObjectName("mxImportSource");
        panel->addSection(foldBasic);

        // -------------------- Fold 2: 一维参数 --------------------
        auto* foldParams = new MechMainWindow::FoldSection(QStringLiteral("一维参数"), panel->bodyWidget());
        foldParams->addRow(chkAutoInject);
        foldParams->addRow(lblSummary);
        auto* edtSearch = new QLineEdit(foldParams);
        edtSearch->setObjectName(QStringLiteral("mxElectroParamSearchEdit"));
        edtSearch->setClearButtonEnabled(true);
        edtSearch->setPlaceholderText(QStringLiteral("搜索参数、单位或目标"));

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
            QStringLiteral("源单位"), QStringLiteral("换算及目标")
        });
        tblParams->verticalHeader()->setVisible(false);
        tblParams->verticalHeader()->setDefaultSectionSize(MxFunctions::UiMetrics::controlHeight());
        tblParams->setSelectionBehavior(QAbstractItemView::SelectRows);
        tblParams->setSelectionMode(QAbstractItemView::ExtendedSelection);
        MotionParameterUi::fitColumns(tblParams);
        tblParams->setMinimumHeight(7*MxFunctions::UiMetrics::controlHeight()+6);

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
        auto* btnWriteBack3D = new QPushButton(QStringLiteral("写回模型"), actRow2Wrap);
        btnWriteBack3D->setObjectName(QStringLiteral("mxElectroWriteBackBtn"));
        btnWriteBack3D->setToolTip(QStringLiteral("将已映射参数批量写回三维机电液模型实体"));
        auto* btnExportDeck  = new QPushButton(QStringLiteral("导出…"), actRow2Wrap);
        btnExportDeck->setObjectName(QStringLiteral("mxElectroExportBtn"));
        btnExportDeck->setToolTip(QStringLiteral("JSON 保存参数及三维绑定。XML 保存参数与端口说明，不含可执行模型。"));
        auto* btnWideInspect = new QPushButton(QStringLiteral("展开…"), actRow2Wrap);
        btnWideInspect->setObjectName(QStringLiteral("mxElectroPopoutBtn"));
        btnWideInspect->setToolTip(QStringLiteral("查看全部参数、三维目标及换算结果，双击当前值可编辑。"));
        styleCompactPanelBtn(btnWriteBack3D, true,  64);
        styleCompactPanelBtn(btnExportDeck,  false, 60);
        styleCompactPanelBtn(btnWideInspect, false, 56);
        actRow2Lay->addWidget(btnWriteBack3D, 1);
        actRow2Lay->addWidget(btnExportDeck, 1);
        actRow2Lay->addWidget(btnWideInspect, 1);

        foldParams->addRow(edtSearch);
        foldParams->addRow(filterWrap);
        foldParams->addRow(tblParams);
        auto* targetPicker=new MotionParameterUi::Picker(foldParams,"mxParameterConversion");
        foldParams->addRow(targetPicker);
        targetPicker->relayout=[foldParams]{foldParams->refreshLayout();};
        connect(tblParams,&QTableWidget::cellClicked,targetPicker,[=](int,int){targetPicker->revealSummary();});
        foldParams->addRow(actRow1Wrap);
        foldParams->addRow(actRow2Wrap);
        panel->addSection(foldParams);

        // -------------------- Fold 3: 联合仿真输入 / 输出端口 --------------------
        auto* foldPorts = new MechMainWindow::FoldSection(QStringLiteral("联合仿真输入 / 输出端口"), panel->bodyWidget());
        auto* tabPorts = new QTabWidget(foldPorts);
        tabPorts->setObjectName(QStringLiteral("mxElectroPortsTab"));

        auto setup4ColPortTbl = [](QTableWidget* tbl) {
            tbl->setStyleSheet(loadPanelTableQss());
            MotionParameterUi::configurePorts(tbl);
        };
        auto* tblInPorts  = new QTableWidget(0, 4, tabPorts);
        auto* tblOutPorts = new QTableWidget(0, 4, tabPorts);
        tblInPorts->setObjectName("mxElectroInputPortTable");
        tblOutPorts->setObjectName("mxElectroOutputPortTable");
        setup4ColPortTbl(tblInPorts);
        setup4ColPortTbl(tblOutPorts);
        tabPorts->addTab(tblInPorts,  QStringLiteral("输入端口 · 0"));
        tabPorts->addTab(tblOutPorts, QStringLiteral("输出端口 · 0"));

        auto* portBtnWrap = new QWidget(foldPorts);
        auto* portBtnLay  = new QHBoxLayout(portBtnWrap);
        portBtnLay->setContentsMargins(0, 0, 0, 0);
        portBtnLay->setSpacing(4);
        auto* btnAddPort = new QPushButton(QStringLiteral("添加端口"), portBtnWrap);
        auto* btnDelPort = new QPushButton(QStringLiteral("删除选中"), portBtnWrap);
        MotionParameterUi::observePortSelection(tabPorts,btnAddPort,btnDelPort);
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
            deckState->modelName = updated.value("name").toString(QStringLiteral("一维联合模型_1"));
            deckState->autoSyncToSolver = chkAutoInject->isChecked();
            updated[QStringLiteral("name")]          = deckState->modelName;
            if(!updated.contains("enabled"))updated["enabled"]=true;
            updated[QStringLiteral("modelKind")]     = cmbKind->currentData().toString();
            updated[QStringLiteral("coSimType")]     = cmbKind->currentData().toString();
            updated[QStringLiteral("platform")]      = edtPlatform->text().trimmed();
            updated[QStringLiteral("filePath")]      = edtPath->text().trimmed();
            updated[QStringLiteral("modelFile")]     = edtPath->text().trimmed();
            updated[QStringLiteral("headerFile")]    = edtHeaderPath->text().trimmed();
            updated["autoSyncToSolver"]=deckState->autoSyncToSolver;
            updated.remove("parameterOverrides");
            const auto saved=serializeOneDimDeck(*deckState);
            auto package=updated["oneDimPackage"].toObject();
            package.remove("parameterOverrides");
            package.remove("portDetails");
            for(auto it=saved.constBegin();it!=saved.constEnd();++it)package[it.key()]=it.value();
            updated["oneDimPackage"]=package;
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
            const auto status=QString("共 %1 项，已绑定 %2 项，已修改 %3 项").arg(deckState->params.size()).arg(boundCnt).arg(modCnt);
            auto snapshot=m_motionDoc;
            auto pack=serializeOneDimDeck(*deckState);pack["autoSyncToSolver"]=true;
            QString why;
            const bool valid=MotionOcc::applyParameterImports(snapshot,QJsonArray{QJsonObject{{"oneDimPackage",pack}}},why);
            lblSummary->setTextFormat(Qt::PlainText);
            lblSummary->setText(status+(valid?QString():QString("\n%1").arg(why)));
            lblSummary->setToolTip(why);
            lblSummary->setStyleSheet("QLabel {color:"+(valid?MxFunctions::UiPalette::textHex():MxFunctions::UiPalette::errorHex())+";}");
            lblSummary->setMinimumHeight(lblSummary->fontMetrics().lineSpacing()*(valid?2:5));
        };

        auto targetMap=[=] {
            QMap<QString,ThreeDimParamTarget> targets;
            for(const auto& target:collectThreeDimParameterTargets(m_motionDoc)) targets.insert(target.bindingKey,target);
            return targets;
        };

        auto currentMapping=[=] {
            const int index=tblParams->currentRow();
            if(index<0 || index>=visibleIndices->size()) { targetPicker->reset();return; }
            const auto pos=(*visibleIndices)[index];
            if(pos<0 || pos>=deckState->params.size()){targetPicker->reset();return;}
            const auto& p=deckState->params[pos];
            auto occupied=MotionOcc::ParameterExchange::activeSources(m_motionDoc,eid);
            for(int i=0;i<deckState->params.size();++i)if(i!=pos) {
                const auto& other=deckState->params[i];
                if(!other.targetBinding.isEmpty())occupied.insert(other.targetBinding,other.name);
            }
            targetPicker->select(p.name,p.currentValue,p.unit,p.targetBinding,targetMap(),occupied);
        };
        connect(tblParams,&QTableWidget::currentCellChanged,panel,[=]{currentMapping();});
        auto rebuildParamTable = [=] {
            const QSignalBlocker blk(tblParams);
            visibleIndices->clear();
            const QString kw = edtSearch->text().trimmed().toLower();
            const QString cat = (cmbCategory->currentIndex() > 0) ? cmbCategory->currentText() : QString();
            const bool modOnly = chkModifiedOnly->isChecked();

            const auto targets=targetMap();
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
                itUnit->setToolTip("修改源单位声明时保留输入数字。需要换算时，在当前值中输入带单位的数值。");
                auto* itBind = new QTableWidgetItem("未绑定");
                itBind->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                itBind->setToolTip(tip);
                if(!p.targetBinding.isEmpty()) {
                    const auto target=targets.value(p.targetBinding);
                    const auto preview=MotionOcc::previewBoundParameter(target,p.currentValue,p.unit);
                    itBind->setText(preview.valid?preview.summary+"  "+target.displayLabel:preview.error);
                    for(auto* item:{itBind,itCur,itUnit}) {
                        if(!preview.valid) item->setForeground(QColor(MxFunctions::UiPalette::errorHex()));
                        item->setToolTip(itBind->text()+"\n"+tip);
                    }
                }

                tblParams->setItem(r, 0, itNm);
                tblParams->setItem(r, 1, itCur);
                tblParams->setItem(r, 2, itDef);
                tblParams->setItem(r, 3, itUnit);
                tblParams->setItem(r, 4, itBind);
            }
            if(tblParams->currentRow()<0 && tblParams->rowCount()) tblParams->setCurrentCell(0,0);
            currentMapping();
        };

        auto rebuildPortTables = [=] {
            auto fillTbl = [](QTableWidget* tbl, const QVector<OneDimPortEntry>& ports) {
                const QSignalBlocker blk(tbl);
                tbl->setRowCount(ports.size());
                for (int r = 0; r < ports.size(); ++r)
                {
                    const auto& p=ports[r];
                    MotionParameterUi::fillPort(tbl,r,p.name,p.unit,p.binding,p.description,p.dataType);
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
                    QStringLiteral("input"), o.value(QStringLiteral("name")).toString(), MotionOcc::plantChannelUnit(m_motionDoc,QString("controlInputs:%1:Value").arg(o["id"].toInt()))
                });
            }
            for (const auto& v : m_motionDoc.collection(QStringLiteral("drives")))
            {
                const QJsonObject o = v.toObject();
                deckState->inputPorts.push_back({
                    QStringLiteral("u_drv_%1").arg(o.value(QStringLiteral("id")).toInt()),
                    QStringLiteral("input"), o.value(QStringLiteral("name")).toString(), MotionOcc::nativeDriveCommandUnit(o)
                });
            }
            deckState->outputPorts.clear();
            for (const auto& v : m_motionDoc.collection(QStringLiteral("sensors")))
            {
                const QJsonObject o = v.toObject();
                deckState->outputPorts.push_back({
                    QStringLiteral("y_sen_%1").arg(o.value(QStringLiteral("id")).toInt()),
                    QStringLiteral("output"), o.value(QStringLiteral("name")).toString(), MotionOcc::nativeSensorQuantityUnit(o,m_motionDoc)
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
            int applied=0;
            auto pack=serializeOneDimDeck(*deckState);pack["autoSyncToSolver"]=true;
            QString error;
            error=MotionOcc::ParameterExchange::claimedSource(deckState->params,next,eid);
            if(!error.isEmpty() || !MotionOcc::applyParameterImports(next,QJsonArray{QJsonObject{{"oneDimPackage",pack}}},error,&applied)) {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"参数未写回",error);
                return 0;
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

        auto doParseFile = [=](const QString& rawOrResolvedPath, bool restoreProject=false) {
            const QString path = resolveElectroAssetPath(rawOrResolvedPath);
            OneDimDeckState parsed;
            QString err;
            if (!parseOneDimModelDeckFile(path,parsed,err) ||
                (parsed.params.isEmpty() && parsed.inputPorts.isEmpty() && parsed.outputPorts.isEmpty())) {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("一维模型解析失败"),
                    err.isEmpty()?QStringLiteral("文件中没有可用的参数或端口。"):err);
                return;
            }
            MotionOcc::ParameterExchange::matchTargets(parsed.params,m_motionDoc,false,parsed.policy,
                MotionOcc::ParameterExchange::activeSources(m_motionDoc,eid));
            // 仅在恢复原工程时应用历史覆盖值。
            const QJsonObject savedOverrides=row.value(QStringLiteral("parameterOverrides")).toObject();
            if (restoreProject && !savedOverrides.isEmpty())
            {
                for (auto& p : parsed.params)
                {
                    if (savedOverrides.contains(p.name))
                    {
                        const QJsonValue v = savedOverrides.value(p.name);
                        p.currentValue=MotionOcc::ParameterExchange::scalarText(v,p.currentValue);
                    }
                }
            }
            if(!parsed.policy.syncDeclared)parsed.autoSyncToSolver=chkAutoInject->isChecked();
            else if(restoreProject)parsed.autoSyncToSolver=parsed.autoSyncToSolver && chkAutoInject->isChecked();
            {
                const QSignalBlocker guard(chkAutoInject);
                chkAutoInject->setChecked(parsed.autoSyncToSolver);
            }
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
        if (!MotionOcc::ParameterExchange::hasStoredData(row) && !initResolvedFile.isEmpty() && QFileInfo::exists(initResolvedFile))
        {
            doParseFile(initResolvedFile,true);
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
            const int n = MotionOcc::ParameterExchange::matchTargets(deckState->params,m_motionDoc,false,{},
                MotionOcc::ParameterExchange::activeSources(m_motionDoc,eid));
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
            logMessage(QStringLiteral("[一维参数映射] 已自动匹配 %1 项三维机电实体参数").arg(n));
        });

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

        auto setCurrentValue=[=](int pos,const QString& text,QString& why){
            auto& p=deckState->params[pos];
            auto candidate=text;
            if(!MotionOcc::ParameterExchange::editedValue(p,candidate,targetMap().value(p.targetBinding).unit,why)){
                why=p.name+"　"+why;
                return false;
            }
            p.currentValue=candidate;
            return true;
        };
        connect(tblParams, &QTableWidget::cellChanged, panel, [=](int r, int c) {
            if ((c!=1 && c!=3) || r < 0 || r >= visibleIndices->size()) return;
            const int pos=(*visibleIndices)[r];
            const auto raw=tblParams->item(r,c)?tblParams->item(r,c)->text():QString();
            QString why;
            if(c==3)deckState->params[pos].unit=raw.trimmed();
            else if(!setCurrentValue(pos,raw,why)){
                rebuildParamTable();
                lblSummary->setText(why);
                lblSummary->setToolTip(why);
                lblSummary->setMinimumHeight(lblSummary->fontMetrics().lineSpacing()*4);
                logMessage(why);
                return;
            }
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
        });

        targetPicker->change=[=](const QString& key){
            const int pos=visibleIndices->value(tblParams->currentRow(),-1);
            if(pos<0 || pos>=deckState->params.size())return;
            deckState->params[pos].targetBinding=key;
            rebuildParamTable();
            refreshSummaryBanner();
            persistImportState();
        };
        connect(tblParams,&QTableWidget::cellDoubleClicked,panel,[=](int row,int col){
            if(col==0 && row>=0 && row<visibleIndices->size())targetPicker->openEditor();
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
                QStringLiteral("一维参数覆盖卡 (*.json);;FMI 2.0 参数说明 (*.xml)"));
            if (fn.isEmpty()) return;
            QString issue;
            if (!ParameterDeck::writeFile(fn,serializeOneDimDeck(*deckState),issue)) {
                MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,QStringLiteral("一维参数导出失败"),issue);
                return;
            }
            logMessage(QStringLiteral("[一维参数导出] 已保存一维参数卡：%1").arg(fn));
        });

        // 860x520 无边框 7 列宽屏审查弹窗
        connect(btnWideInspect, &QPushButton::clicked, panel, [=] {
            MechMainWindow::mFramelessDialog dlg(m_host.mainWindow);
            dlg.setObjectName(QStringLiteral("mxElectroWideInspectorDialog"));
            dlg.setWindowTitle(QStringLiteral("一维参数"));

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

            auto* wideTbl = new QTableWidget(deckState->params.size(), 8, &dlg);
            wideTbl->setStyleSheet(loadPanelTableQss());
            banner->setTextFormat(Qt::PlainText);
        banner->setWordWrap(true);
        MotionParameterUi::setupInspection(wideTbl);
        auto populateWide = [&] {
                const QSignalBlocker b(wideTbl);
                const auto targets=targetMap();
            for (int i=0;i<deckState->params.size();++i){
                const auto& p=deckState->params[i];
                MotionParameterUi::inspectionRow(wideTbl,i,p,p.isModified(),targets);
            }
            banner->setText(lblSummary->text());
            };
            populateWide();

            connect(wideTbl, &QTableWidget::cellChanged, &dlg, [&](int r, int c) {
                if (c != 2 || r < 0 || r >= deckState->params.size()) return;
                const auto raw=wideTbl->item(r,c)?wideTbl->item(r,c)->text():QString();
                QString why;
                if(!setCurrentValue(r,raw,why)){
                    populateWide();
                    banner->setText(why);
                    return;
                }
                rebuildParamTable();
                refreshSummaryBanner();
                persistImportState();
                populateWide();
            });
            vlay->addWidget(wideTbl, 1);

            auto* btnRow = new QHBoxLayout();
            auto* btnSync  = new QPushButton(QStringLiteral("写回模型"), &dlg);
            auto* btnClose = new QPushButton(QStringLiteral("关闭"), &dlg);
            btnSync->setToolTip(QStringLiteral("将已映射参数批量写回三维机电液模型实体"));
            btnClose->setToolTip(QStringLiteral("保留当前值，返回参数栏。"));
            MxMotionExt::styleMotionSecondaryButton(btnSync, true);
            MxMotionExt::styleMotionPrimaryButton(btnClose, true);
            connect(btnSync,  &QPushButton::clicked, &dlg, [&] { writeBackToThreeDimEntities(); });
            connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
            btnRow->addStretch(1);
            btnRow->addWidget(btnSync);
            btnRow->addWidget(btnClose);
            vlay->addLayout(btnRow);

            dlg.setExternalLayout(vlay, true);
            dlg.resize(1040,qBound(310,165+(wideTbl->rowCount()+1)*wideTbl->verticalHeader()->defaultSectionSize(),600));
            dlg.exec();
        });

        // 端口表增删与直编
        connect(tblInPorts, &QTableWidget::cellChanged, panel, [=](int r, int c) {
            if (r < 0 || r >= deckState->inputPorts.size() || !tblInPorts->item(r, c)) return;
            const QString txt = tblInPorts->item(r, c)->text().trimmed();
            if (c == 0) deckState->inputPorts[r].name = txt;
            else if (c == 2) deckState->inputPorts[r].binding = txt;
            else if (c == 1) deckState->inputPorts[r].unit = txt;
            else if (c == 3) deckState->inputPorts[r].description = txt;
            persistImportState();
        });
        connect(tblOutPorts, &QTableWidget::cellChanged, panel, [=](int r, int c) {
            if (r < 0 || r >= deckState->outputPorts.size() || !tblOutPorts->item(r, c)) return;
            const QString txt = tblOutPorts->item(r, c)->text().trimmed();
            if (c == 0) deckState->outputPorts[r].name = txt;
            else if (c == 2) deckState->outputPorts[r].binding = txt;
            else if (c == 1) deckState->outputPorts[r].unit = txt;
            else if (c == 3) deckState->outputPorts[r].description = txt;
            persistImportState();
        });
        connect(btnAddPort, &QPushButton::clicked, panel, [=] {
            const bool isOut = (tabPorts->currentIndex() == 1);
            const auto name=MotionOcc::ParameterExchange::newPortName(deckState->inputPorts,deckState->outputPorts,isOut);
            auto& ports=isOut?deckState->outputPorts:deckState->inputPorts;
            ports.push_back({name,isOut?"output":"input",{},{}});
            rebuildPortTables();
            MotionParameterUi::selectNewPort(tabPorts);
            refreshSummaryBanner();
            persistImportState();
        });
        connect(btnDelPort, &QPushButton::clicked, panel, [=] {
            const bool isOut = (tabPorts->currentIndex() == 1);
            QTableWidget* tbl = isOut ? tblOutPorts : tblInPorts;
            if(tbl->selectionModel()->selectedRows().isEmpty())return;
            const int r=tbl->selectionModel()->selectedRows().first().row();
            if (isOut && r < deckState->outputPorts.size()) deckState->outputPorts.removeAt(r);
            else if (!isOut && r < deckState->inputPorts.size()) deckState->inputPorts.removeAt(r);
            rebuildPortTables();
            refreshSummaryBanner();
            persistImportState();
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
        MotionParameterUi::fitSource(foldBasic,tblParams,btnWideInspect);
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

        QVector<PlantChannelCand> vars;
        QJsonArray mapping;
        QMap<QString,QJsonObject> units;
        QSet<QString> seen;
        int inputCount=0;
        const auto fail=[=](const QString& why) { if(outError) *outError=why;return false; };
        for(const bool input:{true,false}) {
            const auto group=input?QStringLiteral("inputs"):QStringLiteral("outputs");
            auto ports=exportSpec.value(group).toArray();
            if(!exportSpec.contains(group)) {
                for(const auto& p:plantCandidates(m_motionDoc,input))
                    ports.append(QJsonObject{{"name",p.suggestedVar},{"binding",p.key},{"unit",p.unit}});
            }
            if(ports.isEmpty()) return fail(input?"请先添加一个有效的输入通道。":"请先添加一个有效的输出通道。");
            for(const auto& json:ports) {
                auto port=json.toObject();
                const auto name=port["name"].toString().trimmed();
                if(!QRegularExpression("^[a-zA-Z_][a-zA-Z0-9_]*$").match(name).hasMatch() || seen.contains(name))
                    return fail(QString("端口名 %1 重复或无效。请用字母、数字和下划线，首位不能是数字。").arg(name));
                seen.insert(name);
                QString why;
                if(!MotionOcc::convertPlantPort(m_motionDoc,port,input,why)) return fail(why);
                const auto unit=port["unit"].toString();
                const auto def=MotionOcc::physicalUnitDefinition(unit);
                if(def.isEmpty()) return fail("无法换算为国际单位  "+unit);
                units[unit]=def;
                port["name"]=name;
                port["valueReference"]=vars.size()+1;
                vars.push_back({port["binding"].toString(),name,unit,name});
                mapping.append(port);
            }
            if(input) inputCount=vars.size();
        }
        const int outputCount=vars.size()-inputCount;
        QString plantErr;
        if(!MotionOcc::writeNativeMotionDocument(dir.filePath("mxsim_plant.motion.json"),m_motionDoc,plantErr,true))
            return fail(plantErr);
        QSaveFile portFile(dir.filePath("port-mapping.json"));
        const auto bytes=QJsonDocument(QJsonObject{{"formula","target = source * effectiveScale + offset"},{"ports",mapping},
             {"runtime","interface-template"}}).toJson();
        if(!portFile.open(QIODevice::WriteOnly) || portFile.write(bytes)!=bytes.size() || !portFile.commit())
            return fail("无法写入端口换算表。");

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
               << "<fmiModelDescription fmiVersion=\"2.0\" modelName=\"" << modelId.toHtmlEscaped()
               << "\" guid=\"{853cea42-255e-472c-ba24-ddf1c4daa91c}\" generationTool=\"MxSim Studio\" numberOfEventIndicators=\"0\">\n"
               << "  <CoSimulation modelIdentifier=\"" << modelId.toHtmlEscaped()
               << "\" canHandleVariableCommunicationStepSize=\"true\" canInterpolateInputs=\"true\"/>\n"
               << "  <UnitDefinitions>\n";
            for(auto it=units.cbegin();it!=units.cend();++it) {
                const auto& def=it.value();
                ts<<"    <Unit name=\""<<it.key().toHtmlEscaped()<<"\"><BaseUnit";
                for(const auto* key:{"kg","m","s","A","rad"})
                    if(def.value(key).toInt()) ts<<" "<<key<<"=\""<<def.value(key).toInt()<<"\"";
                ts<<" factor=\""<<QString::number(def["factor"].toDouble(),'g',17)<<"\"/></Unit>\n";
            }
            ts << "  </UnitDefinitions>\n"
               << "  <DefaultExperiment startTime=\"0.0\" stopTime=\"" << stopTime << "\" stepSize=\"" << commStep << "\"/>\n"
               << "  <ModelVariables>\n";
            for (int i = 0; i < vars.size(); ++i)
            {
                const auto& pv = vars[i];
                QString safeDesc = pv.key;
                safeDesc.replace(QLatin1Char('&'), QStringLiteral("&amp;")).replace(QLatin1Char('"'), QStringLiteral("&quot;"));
                ts << "    <!-- Index " << (i + 1) << " -->\n"
                   << "    <ScalarVariable name=\"" << pv.suggestedVar << "\" valueReference=\"" << (i+1)
                   << "\" causality=\"" << (i<inputCount ? "input" : "output")
                   << "\" variability=\"continuous\" description=\"" << safeDesc << "\">\n"
                   << "      <Real unit=\"" << pv.unit.toHtmlEscaped() << "\"" << (i<inputCount ? " start=\"0.0\"" : "") << "/>\n"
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
                   << "    (void)tid;\n"
                   << "    ssSetErrorStatus(S, \"Interface template only. Connect the motion runtime using port-mapping.json before running.\");\n}\n\n"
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
                    const QString pName = vars[i].suggestedVar;
                    const int yTop = 55 + i * 35;
                    ts << "add_block('simulink/Sources/Constant', [mdl '/" << pName << "'], 'Value', '0', 'Position', [50 " << yTop << " 120 " << (yTop + 22) << "]);\n"
                       << "add_line(mdl, '" << pName << "/1', 'Mux_u/" << (i + 1) << "');\n";
                }
                for (int i = 0; i < outputCount; ++i)
                {
                    const QString pName = vars[inputCount + i].suggestedVar;
                    const int yTop = 55 + i * 35;
                    ts << "add_block('simulink/Sinks/Out1', [mdl '/" << pName << "'], 'Position', [510 " << yTop << " 560 " << (yTop + 22) << "]);\n"
                       << "add_line(mdl, 'Demux_y/" << (i + 1) << "', '" << pName << "/1');\n";
                }
                ts << "save_system(mdl, [mdl '.slx']);\n";
            }
        }

        logMessage(QStringLiteral("[联合仿真] 已导出端口单位换算表、接口描述与接线模板至 %1 · 输入 %2 / 输出 %3")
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

        auto buildInputCands = [this] {return plantCandidates(m_motionDoc,true);};
        auto buildOutputCands = [this] {return plantCandidates(m_motionDoc,false);};
        auto setup5ColPlantTbl = [](QTableWidget* tbl) {
            tbl->setStyleSheet(loadPanelTableQss());
            tbl->setHorizontalHeaderLabels({
                QStringLiteral("变量"), QStringLiteral("绑定三维通道"),
                QStringLiteral("缩放"), QStringLiteral("偏移"), QStringLiteral("外部单位")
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
        lblPortSummary->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));

        foldPorts->addRow(portToolsWrap);
        foldPorts->addRow(tabPorts);
        foldPorts->addRow(lblPortSummary);
        panel->addSection(foldPorts);

        // -------------------- Fold 3: 接口导出与本机求解 --------------------
        auto* foldRun = new MechMainWindow::FoldSection(QStringLiteral("接口导出与本机求解"), panel->bodyWidget());
        auto* btnExport = new QPushButton(QStringLiteral("导出端口与接线模板…"), foldRun);
        btnExport->setObjectName(QStringLiteral("mxCoSimExportExecuteBtn"));
        btnExport->setToolTip(QStringLiteral("导出接口描述、单位换算表和接线模板，需另行连接外部运行时。"));
        styleCompactPanelBtn(btnExport, true, 64);

        auto* btnLoopback = new QPushButton(QStringLiteral("本机求解校验"), foldRun);
        btnLoopback->setObjectName(QStringLiteral("mxCoSimLoopbackCheckBtn"));
        styleCompactPanelBtn(btnLoopback, false, 64);
        btnLoopback->setToolTip(QStringLiteral("求解本机多体与控制模型，外部单元需另行连接。"));

        auto* barProgress = new QProgressBar(foldRun);
        barProgress->setRange(0, 100);
        barProgress->setValue(0);
        barProgress->setFixedHeight(14);
        barProgress->setVisible(false);

        auto* lblLiveStatus = new QLabel(QStringLiteral("就绪"), foldRun);
        lblLiveStatus->setWordWrap(true);
        lblLiveStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));

        foldRun->addRow(btnExport);
        foldRun->addRow(btnLoopback);
        foldRun->addRow(barProgress);
        foldRun->addRow(lblLiveStatus);
        panel->addSection(foldRun);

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
                auto readNumber=[&](int c,double def) {
                    if(!tbl->item(r,c))return QJsonValue(def);
                    bool ok=false;
                    const auto str=tbl->item(r,c)->text().trimmed();
                    double val=str.toDouble(&ok);
                    return ok && std::isfinite(val)?QJsonValue(val):QJsonValue(str);
                };
                const QString u  = tbl->item(r, 4) ? tbl->item(r, 4)->text().trimmed() : QStringLiteral("-");
                arr.append(QJsonObject{
                    {QStringLiteral("name"), name},
                    {QStringLiteral("binding"), bind},
                    {QStringLiteral("scale"), readNumber(2,1.)},
                    {QStringLiteral("offset"), readNumber(3,0.)},
                    {QStringLiteral("unit"), u}
                });
            }
            return arr;
        };

        auto refreshPortCountLabel = [=] {
            QString issue;
            for(auto* table:{tblIn,tblOut}) {
                QSignalBlocker block(table);
                const auto ports=serializePortTable(table);
                for(int i=0;i<ports.size();++i) {
                    auto port=ports.at(i).toObject();
                    auto* item=table->item(i,4);
                    if(!item) continue;
                    QString why;
                    const bool input=table==tblIn;
                    if(!MotionOcc::convertPlantPort(m_motionDoc,port,input,why)) {
                        if(issue.isEmpty()) issue=why;
                        item->setForeground(QColor(MxFunctions::UiPalette::errorHex()));
                        item->setToolTip(why);
                    } else {
                        item->setForeground(QColor(MxFunctions::UiPalette::textHex()));
                        const auto source=port[input?"unit":"nativeUnit"].toString();
                        const auto target=port[input?"nativeUnit":"unit"].toString();
                        item->setToolTip(QString("%1 → %2，单位系数 %3\n目标值 = 源值 × %4 + %5").arg(source,target)
                             .arg(port["unitFactor"].toDouble(),0,'g',12).arg(port["effectiveScale"].toDouble(),0,'g',12)
                             .arg(port["offset"].toDouble(),0,'g',12));
                    }
                }
            }
            lblPortSummary->setTextFormat(Qt::PlainText);
            lblPortSummary->setToolTip(issue.isEmpty()?QStringLiteral("先换算单位，再应用缩放和偏移。"):issue);
            lblPortSummary->setText(issue.isEmpty()?QString("输入 %1 路，输出 %2 路").arg(tblIn->rowCount()).arg(tblOut->rowCount()):issue);
            lblPortSummary->setStyleSheet("color:"+(issue.isEmpty()?MxFunctions::UiPalette::textHex():MxFunctions::UiPalette::errorHex()));
            btnExport->setEnabled(issue.isEmpty());
        };

        auto saveExportEntity = [=] {
            refreshPortCountLabel();
            if (cid < 0) return;
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("electroExports"), cid);
            if (updated.isEmpty()) return;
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
            int sel = -1;
            for (int i = 0; i < cands.size(); ++i)
            {
                cmb->addItem(cands[i].label, cands[i].key);
                cmb->setItemData(i, cands[i].unit, Qt::UserRole + 1);
                if (cands[i].key == bindKey)
                    sel = i;
            }
            if(sel<0) {
                sel=cmb->count();
                cmb->addItem("目标已失效，请重新选择",bindKey);
            }
            cmb->setCurrentIndex(sel);
            cmb->setToolTip(cmb->currentText());
            tbl->setCellWidget(r, 1, cmb);
            tbl->setItem(r, 2, new QTableWidgetItem(QString::number(sc, 'g', 15)));
            tbl->setItem(r, 3, new QTableWidgetItem(QString::number(off, 'g', 15)));
            const bool infer=unitStr.isEmpty() || QStringList{"-","cmd","SI","°/mm","deg_or_mm","rate"}.contains(unitStr);
            tbl->setItem(r,4,new QTableWidgetItem(infer?cands.value(sel).unit:unitStr));

            connect(cmb, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
                cmb->setToolTip(cmb->currentText());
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
            if(inCands.isEmpty()) {lblLiveStatus->setText("没有可用的输入通道。");return;}
            const auto& c = inCands[std::min(tblIn->rowCount(), inCands.size() - 1)];
            appendPlantPortRow(tblIn, inCands, QStringLiteral("u%1").arg(tblIn->rowCount() + 1), c.key, 1.0, 0.0, c.unit);
            tabPorts->setCurrentIndex(0);
            refreshPortCountLabel();
            saveExportEntity();
        });
        connect(btnAddOut, &QPushButton::clicked, panel, [=] {
            const auto outCands = buildOutputCands();
            if(outCands.isEmpty()) {lblLiveStatus->setText("没有可用的输出通道。");return;}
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
                {QStringLiteral("modelName"), m_motionDoc.entity(QStringLiteral("electroExports"), cid).value("name").toString(QStringLiteral("MxSimMotionPlant"))},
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
                lblLiveStatus->setText(QStringLiteral("已导出端口换算表、接口描述与接线模板。运行前请连接外部求解器。目录  %1").arg(dir));
                lblLiveStatus->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::success().name()));
            }
        });

        // 本机模型求解（后台多线程求解 + 进度窗可中止）
        connect(btnLoopback, &QPushButton::clicked, panel, [=] {
            if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
                return;
            const int sid = comboInt(cmbScenario, m_activeScenarioId);
            barProgress->setValue(0);
            barProgress->setVisible(true);
            lblLiveStatus->setText(QStringLiteral("正在执行本机模型求解校验…"));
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
            loopOpts.title = QStringLiteral("本机模型求解校验");
            loopOpts.initialStage = QStringLiteral("正在准备本机模型…");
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
                ctx.setStage(QStringLiteral("正在后台执行本机模型求解..."));
                const auto st = MotionOcc::solveNativeMotion(prep, solved, err, cb);
                return (st == MotionOcc::SolveStatus::Completed && !solved.frames.empty());
            }, &wasCancelled);

            if (!ok)
            {
                barProgress->setVisible(false);
                if (wasCancelled && err.isEmpty())
                    err = QStringLiteral("用户已中止本机模型求解");
                lblLiveStatus->setText(QStringLiteral("%1：%2")
                    .arg(prepFailed ? QStringLiteral("本机求解未通过") : QStringLiteral("本机求解失败"), err));
                lblLiveStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::error().name()));
                return;
            }


            const int targetSid=solved.scenarioId;
            if (targetSid<0 || (sid>=0 && sid!=targetSid) || prep.scenario.id!=targetSid || solved.frames.empty()) {
                lblLiveStatus->setText(QStringLiteral("结果与求解方案不匹配，已保留原结果。"));
                return;
            }
            retainPreviousRun(targetSid,solved.runId);
            if (m_host.assemblyDoc) prep.document.root["_resultGeometrySource"]=
                MxMotionCore::motionAssemblySignature(*m_host.assemblyDoc,m_motionDoc,targetSid);
            recordResultSource(targetSid,m_motionDoc);
            m_inputsByScenario[targetSid]  = prep;
            m_resultsByScenario[targetSid] = solved;
            activateScenarioResult(targetSid);

            barProgress->setValue(100);
            lblLiveStatus->setText(QStringLiteral("本机模型求解完成，共 %1 帧。未连接外部程序。").arg(solved.frames.size()));
            lblLiveStatus->setStyleSheet("color:"+MxFunctions::UiPalette::success().name());
            logMessage(lblLiveStatus->text());
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
