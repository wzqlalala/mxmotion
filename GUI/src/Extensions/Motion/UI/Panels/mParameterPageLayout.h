#pragma once
#pragma execution_character_set("utf-8")

#include <QStackedLayout>
#include <QWidget>

namespace MechMainWindow
{
    class ParameterPageLayout final : public QStackedLayout
    {
    public:
        explicit ParameterPageLayout(QWidget* host)
            : QStackedLayout(host)
        {
            setContentsMargins(0, 0, 0, 0);
            if (host)
                host->setSizePolicy(host->sizePolicy().horizontalPolicy(), QSizePolicy::Maximum);
            connect(this, &QStackedLayout::currentChanged, this, [this] { invalidate(); });
        }

        QSize sizeHint() const override
        {
            if (const auto* page = itemAt(currentIndex()))
                return page->sizeHint();
            return QStackedLayout::sizeHint();
        }

        QSize minimumSize() const override
        {
            if (const auto* page = itemAt(currentIndex()))
                return page->minimumSize();
            return QStackedLayout::minimumSize();
        }

        bool hasHeightForWidth() const override
        {
            const auto* page = itemAt(currentIndex());
            return page && page->hasHeightForWidth();
        }

        int heightForWidth(int width) const override
        {
            const auto* page = itemAt(currentIndex());
            return page ? qMax(page->minimumSize().height(), page->heightForWidth(width)) : 0;
        }
    };
}
