#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 特定频率红线游标（跨面板贯穿 overlay）
//
// NVH 模态贡献量分析三联动（design D4）：响应曲线/柱状图等本功能产出视口的
// "当前频率"红竖线，跨视口保持同一频率状态。纯视图态：不进文档/命令栈，
// 由 mCurveChartView 经 setFrequencyCursor 下发（值=数据坐标），rebuild 尾部
// 重放。
//
// 2026-11-18 真机判读对齐商软原型：复合双面板（Phase/Magnitude）下原型是
// 一条贯穿线——上下子图 canvas 含布局间隙连成一列。原 QwtPlotItem 双 marker
// 方案各画各 canvas：①间隙断开；②两面板 Y 轴标签宽度不同（科学计数宽标签
// vs 普通窄标签）→ 同一频率各自映射像素错位数像素。故改 overlay 单线：挂
// 在渲染引擎 mPlotView（上下 QwtPlot 共同父）上整高绘制，x 经上面板
// xBottom 轴映射换算（paintEvent 现算），y 范围
// =上面板 canvas 顶→下面板 canvas 底（间隙段覆盖；单图模式退化为上面板
// canvas 全高）。WA_TransparentForMouseEvents 不挡画布拾取/缩放交互。
// 注意：overlay 是画布的兄弟层，引擎重绘画布不会带它重画——缩放/平移等
// 映射变化后须由宿主调 refresh() 请求重算（2026-11-27 补），否则线停在
// 旧像素位。
// =============================================================================

#include "../PostCurveGlobal.h"

#include <QPointer>
#include <QWidget>

class QwtPlot;

namespace PostCurve
{
	class POSTCURVE_EXPORT mCurveFrequencyCursor : public QWidget
	{
	public:
		//overlayParent=渲染引擎 mPlotView（上下 QwtPlot 的共同父）；topPlot=上面板（x 映射源）
		mCurveFrequencyCursor(QWidget* overlayParent, QwtPlot* topPlot);

		//游标 X（数据坐标）
		void setXValue(double x);
		double xValue() const { return m_x; }

		//复数下面板（决定贯穿下沿；null=单图模式只覆盖上面板）
		void setLowerPlot(QwtPlot* lowerPlot);

		//缩放/平移/面板对齐后映射变化时由宿主调用：按当前轴映射重算像素位——
		//域内重绘（隐去态重回域内在此恢复可见），越界隐去（旧墨随父域重绘收掉）
		void refresh();

	protected:
		void paintEvent(QPaintEvent* event) override;
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		//当前像素几何（px=overlay 坐标系；返回 false=越界/映射不可用，paintEvent
		//隐去整 widget 防残线——本 widget 无背景自清，静默返回会留上一帧旧墨）
		bool resolveGeometry(double& px, int& yTop, int& yBottom) const;

		double m_x = 0.0;          //游标 X（数据坐标）
		QPointer<QwtPlot> m_top;   //上面板（x 映射源）
		QPointer<QwtPlot> m_lower; //下面板（贯穿下沿；复数重建销毁时自动置空）
	};
}
