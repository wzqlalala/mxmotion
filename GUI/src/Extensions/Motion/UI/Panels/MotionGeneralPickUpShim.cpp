#pragma execution_character_set("utf-8")

#include "mGeneralPickUp.h"

namespace MechMainWindow
{
    std::shared_ptr<mPickWidgetHighlightServiceBase> mGeneralPickUp::_highlightServiceBase = nullptr;
    std::shared_ptr<mPickWidgetHighlightService> mGeneralPickUp::_highlightService = nullptr;

    mPickWidgetController* mGeneralPickUp::createPickWidget(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightService)
            _highlightService = std::make_shared<mPickWidgetHighlightService>();
        auto* view = new mPickWidgetView(colorBlock, true, false, false, PickMore, parent);
        return new mPickWidgetController(_highlightService, view, parent);
    }

    mPickWidgetController* mGeneralPickUp::createOnePickWidget(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightService)
            _highlightService = std::make_shared<mPickWidgetHighlightService>();
        auto* view = new mPickWidgetView(colorBlock, true, true, true, PickOne, parent);
        return new mPickWidgetController(_highlightService, view, parent);
    }

    mPickWidgetController* mGeneralPickUp::createOneDataWidget(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightService)
            _highlightService = std::make_shared<mPickWidgetHighlightService>();
        auto* view = new mPickWidgetView(colorBlock, true, false, true, PickOne, parent);
        return new mPickWidgetController(_highlightService, view, parent);
    }

    mPickWidgetController* mGeneralPickUp::createMorePickWidget(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightService)
            _highlightService = std::make_shared<mPickWidgetHighlightService>();
        auto* view = new mPickWidgetView(colorBlock, false, true, false, PickMore, parent);
        return new mPickWidgetController(_highlightService, view, parent);
    }

    mPickWidgetController* mGeneralPickUp::createPickWidgetNoTempHight(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightServiceBase)
            _highlightServiceBase = std::make_shared<mPickWidgetHighlightServiceBase>();
        auto* view = new mPickWidgetView(colorBlock, true, false, false, PickMore, parent);
        return new mPickWidgetController(_highlightServiceBase, view, parent);
    }

    mPickWidgetController* mGeneralPickUp::createDirectionPickWidgetPickMore(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightServiceBase)
            _highlightServiceBase = std::make_shared<mPickWidgetHighlightServiceBase>();
        auto* view = new mDirectPickWidgetView(colorBlock, PickMore);
        return new mPickWidgetController(_highlightServiceBase, view, parent);
    }

    mPickWidgetController* mGeneralPickUp::createDirectionPickWidgetPickOne(mColorBlock colorBlock, QWidget* parent)
    {
        if (!_highlightService)
            _highlightService = std::make_shared<mPickWidgetHighlightService>();
        auto* view = new mDirectPickWidgetView(colorBlock, PickOne);
        return new mPickWidgetController(_highlightService, view, parent);
    }
}
