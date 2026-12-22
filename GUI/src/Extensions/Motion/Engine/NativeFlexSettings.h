#pragma once
#include <QJsonObject>
#include <cmath>

namespace MotionOcc {
// 自动柔性体与外部模态体共用一套参数。旧编辑器曾在标准字段旁单独写入 Alpha/Beta，
// 两套值同时存在时保留编辑器最后显示的数值，确认编辑后只写一套。
struct NativeFlexSettings {
    enum { Default=-1, None=0, Modal=1, Rayleigh=2 };
    int dampingType=Rayleigh;
    double ratio=.02;
    double mass=10;
    double stiffness=.0002;
    double cutoff=0;

    static NativeFlexSettings read(const QJsonObject& row,bool imported=false) {
        NativeFlexSettings value;
        const bool rayleigh=row.contains("rayleighAlpha") || row.contains("rayleighBeta") ||
                            row.contains("rayleighMass") || row.contains("rayleighStiffness");
        const bool modal=row.value("useCustomModalDamping").toBool(row.contains("modalDampingRatio"));
        value.dampingType=row.value("dampingType").toInt(!imported || rayleigh ? Rayleigh : modal ? Modal : Default);
        value.ratio=row.value("modalDampingRatio").toDouble(.02);
        value.mass=row.value("rayleighAlpha").toDouble(row.value("rayleighMass").toDouble(imported ? 0. : 10.));
        value.stiffness=row.value("rayleighBeta").toDouble(row.value("rayleighStiffness").toDouble(imported ? 0. : .0002));
        value.cutoff=row.value("frequencyCutoffHz").toDouble(row.value("freqCutoff").toDouble());
        return value;
    }
    void write(QJsonObject& row,bool imported=false) const {
        row.remove("rayleighAlpha");
        row.remove("rayleighBeta");
        if (dampingType!=Default) row["dampingType"]=dampingType;
        else row.remove("dampingType");
        if (imported) {
            row["useCustomModalDamping"]=dampingType==Modal;
            if (dampingType==Default) {
                row.remove("modalDampingRatio");
                row.remove("rayleighMass");
                row.remove("rayleighStiffness");
                return;
            }
        } else {
            row.remove("frequencyCutoffHz");
            row["freqCutoff"]=cutoff;
        }
        row["modalDampingRatio"]=ratio;
        if (!imported || dampingType==Rayleigh) {
            row["rayleighMass"]=mass;
            row["rayleighStiffness"]=stiffness;
        } else {
            row.remove("rayleighMass");
            row.remove("rayleighStiffness");
        }
    }
    double dampingRatio(double frequencyHz) const {
        if (dampingType==None) return 0;
        if (dampingType==Modal) return ratio;
        if (dampingType!=Rayleigh || !(frequencyHz>0)) return -1;
        const double omega=6.2831853071795864769*frequencyHz;
        return .5*(mass/omega+stiffness*omega);
    }
    QString description() const {
        switch (dampingType) {
        case None: return QStringLiteral("无阻尼");
        case Modal: return QStringLiteral("模态阻尼比 %1").arg(ratio,0,'g',9);
        case Rayleigh: return QStringLiteral("瑞利阻尼 α=%1 s⁻¹、β=%2 s").arg(mass,0,'g',9).arg(stiffness,0,'g',9);
        default: return QStringLiteral("默认分频段模态阻尼");
        }
    }
};
} // namespace MotionOcc
