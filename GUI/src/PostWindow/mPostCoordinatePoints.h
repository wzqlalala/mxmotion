#pragma once
#pragma execution_character_set("utf-8")

//后处理坐标系"定义点标记"的显示规则（mPostCoordinatePanel 视口里三个定义点的唯一
//口径）：纯函数，仅依赖 Qt 容器，无窗口/渲染依赖，供无头回归
//（tests/PostWindow/tst_mPostCoordinatePoints.cpp）。
//
//定义点＝面板"位置与方向"的三个拾取行，槽位 0=原点、1=轴正向点、2=平面点。
//· 置位 pointSet（bit0/1/2 对应三槽位）：拾取到点、或手输确认过才置位。新建/复位的
//  三点全零是默认值不是定义点，不置位——原点真实落在 (0,0,0) 时只能靠置位区分，
//  不能按"坐标非零"判定；
//· 显示哪些点：原点两种定义方式都显示；轴正向点、平面点只在"三点"方式且已置位时
//  显示（基准轴方式的方向来自方向行，这两点不是定义）；
//· 颜色：轴正向点、平面点取各自确定的那根局部轴的颜色（与三轴符号 RGB 一致）——
//  直角按 坐标系主轴 × 参考平面 档位推导，柱/球固定 主轴=Z、第二轴=X；各点带白描边；
//· 键：coordinate_<id>_p<槽位>（描边同键加 _h；三轴符号键 coordinate_<id> 的延伸，
//  随记录同删）。标记只给当前选中的坐标系画（选中反馈，同屏只亮一系；选中驱动
//  的撤/回画时机在 mPostCoordinatePanel）。

#include <QString>
#include <QVector3D>

namespace PostWindow
{
    namespace mCoordinatePoints
    {
        //定义点槽位（=面板三个拾取行的次序）
        enum Slot { Origin = 0, AxisPoint = 1, PlanePoint = 2 };

        //定义方式（=面板"定义方式"选项索引）
        enum Method { ThreePoints = 0, DatumAxes = 1 };

        inline quint8 slotBit(int slot)
        {
            return static_cast<quint8>(1u << slot);
        }

        //当前应上屏的定义点槽位集合（pointSet 的子集）
        inline quint8 shownSlots(int method, quint8 pointSet)
        {
            return method == ThreePoints ? pointSet : static_cast<quint8>(pointSet & slotBit(Origin));
        }

        //含主轴 mainSlot 的两平面按 XY/XZ/YZ 扫描序，dirIndex 选中那片平面里的另一根轴
        inline int secondAxisSlot(int mainSlot, int dirIndex)
        {
            static const int others[3][2] = { { 1, 2 }, { 0, 2 }, { 0, 1 } };
            return others[qBound(0, mainSlot, 2)][qBound(0, dirIndex, 1)];
        }

        //定义点所确定的局部轴槽（0X/1Y/2Z）：轴正向点=主轴、平面点=第二轴。原点不对应轴，
        //返回 -1
        inline int axisSlotOf(int typeIdx, int mainIndex, int dirIndex, int slot)
        {
            if (slot == AxisPoint)
                return typeIdx == 0 ? qBound(0, mainIndex, 2) : 2;
            if (slot == PlanePoint)
                return typeIdx == 0 ? secondAxisSlot(qBound(0, mainIndex, 2), dirIndex) : 0;
            return -1;
        }

        //局部轴槽 → 轴颜色（0~1；mCommonShapeRender::appendPoint 的颜色按 0~1 直接值收）
        inline QVector3D axisColor(int axisSlot)
        {
            static const QVector3D rgb[3] = { QVector3D(1, 0, 0), QVector3D(0, 1, 0), QVector3D(0, 0, 1) };
            return rgb[qBound(0, axisSlot, 2)];
        }

        //原点不对应任何一根轴，取不与三轴撞色的品红
        inline QVector3D originColor()
        {
            return QVector3D(1.0f, 0.2f, 1.0f);
        }

        //描边色：定义点常落在同色模型面上（默认部件色就是蓝，柱/球的 Z 轴点也是蓝），
        //白描边把点从同色背景上衬出来
        inline QVector3D haloColor()
        {
            return QVector3D(1, 1, 1);
        }

        //定义点标记键（三轴符号键 coordinate_<id> 的延伸）；描边是同键加 _h 的独立点
        inline QString markerKey(int coordinateId, int slot)
        {
            return QString("coordinate_%1_p%2").arg(coordinateId).arg(slot);
        }

        inline QString markerHaloKey(int coordinateId, int slot)
        {
            return QString("coordinate_%1_p%2_h").arg(coordinateId).arg(slot);
        }
    }
}
