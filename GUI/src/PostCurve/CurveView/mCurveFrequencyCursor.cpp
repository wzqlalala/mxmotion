#include "mCurveFrequencyCursor.h"

#include <QEvent>
#include <QPainter>
#include <qwt_plot.h>
#include <qwt_plot_canvas.h>
#include <qwt_plot_layout.h>
#include <qwt_scale_div.h>
#include <qwt_scale_map.h>

namespace PostCurve
{
	mCurveFrequencyCursor::mCurveFrequencyCursor(QWidget* overlayParent, QwtPlot* topPlot)
		: QWidget(overlayParent)
		, m_top(topPlot)
	{
		//持续态参考线压在全部内容之上；透明不挡画布拾取/缩放/滚轮交互
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		if (overlayParent != nullptr)
		{	//铺满父域并跟随父 resize（缩放等映射变化走 paintEvent 现算）；
			//子 widget 创建默认 hidden，须显式 show 才上屏（2026-11-18 真机
			//首验无线的根因）
			setGeometry(overlayParent->rect());
			overlayParent->installEventFilter(this);
			raise();
			show();
		}
	}

	void mCurveFrequencyCursor::setXValue(double x)
	{
		if (qFuzzyCompare(m_x, x))
			return;
		m_x = x;
		//隐去后值重回域内：hidden 子窗收不到 paintEvent，先 show 再请求重绘
		show();
		update();
	}

	void mCurveFrequencyCursor::setLowerPlot(QwtPlot* lowerPlot)
	{
		if (m_lower == lowerPlot)
			return;
		m_lower = lowerPlot;
		//复数下面板重建可能晚于游标创建（先挂游标后开复数），新面板 Z 序会
		//压住贯穿段——换绑时重新置顶
		raise();
		update();
	}

	void mCurveFrequencyCursor::refresh()
	{
		double px = 0.0;
		int yTop = 0;
		int yBottom = 0;
		if (resolveGeometry(px, yTop, yBottom))
		{
			//已可见时 show 为空操作；隐去态（此前越界）重回域内在此恢复
			show();
			update();
		}
		else if (isVisible())
		{
			hide();   //越界：隐去触发父域重绘收掉旧墨
		}
	}

	//父（mPlotView）尺寸变化→铺满新域并重绘（隐去态随域变化恢复可见）
	bool mCurveFrequencyCursor::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == parentWidget() && event->type() == QEvent::Resize)
		{	//先铺满新域再重绘；其余事件全部放行
			setGeometry(parentWidget()->rect());
			show();
			update();
		}
		return QWidget::eventFilter(watched, event);
	}

	//像素几何现算：x=上面板 xBottom 轴映射（plotLayout canvas 区间；canvasRect
	//是 QwtPlot 内部坐标，须平移 QwtPlot 在父域中的原点）；y=上面板 canvas 顶
	//→下面板 canvas 底（含两面板布局间隙；无下面板退化为上面板 canvas 全高）
	bool mCurveFrequencyCursor::resolveGeometry(double& px, int& yTop, int& yBottom) const
	{
		if (m_top == nullptr || m_top->canvas() == nullptr)
			return false;
		const QRectF canvas = m_top->plotLayout()->canvasRect();
		if (canvas.width() <= 0.0)
			return false;
		const QwtScaleDiv div = m_top->axisScaleDiv(QwtPlot::xBottom);
		QwtScaleMap map;
		map.setPaintInterval(canvas.left(), canvas.right());
		map.setScaleInterval(div.lowerBound(), div.upperBound());
		const double canvasPx = map.transform(m_x);
		if (canvasPx < canvas.left() || canvasPx > canvas.right())
			return false;
		const QWidget* parentW = parentWidget();
		const QPoint plotOrigin = m_top->mapTo(parentW, QPoint(0, 0));
		px = canvasPx + plotOrigin.x();
		const QPoint topOrigin = m_top->canvas()->mapTo(parentW, QPoint(0, 0));
		yTop = topOrigin.y();
		const QWidget* lowerW = (m_lower != nullptr && m_lower->canvas() != nullptr)
			? static_cast<const QWidget*>(m_lower->canvas()) : nullptr;
		if (lowerW != nullptr)
			yBottom = lowerW->mapTo(parentW, QPoint(0, lowerW->height())).y();
		else
			yBottom = topOrigin.y() + m_top->canvas()->height();
		return yBottom >= yTop;
	}

	void mCurveFrequencyCursor::paintEvent(QPaintEvent*)
	{
		double px = 0.0;
		int yTop = 0;
		int yBottom = 0;
		if (!resolveGeometry(px, yTop, yBottom))
		{	//越界/映射不可用：隐去整 widget——本 widget 无背景自清，静默返回会
			//残留上一帧的线（旧值位置残线隐患），hide 触发父域重绘收掉旧墨
			if (isVisible())
				hide();
			return;
		}
		QPainter painter(this);
		painter.setPen(QPen(Qt::red, 1.0));
		painter.drawLine(QPointF(px, qreal(yTop)), QPointF(px, qreal(yBottom)));
	}
}
