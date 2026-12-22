#pragma once
namespace MxMotionExt {
// 依据已保存的刚体位姿、柔性网格和初始装配几何，沿当前视向适应运动范围。
// -1 整机，-2 全部柔性线缆，非负数为线缆编号。
bool fitMotionRange(int scenario,int cableId=-1);
// 练习目录可指定首次打开时的视向。普通工程和用户已经调整的视图不受影响。
bool fitExerciseGeometry(double x,double y,double z);
// 仅适用于刚载入、未经移动的装配几何。
bool fitLoadedGeometry();
}
