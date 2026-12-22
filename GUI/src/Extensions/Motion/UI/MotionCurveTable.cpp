#include "MotionCurveTable.h"
#include "MotionUiHelpers.h"
#include "../Engine/NativePhysicalInput.h"

#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QSaveFile>
#include <QSignalBlocker>

namespace MxMotionExt {
namespace {
using MotionOcc::convertPhysicalValue;
constexpr int maxRows=32768;

struct Samples {
    QString header[2],unit[2];
    QVector<double> column[2];
    int size() const {return column[0].size();}
};

QString unitOf(const QString& header) {
    static const QRegularExpression bracket(R"(\[([^\[\],;]+)\]\s*$)");
    const auto unit=bracket.match(header).captured(1).trimmed();
    if(!unit.isEmpty()) return unit;
    const int pos=header.indexOf(" / ");
    return pos<0?QString():header.mid(pos+3).trimmed();
}

QString headerOf(QTableWidget* table,int i) {
    auto* item=table->horizontalHeaderItem(i);
    return item?item->text().trimmed():QString();
}

QString displayNumber(double value) {return QString::number(value,'g',10);}
QString exactNumber(double value) {return QString::number(value,'g',QLocale::FloatingPointShortest);}

bool parseText(QString text,Samples& input,QString& error) {
    error.clear();
    if(text.size()>4*1024*1024) {error="文件过大，请分批导入。";return false;}
    if(text.startsWith(QChar::ByteOrderMark)) text.remove(0,1);
    text.replace("\r\n","\n").replace('\r','\n');
    const auto lines=text.split('\n');
    static const QRegularExpression spaces("\\s+");
    QChar delimiter;
    for(int i=0;i<lines.size();++i) {
        const auto& line=lines[i];
        const auto trimmed=line.trimmed();
        if(trimmed.isEmpty() || trimmed.startsWith('#') || trimmed.startsWith('$')) continue;
        const bool first=input.header[0].isEmpty() && !input.size();
        if(first) delimiter=line.contains('\t')?'\t':line.contains(';')?';':line.contains(',')?',':' ';
        auto fields=delimiter==' '?trimmed.split(spaces):line.split(delimiter);
        if(fields.size()!=2) {error=QString("第 %1 行应有两列，读到 %2 列。").arg(i+1).arg(fields.size());return false;}
        bool number[2]={};
        double value[2]={};
        for(int k=0;k<2;++k) {
            auto& cell=fields[k];
            cell=cell.trimmed();
            if(cell.startsWith('"') && cell.endsWith('"') && cell.size()>=2) cell=cell.mid(1,cell.size()-2).trimmed();
            if(cell.isEmpty()) {error=QString("第 %1 行第 %2 列为空。").arg(i+1).arg(k+1);return false;}
            value[k]=cell.toDouble(&number[k]);
        }
        if(first && !number[0] && !number[1]) {
            for(int k=0;k<2;++k) {
                input.header[k]=fields[k];
                input.unit[k]=unitOf(fields[k]);
                if((fields[k].contains('[') || fields[k].contains(']')) &&
                   (input.unit[k].isEmpty() || fields[k].count('[')!=1 || fields[k].count(']')!=1)) {
                    error=QString("第 %1 行第 %2 列单位格式无效，请使用 名称[单位]。").arg(i+1).arg(k+1);return false;
                }
            }
            continue;
        }
        for(int k=0;k<2;++k) {
            if(!number[k] || !std::isfinite(value[k])) {
                error=QString("第 %1 行第 %2 列需要有限数值，实际为 %3。").arg(i+1).arg(k+1).arg(fields[k].left(32));return false;
            }
        }
        if(input.size() && value[0]<=input.column[0].back()) {
            error=QString("第 %1 行第 1 列横坐标重复或逆序。").arg(i+1);return false;
        }
        if(input.size()>=maxRows) {error=QString("最多导入 %1 行。").arg(maxRows);return false;}
        for(int k=0;k<2;++k) input.column[k]<<value[k];
    }
    if(!input.size()) {error="未找到两列数值。";return false;}
    return true;
}

QString rangeText(const QVector<double>& values,double scale) {
    auto bounds=std::minmax_element(values.cbegin(),values.cend());
    return QString("%1 至 %2").arg(displayNumber(*bounds.first*scale),displayNumber(*bounds.second*scale));
}

// 函数的纵轴可作为子表达式再次参加运算，保留它自己的量纲，不强行套用最终输出量纲。
bool review(QWidget* owner,Samples& input,const QStringList& target,bool subExpression,const QString& operation) {
    MechMainWindow::mFramelessDialog dialog(owner);
    dialog.setObjectName("mxCurveImportReview");
    dialog.setWindowTitle("核对两列数据");
    dialog.resize(646,274);
    auto* root=new QVBoxLayout;
    root->setSpacing(8);
    auto label=[&](const QString& title) {
        auto* item=new QLabel(&dialog);
        item->setTextFormat(Qt::PlainText);
        item->setText(title);
        item->setWordWrap(true);
        return item;
    };
    auto* summary=label(QString("%1    ·    %2 个采样点").arg(operation).arg(input.size()));
    root->addWidget(summary);
    auto* matrix=new QGridLayout;
    matrix->setSpacing(6);
    root->addLayout(matrix);
    QLineEdit* fields[2];
    QLabel* dest[2];
    QLabel* range[2];
    QLabel* edges[2];
    const QStringList columns{"来源列","来源单位","目标列","换算后范围"};
    for(int j=0;j<columns.size();++j) matrix->addWidget(label(columns[j]),0,j);
    for(int k=0;k<2;++k) {
        const auto title=input.header[k].isEmpty()?QString("第 %1 列").arg(k+1):input.header[k];
        auto* source=label(title.left(48));
        source->setToolTip(title);
        matrix->addWidget(source,1+k,0);
        fields[k]=new QLineEdit(input.unit[k],&dialog);
        fields[k]->setObjectName(QString("mxCurveUnit%1").arg(k));
        fields[k]->setMinimumWidth(70);
        fields[k]->setMaximumWidth(114);
        fields[k]->setReadOnly(!input.unit[k].isEmpty());
        fields[k]->setPlaceholderText("请填单位");
        matrix->addWidget(fields[k],1+k,1);
        dest[k]=label(target[k]);
        matrix->addWidget(dest[k],1+k,2);
        range[k]=label({});
        matrix->addWidget(range[k],1+k,3);
        edges[k]=label({});
        root->addWidget(edges[k]);
    }
    for(int i=0;i<4;++i) matrix->setColumnStretch(i,i==1?2:3);
    auto* status=label({});
    status->setObjectName("mxCurveStatus");
    root->addWidget(status);
    auto* foot=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    auto* apply=foot->button(QDialogButtonBox::Ok);
    apply->setText(subExpression?"插入函数":"写入表格");
    apply->setObjectName("mxCurveApply");
    foot->button(QDialogButtonBox::Cancel)->setText("取消");
    root->addStretch(1);
    root->addWidget(foot);
    dialog.setExternalLayout(root,true);
    double scale[2]={1.,1.};
    const auto update=[&] {
        QString issue;
        for(int k=0;k<2;++k) {
            const QString src=fields[k]->text().trimmed();
            const QString dst=subExpression && k==1?src:unitOf(target[k]);
            const auto& from=src;
            if(subExpression && k==1) dest[k]->setText(src.isEmpty()?"函数值":"函数值 / "+src);
            const auto& v=input.column[k];
            range[k]->setText("—");
            edges[k]->setText(QString("第 %1 列   原始范围 %2").arg(k+1).arg(rangeText(v,1)));
            double f=1.;
            if(from.isEmpty() || (dst.isEmpty() && from!="1") ||
               (!(from==dst && dst=="N/mm^n") && !convertPhysicalValue(1.,from,dst.isEmpty()?"1":dst,f))) {
                if(issue.isEmpty()) issue=from.isEmpty()?
                    QString("请指定第 %1 列来源单位。无量纲填 1。").arg(k+1):
                    QString("第 %1 列的 %2 无法换算成 %3，请核对表头。").arg(k+1).arg(from,dst.isEmpty()?"无量纲":dst);
                continue;
            }
            if(std::any_of(v.begin(),v.end(),[f](double a){return !std::isfinite(a*f);})) {
                issue=QString("第 %1 列换算后超出数值范围。").arg(k+1);
                continue;
            }
            scale[k]=f;
            range[k]->setText(rangeText(v,f));
            edges[k]->setText(QString("第 %1 列   原始范围 %2 %3    ·    换算后首点 %4    末点 %5 %6")
                .arg(k+1).arg(rangeText(v,1),from,displayNumber(v.front()*f),displayNumber(v.back()*f),dst));
        }
        apply->setEnabled(issue.isEmpty());
        status->setStyleSheet("color:"+(issue.isEmpty()?MxFunctions::UiPalette::mutedHex():MxFunctions::UiPalette::errorHex()));
        status->setText(issue.isEmpty()?"将按原始顺序写入。请核对列名、单位与首末点。":issue);
    };
    for(auto* edit:fields) QObject::connect(edit,&QLineEdit::textChanged,&dialog,update);
    QObject::connect(foot,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(foot,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    update();
    if(dialog.exec()!=QDialog::Accepted || !apply->isEnabled()) return false;
    for(int k=0;k<2;++k) {
        input.unit[k]=fields[k]->text().trimmed();
        if(!subExpression) for(double& v:input.column[k]) v*=scale[k];
    }
    return true;
}
} // namespace

void setCurveHeaders(QTableWidget* table,const QString& first,const QString& second) {
    if(!table) return;
    table->setProperty("mxTypedCurve",true);
    const QSignalBlocker guard(table);
    if(headerOf(table,0)!=first || headerOf(table,1)!=second) table->setHorizontalHeaderLabels({first,second});
    for(int i=0;i<2;++i) if(auto* item=table->horizontalHeaderItem(i)) item->setToolTip(item->text());
}

bool curveCellValue(const QString& text,const QString& unit,double& value) {
    if(!MotionOcc::usesPhysicalInput(text)) {
        static const QRegularExpression live(R"(\b(t|time|x|v)\b)",QRegularExpression::CaseInsensitiveOption);
        return !live.match(text).hasMatch() && evalMotionCalcText(text,value);
    }
    QString issue;
    return !unit.isEmpty() && MotionOcc::parsePhysicalValue(text,unit,value,issue) && std::isfinite(value);
}

bool readCurveCells(QTableWidget* table,QVector<double>& x,QVector<double>& y,QString& error,int minimum) {
    x.clear();y.clear();error.clear();
    const QString units[]={unitOf(headerOf(table,0)),unitOf(headerOf(table,1))};
    const int n=table->rowCount();
    if(n<minimum || n>maxRows) {
        error=QString("需要 %1 至 %2 行采样点。").arg(minimum).arg(maxRows);return false;
    }
    QVector<double> cols[2];
    for(int i=0;i<n;++i) {
        for(int k=0;k<2;++k) {
            auto* c=table->item(i,k);
            double value=0;
            if(!c || !curveCellValue(c->text(),units[k],value)) {
                error=QString("第 %1 行第 %2 列数值或单位无效。").arg(i+1).arg(k+1);return false;
            }
            if(k==0 && i && value<=cols[0].back()) {
                error=QString("第 %1 行横坐标重复或逆序。").arg(i+1);return false;
            }
            cols[k].append(value);
        }
    }
    x.swap(cols[0]);y.swap(cols[1]);
    return true;
}

int importCurveText(QTableWidget* table,const QString& text,bool replace,QString& error) {
    Samples input;
    if(!parseText(text,input,error)) return 0;
    const int first=replace?0:table->currentRow()<0?table->rowCount():table->currentRow();
    const int total=replace?input.size():std::max(first+input.size(),table->rowCount());
    if(total<2 || total>maxRows) {error=QString("数据表需要 2 至 %1 行。").arg(maxRows);return 0;}
    const QStringList columns{headerOf(table,0),headerOf(table,1)};
    if(!review(motionDialogParent(table),input,columns,false,
               replace?"替换当前表格":QString("从表格第 %1 行开始粘贴").arg(first+1))) return 0;
    // 写入前检查粘贴区两侧的边界和原表中将被保留的单元格。
    double previous=0;
    for(int i=0;i<total;++i) {
        const int j=i-first;
        const bool pasted=j>=0 && j<input.size();
        double x=0;
        if(pasted) x=input.column[0][j];
        else {
            double y=0.;
            if(!table->item(i,0) || !curveCellValue(table->item(i,0)->text(),unitOf(columns[0]),x) ||
               !table->item(i,1) || !curveCellValue(table->item(i,1)->text(),unitOf(columns[1]),y)) {
                error=QString("请先修复原表第 %1 行的数值。").arg(i+1);return 0;
            }
        }
        if(i && x<=previous) {
            error=QString("写入后第 %1 行横坐标重复或逆序，原表未改动。").arg(i+1);return 0;
        }
        previous=x;
    }
    const QSignalBlocker guard(table);
    table->setRowCount(total);
    for(int j=0;j<input.size();++j) for(int k=0;k<2;++k)
        table->setItem(j+first,k,new QTableWidgetItem(exactNumber(input.column[k][j])));
    return input.size();
}

bool saveCurveText(QTableWidget* table,const QString& path,QString& error) {
    QVector<double> x,y;
    if(!readCurveCells(table,x,y,error)) return false;
    QStringList columns;
    for(int i=0;i<2;++i) {
        auto name=headerOf(table,i);
        auto unit=unitOf(name);
        if(name.contains(" / ")) name=name.left(name.indexOf(" / "));
        if(name.contains('[')) name=name.left(name.indexOf('['));
        columns<<name.trimmed()+"["+(unit.isEmpty()?QString("1"):unit)+"]";
    }
    QByteArray bytes="\xEF\xBB\xBF";
    bytes+=columns.join(',').toUtf8()+"\r\n";
    for(int i=0;i<x.size();++i)
        bytes+=exactNumber(x[i]).toLatin1()+","+exactNumber(y[i]).toLatin1()+"\r\n";
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit()) {
        error=file.errorString();return false;
    }
    return true;
}

bool reviewMeasuredCurve(QWidget* owner,const QByteArray& bytes,const QString& name,const QString& axisUnit,
                         bool hold,QString& expression,QString& error) {
    expression.clear();
    Samples input;
    if(bytes.size()>4*1024*1024) {error="曲线文件大于 4 MiB，请减少数据行。";return false;}
    if(!parseText(QString::fromUtf8(bytes),input,error)) return false;
    if(input.size()<2) {error="试验曲线至少需要两个采样点。";return false;}
    if(!review(owner,input,{name+" / "+axisUnit,"函数值"},true,hold?"超出范围保持端值":"超出范围停止计算")) return false;
    QByteArray normalized=QString("X[%1],Y[%2]\n").arg(input.unit[0],input.unit[1]).toUtf8();
    for(int i=0;i<input.size();++i)
        normalized+=exactNumber(input.column[0][i]).toLatin1()+","+exactNumber(input.column[1][i]).toLatin1()+"\n";
    return MotionOcc::measuredCurveExpression(normalized,name,axisUnit,hold,expression,error);
}
} // namespace MxMotionExt
