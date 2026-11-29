#pragma once
//NVH 贡献量外壳「结果类型」下拉（面板/模态两壳共享，2026-11-26 用户裁定甲）：
//下拉显示文本=结果文件块头的分析类型原文（面板 "PANEL PARTICIPATION FACTORS" /
//模态 "STRUCTURE PARTICIPATION FACTORS"，字面与读取库 toString(ResultType) 同源）；
//原显示的 $ITEM 类型名（两种文件同为 "MODAL DISPLACEMENT"，区分不出分析类型）转挂
//item userData 作级联键——取键一律走 resultTypeKey()，不再用 currentText()
#pragma execution_character_set("utf-8")

#include <QComboBox>
#include <QString>
#include <QStringList>
#include <QVariant>

#include "pch/PchModel.h"   //PchReader::PchFile/ResultType/toString

namespace PostWindow
{

//分析类型显示文本：文件首个贡献量块的块头原文；无贡献量块回空（调用方回退原名）
inline QString analysisTypeDisplayText(const PchReader::PchFile& file)
{
    using PchReader::ResultType;
    for (const auto& block : file.blocks) {
        if (block.resultType == ResultType::PanelParticipationFactors
            || block.resultType == ResultType::StructureParticipationFactors) {
            return QString::fromLatin1(PchReader::toString(block.resultType));
        }
    }
    return QString();
}

//回填「结果类型」下拉：显示文本=分析类型原文（空则回退类型名），userData=类型名
inline void fillResultTypeCombo(QComboBox* combo, const QStringList& typeNames,
                                const PchReader::PchFile& file)
{
    const QString text = analysisTypeDisplayText(file);
    combo->clear();
    for (const QString& name : typeNames) {
        combo->addItem(text.isEmpty() ? name : text, name);
    }
    if (combo->count() > 0) {
        combo->setCurrentIndex(0);
    }
}

//「结果类型」下拉级联键（$ITEM 类型名，挂 userData）
inline QString resultTypeKey(const QComboBox* combo)
{
    const QVariant key = combo->currentData();
    return key.isValid() ? key.toString() : combo->currentText();
}

} // namespace PostWindow
