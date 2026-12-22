#pragma once
#include "MxParameterSource.h"
#include "MxNativeParameterBinding.h"
#include <QMap>
#include <QSet>
#include <QRegularExpression>

namespace MotionOcc::ParameterExchange {

inline QString canonicalKey(QString key)
{
    key=key.trimmed();
    const auto start=key.indexOf(':');
    if(start>=0) {
        const int dot=key.indexOf('.',start+1),colon=key.indexOf(':',start+1);
        if(dot>=0 && (colon<0 || dot<colon))key[dot]=':';
    }
    return key;
}

inline QMap<QString,QString> activeSources(const NativeMotionDocument& doc,int self)
{
    QMap<QString,QString> out;
    for(const auto& v:doc.collection("electroImports")){
        const auto row=v.toObject();
        const auto pack=row["oneDimPackage"].toObject();
        if(row["id"].toInt(-1)==self || !row["enabled"].toBool(true) ||
           !row["autoSyncToSolver"].toBool(true) || !pack["autoSyncToSolver"].toBool(true))continue;
        const auto params=pack["parameters"].toArray(row["parameters"].toArray());
        for(const auto& entry:params){
            const auto p=entry.toObject();
            const auto key=canonicalKey(p["targetBinding"].toString(p["binding"].toString()));
            if(!key.isEmpty())out.insert(key,row["name"].toString()+" #"+QString::number(row["id"].toInt())+
                " · "+p["name"].toString());
        }
    }
    return out;
}

template<class Rows>
QString claimedSource(const Rows& rows,const NativeMotionDocument& doc,int self)
{
    const auto active=activeSources(doc,self);
    for(const auto& p:rows){
        const auto key=canonicalKey(p.targetBinding);
        if(active.contains(key))return QString("%1 的目标已由 %2 在求解时写入。请先解除重复绑定。").arg(p.name,active.value(key));
    }
    return {};
}

inline QString fieldName(QString name)
{
    name=name.trimmed().toLower();
    name.remove('_').remove('-').remove(' ');
    static const QMap<QString,QString> aliases{
        {"ra","resistance"},{"armatureresistance","resistance"},{"phaseresistance","resistance"},
        {"rmotor","resistance"},{"rphase","resistance"},
        {"la","inductancemh"},{"inductance","inductancemh"},{"armatureinductance","inductancemh"},
        {"lmotor","inductancemh"},{"kt","torqueconstant"},{"motorconstant","torqueconstant"},
        {"torqueconst","torqueconstant"},{"ke","backemfconstant"},{"emfconstant","backemfconstant"},
        {"kb","backemfconstant"},{"igear","gearratio"},{"motorratio","gearratio"},{"etagear","gearefficiency"},
        {"meshefficiency","gearefficiency"},{"bv","viscousdamping"},{"rotordamping","viscousdamping"},
        {"bmotor","viscousdamping"},{"imax","maxcurrent"},{"currentlimit","maxcurrent"},{"peakcurrent","maxcurrent"},
        {"vbus","busvoltage"},{"vdc","busvoltage"},{"supplyvoltage","busvoltage"},{"nominalvoltage","busvoltage"},
        {"cbus","capacitancemf"},{"buscapacitance","capacitancemf"},{"dccapacitance","capacitancemf"},
        {"rint","internalresistance"},{"sourceresistance","internalresistance"},
        {"kppos","kpposition"},{"poskp","kpposition"},{"kpspd","kpspeed"},{"kpspeedloop","kpspeed"},
        {"kpomega","kpspeed"},{"speedkp","kpspeed"},{"kispd","kispeed"},{"kispeedloop","kispeed"},
        {"kiomega","kispeed"},{"speedki","kispeed"},{"kpcur","kpcurrent"},{"currentkp","kpcurrent"},
        {"kpi","kpcurrent"},{"k","stiffness"},{"c","damping"},
        {"缸径","pistondiameter"},{"活塞缸径","pistondiameter"},{"杆径","roddiameter"},
        {"初始行程","initialstroke"},{"a腔初压","initialpressurea"},{"b腔初压","initialpressureb"}
    };
    return aliases.value(name,name);
}

// 明确的完整键优先。候选必须唯一、量纲兼容且未占用，重复来源不按文件顺序抢占。
template<class Rows>
int matchTargets(Rows& rows,const NativeMotionDocument& doc,bool overwrite=false,
                 const SourcePolicy& policy={},const QMap<QString,QString>& occupied={})
{
    const auto targets=collectThreeDimParameterTargets(doc);
    QMap<QString,ThreeDimParamTarget> exact;
    QMultiMap<QString,ThreeDimParamTarget> byField;
    for (const auto& t:targets) {
        auto key=t.bindingKey.toLower();
        exact.insert(key,t);exact.insert(key.replace(':','.'),t);
        byField.insert(fieldName(t.bindingKey.section(':',2,2)),t);
    }
    QMap<QString,int> used,pending,sourceCounts;
    for(auto& p:rows) {
        p.targetBinding=canonicalKey(p.targetBinding);
        if(!p.targetBinding.isEmpty())++used[p.targetBinding];
        ++sourceCounts[p.name.trimmed()];
    }
    QVector<QString> proposals(rows.size());
    static const QRegularExpression qualified(QStringLiteral("^[^.:]+[.:][0-9]+[.:]"));
    static const QRegularExpression sep(QStringLiteral("[./:\\[\\]]"));
    for(int i=0;i<rows.size();++i) {
        const auto& p=rows[i];
        if(!p.targetBinding.isEmpty() && !overwrite)continue;
        if(p.valueType.compare("String",Qt::CaseInsensitive)==0 || p.valueType.compare("Boolean",Qt::CaseInsensitive)==0)continue;
        const auto name=p.name.trimmed();
        if(name.isEmpty() || policy.unbound.contains(name) || sourceCounts.value(name)!=1)continue;
        const auto canonical=canonicalKey(name.toLower());
        const auto parts=name.split(sep,QString::SkipEmptyParts);
        const auto field=fieldName(parts.isEmpty()?name:parts.last());
        QList<ThreeDimParamTarget> options;
        if(exact.contains(canonical))options.append(exact.value(canonical));
        else if(!qualified.match(canonical).hasMatch())options=byField.values(field);
        QString match;
        for(const auto& t:options) {
            if(!previewBoundParameter(t,p.currentValue,p.unit).valid)continue;
            if(!match.isEmpty()) { match.clear();break; }
            match=t.bindingKey;
        }
        if(!match.isEmpty() && used.value(match)==0 && !occupied.contains(match)) {
            proposals[i]=match;
            ++pending[match];
        }
    }
    int count=0;
    for(int i=0;i<rows.size();++i) {
        const auto& match=proposals[i];
        if(!match.isEmpty() && pending.value(match)==1)rows[i].targetBinding=match;
        if(!rows[i].targetBinding.isEmpty())++count;
    }
    return count;
}

} // namespace MotionOcc::ParameterExchange
