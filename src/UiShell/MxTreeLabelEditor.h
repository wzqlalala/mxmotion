#pragma once
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QScrollBar>
#include <QToolTip>
#include <QTreeWidget>
#include <functional>

namespace MxUi {
// 树节点还带有图标、状态和结果标记。只编写真正存储的名称，避免把状态文字写入模型。
class TreeLabelEditor final : public QLineEdit {
    using Rename = std::function<bool(const QString&,QString&)>;
    Rename rename;
    const QString original;
    bool done=false;
    void dismiss() {
        if(done)return;
        done=true;
        hide();deleteLater();
    }
    void finish(bool explicitAccept) {
        if(done)return;
        const auto value=text().trimmed();
        if(value==original){dismiss();return;}
        QString error;
        QPointer<TreeLabelEditor> alive(this);
        done=true;
        auto submit=rename;
        if(value.isEmpty())error=QStringLiteral("名称不能为空。");
        else if(!submit(value,error) && error.isEmpty())error=QStringLiteral("无法修改名称，请重新选择对象。");
        if(!alive)return;
        done=false;
        if(error.isEmpty()){dismiss();return;}
        const auto at=mapToGlobal(QPoint(0,height()));
        if(explicitAccept){selectAll();setFocus();}
        else dismiss();
        QToolTip::showText(at,error);
    }
    bool event(QEvent* e) override {
        if(e->type()==QEvent::ShortcutOverride) {
            const int key=static_cast<QKeyEvent*>(e)->key();
            if(key==Qt::Key_Escape || key==Qt::Key_Return || key==Qt::Key_Enter || key==Qt::Key_F2){
                e->accept();return true;
            }
        }
        return QLineEdit::event(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Escape){dismiss();return;}
        if(e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter){finish(true);return;}
        QLineEdit::keyPressEvent(e);
    }
    void focusOutEvent(QFocusEvent* e) override {
        QLineEdit::focusOutEvent(e);
        if(e->reason()!=Qt::PopupFocusReason && e->reason()!=Qt::ActiveWindowFocusReason)finish(false);
    }
    TreeLabelEditor(QTreeWidget* tree,const QString& title,Rename apply)
        :QLineEdit(title,tree->viewport()),rename(std::move(apply)),original(title){
        setObjectName(QStringLiteral("mxModelTreeLabelEditor"));
        setToolTip(QStringLiteral("Enter 确认，Esc 取消"));
        connect(tree->model(),&QAbstractItemModel::modelAboutToBeReset,this,[this]{dismiss();});
        connect(tree->model(),&QAbstractItemModel::rowsAboutToBeRemoved,this,[this]{dismiss();});
        connect(tree,&QTreeView::collapsed,this,[this]{dismiss();});
        for(auto* bar:{tree->verticalScrollBar(),tree->horizontalScrollBar()})
            connect(bar,&QScrollBar::valueChanged,this,[this]{dismiss();});
    }
public:
    static bool start(QTreeWidgetItem* item,const QString& title,Rename apply) {
        auto* tree=item?item->treeWidget():nullptr;
        if(!tree || !apply)return false;
        tree->scrollToItem(item);
        const auto cell=tree->visualItemRect(item);
        if(!cell.isValid())return false;
        auto* editor=new TreeLabelEditor(tree,title,std::move(apply));
        const int right=tree->viewport()->width()-2;
        const int left=qBound(0,cell.left()+tree->iconSize().width()+6,qMax(0,right-104));
        const int h=qMax(cell.height(),editor->sizeHint().height());
        const int y=qBound(0,cell.center().y()-h/2,qMax(0,tree->viewport()->height()-h));
        editor->setGeometry(left,y,qMax(1,right-left),h);
        editor->show();editor->raise();editor->setFocus(Qt::ShortcutFocusReason);editor->selectAll();
        return true;
    }
};
}
