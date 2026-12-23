#pragma once
#include <QMap>
#include <QString>

namespace MxMotionUi {
    inline const QMap<QString,QPair<QString,QString>>& resultDomainNames()
    {
        static const QMap<QString,QPair<QString,QString>> names{
            {"actions",{"actions","时序动作"}},
            {"plantOutputs",{"control","系统输出"}},
            {"coordinateCouplings",{"joints","行程关联"}},
            {"distanceConstraints",{"joints","定长约束"}},
            {"markerLoads",{"forces","标记载荷"}},
            {"matrixFields",{"forces","矩阵场力"}},
            {QStringLiteral("bodies"),              {QStringLiteral("bodies"),       QStringLiteral("运动体")}},
            {QStringLiteral("joints"),              {QStringLiteral("joints"),       QStringLiteral("运动副")}},
            {QStringLiteral("couplings"),           {QStringLiteral("joints"),       QStringLiteral("耦合副")}},
            {QStringLiteral("drives"),              {QStringLiteral("drives"),       QStringLiteral("驱动")}},
            {QStringLiteral("bodyDrives"),          {QStringLiteral("drives"),       QStringLiteral("运动体驱动")}},
            {QStringLiteral("springs"),             {QStringLiteral("springs"),      QStringLiteral("弹簧")}},
            {QStringLiteral("tensionCables"),       {QStringLiteral("springs"),      QStringLiteral("只拉绳索")}},
            {QStringLiteral("flexibleCables"),      {QStringLiteral("springs"),      QStringLiteral("柔性线缆")}},
            {QStringLiteral("aircraftStruts"),     {QStringLiteral("springs"),      QStringLiteral("油气支柱")}},
            {QStringLiteral("pulleyCables"),        {QStringLiteral("springs"),      QStringLiteral("滑轮拉索")}},
            {QStringLiteral("softStops"),           {QStringLiteral("springs"),      QStringLiteral("单向软限位")}},
            {QStringLiteral("vectorForces"),        {QStringLiteral("forces"),       QStringLiteral("力元")}},
            {QStringLiteral("scalarForces"),        {QStringLiteral("forces"),       QStringLiteral("单向力")}},
            {QStringLiteral("scalarTorques"),       {QStringLiteral("forces"),       QStringLiteral("单向力矩")}},
            {QStringLiteral("threePointForces"),    {QStringLiteral("forces"),       QStringLiteral("三点力")}},
            {QStringLiteral("threePointTorques"),   {QStringLiteral("forces"),       QStringLiteral("三点力矩")}},
            {QStringLiteral("contacts"),            {QStringLiteral("contacts"),     QStringLiteral("接触对")}},
            {QStringLiteral("autoFlexBodies"),      {QStringLiteral("flex"),         QStringLiteral("自动柔性体")}},
            {QStringLiteral("importedMnfBodies"),   {QStringLiteral("flex"),         QStringLiteral("模态柔性体")}},
            {QStringLiteral("markers"),             {QStringLiteral("markers"),      QStringLiteral("标记点")}},
            {QStringLiteral("sensors"),             {QStringLiteral("control"),      QStringLiteral("传感器")}},
            {QStringLiteral("controllers"),         {QStringLiteral("control"),      QStringLiteral("PID控制器")}},
            {QStringLiteral("controlInputs"),       {QStringLiteral("control"),      QStringLiteral("控制输入")}},
            {QStringLiteral("hydraulicCylinders"),  {QStringLiteral("multiphysics"), QStringLiteral("液压缸")}},
            {QStringLiteral("hydraulicMotors"),     {QStringLiteral("multiphysics"), QStringLiteral("液压马达")}},
            {QStringLiteral("hydraulicNodes"),      {QStringLiteral("multiphysics"), QStringLiteral("液压节点")}},
            {QStringLiteral("hydraulicComponents"), {QStringLiteral("multiphysics"), QStringLiteral("液压元件")}},
            {QStringLiteral("electricMotors"),      {QStringLiteral("multiphysics"), QStringLiteral("伺服电机")}},
            {QStringLiteral("inverters"),           {QStringLiteral("multiphysics"), QStringLiteral("伺服逆变器")}},
            {QStringLiteral("powerSupplies"),       {QStringLiteral("multiphysics"), QStringLiteral("直流电源")}},
            {QStringLiteral("ehaActuators"),        {QStringLiteral("multiphysics"), QStringLiteral("电液EHA")}},
            {QStringLiteral("emaActuators"),        {QStringLiteral("multiphysics"), QStringLiteral("机电EMA")}}
        };
        return names;
    }
    inline const QMap<QString,QString>& resultVariableNames()
    {
        static const QMap<QString,QString> names{
            {"Stroke","实际行程"},{"StrokeChange","相对初始伸出量"},{"AxisDisplacement","沿副轴位移"},
            {"AxisVelocity","沿副轴速度"},{"AxisForce","沿副轴推力"},{"MomentCM","对质心力矩"},
            {"Value","输出值"},{"SensorValue","测量值"},{"SignedForce","有符号载荷"},{"ForceI","作用端力"},{"ForceJ","反作用端力"},
            {"TorqueI","作用端力矩"},{"TorqueJ","反作用端力矩"},{"PointI","作用点"},{"PointJ","反作用点"},
            {"Rate","速度"},{"CoordinateAcceleration","加速度"},{"ImposedAcc","给定加速度"},{"ImposedSpeed","给定速度"},
            {"FrictionForceZ","动作体摩擦力 · J+Z"},{"FrictionTorqueZ","动作体摩擦力矩 · J+Z"},
            {"RadialLoad","径向载荷 · J XY"},
            {"Power","功率"},{"ElasticEnergy","弹性势能"},{"FrictionTorque","摩擦力矩"},{"ActionState","动作状态"},
            {QStringLiteral("Position"),            QStringLiteral("质心位置")},
            {QStringLiteral("Displacement"),        QStringLiteral("质心位移")},
            {QStringLiteral("Rotation"),            QStringLiteral("姿态欧拉角")},
            {QStringLiteral("Velocity"),            QStringLiteral("线速度")},
            {QStringLiteral("Acceleration"),        QStringLiteral("线加速度")},
            {QStringLiteral("AngularVelocity"),     QStringLiteral("角速度")},
            {QStringLiteral("AngularAcceleration"), QStringLiteral("角加速度")},
            {QStringLiteral("Coordinate"),          QStringLiteral("广义位移/转角")},
            {QStringLiteral("Speed"),               QStringLiteral("广义速度")},
            {QStringLiteral("ReactionForce"),       QStringLiteral("全局系基本体反力")},
            {QStringLiteral("ReactionTorque"),      QStringLiteral("全局系基本体反力矩")},
            {QStringLiteral("JointReactionForce"),  QStringLiteral("副参考系动作体反力")},
            {QStringLiteral("JointReactionTorque"), QStringLiteral("副参考系动作体反力矩")},
            {QStringLiteral("ActuationForce"),      QStringLiteral("驱动力")},
            {QStringLiteral("ActuationTorque"),     QStringLiteral("驱动力矩")},
            {QStringLiteral("ImposedValue"),        QStringLiteral("给定驱动量")},
            {QStringLiteral("SpringForce"),         QStringLiteral("弹簧恢复力")},
            {QStringLiteral("Deformation"),         QStringLiteral("变形量")},
            {QStringLiteral("Magnitude"),           QStringLiteral("力元幅值")},
            {QStringLiteral("Engaged"),             QStringLiteral("限位接触标志")},
            {QStringLiteral("Penetration"), QStringLiteral("最大压入深度")},
            {QStringLiteral("ContactForce"), QStringLiteral("动作体接触合力")},
            {QStringLiteral("TangentForce"), QStringLiteral("动作体摩擦合力")},
            {QStringLiteral("ActivePoints"), QStringLiteral("有效接触点数")},
            {QStringLiteral("ContactPoint"), QStringLiteral("最深接触点坐标")},
            {QStringLiteral("ContactNormal"), QStringLiteral("最深点法向")},
            {QStringLiteral("ContactDisplacementA"), QStringLiteral("最深点模态位移 · 动作体")},
            {QStringLiteral("ContactDisplacementB"), QStringLiteral("最深点模态位移 · 基本体")},
            {QStringLiteral("SlipSpeed"), QStringLiteral("最深点滑移速度")},
            {QStringLiteral("ContactLossPower"), QStringLiteral("接触耗散功率")},
            {QStringLiteral("ContactPower"), QStringLiteral("两侧接触总功率")},
            {QStringLiteral("ContactElasticEnergy"), QStringLiteral("接触弹性势能")},
            {QStringLiteral("NormalForce"),         QStringLiteral("接触法向力")},
            {QStringLiteral("FrictionForce"),       QStringLiteral("接触切向摩擦力")},
            {QStringLiteral("Pressure"),            QStringLiteral("腔室压力")},
            {QStringLiteral("FlowRate"),            QStringLiteral("体积流量")},
            {QStringLiteral("CylinderForce"),       QStringLiteral("液压缸推力")},
            {QStringLiteral("Target"),              QStringLiteral("设定目标")},
            {QStringLiteral("Feedback"),            QStringLiteral("测量反馈")},
            {QStringLiteral("Error"),               QStringLiteral("控制跟踪误差")},
            {QStringLiteral("Output"),              QStringLiteral("控制输出")},
            {QStringLiteral("ForceState"),           QStringLiteral("反馈力状态")},
            {QStringLiteral("ForceStateRate"),       QStringLiteral("反馈力变化率")},
            {QStringLiteral("StateLength"),          QStringLiteral("状态长度")},
            {QStringLiteral("StateRate"),            QStringLiteral("状态变化率")},
            {QStringLiteral("KineticEnergy"),       QStringLiteral("总动能")},
            {QStringLiteral("PotentialEnergy"),     QStringLiteral("重力势能变化")},
            {QStringLiteral("CableContactForce"),    QStringLiteral("线缆接触合力")},
            {QStringLiteral("CableContactNormal"),   QStringLiteral("接触法向力总和")},
            {QStringLiteral("CableContactFriction"), QStringLiteral("接触摩擦力总和")},
            {QStringLiteral("CableContactDepth"),    QStringLiteral("最大接触压入量")},
            {QStringLiteral("CableTotalDepth"),      QStringLiteral("接触压入量总和")},
            {QStringLiteral("CableContactLoss"),     QStringLiteral("接触耗散功率")},
            {QStringLiteral("CableContactCount"),    QStringLiteral("接触点数")},
            {QStringLiteral("CableLengthRate"),     QStringLiteral("绳长变化率")},
            {QStringLiteral("CableElasticEnergy"),  QStringLiteral("拉索弹性势能")},
            {QStringLiteral("CableFreeLength"),     QStringLiteral("当前自由长度")},
            {QStringLiteral("CablePayout"),         QStringLiteral("累计放绳量")},
            {QStringLiteral("CablePayoutRate"),     QStringLiteral("放绳速度")},
            {QStringLiteral("CableExtensionRate"),  QStringLiteral("伸长速度")},
            {QStringLiteral("WinchPower"),          QStringLiteral("卷筒输入功率")},
            {QStringLiteral("CablePayoutI"),        QStringLiteral("首端放绳量")},
            {QStringLiteral("CablePayoutJ"),        QStringLiteral("末端放绳量")},
            {QStringLiteral("CablePayoutRateI"),    QStringLiteral("首端放绳速度")},
            {QStringLiteral("CablePayoutRateJ"),    QStringLiteral("末端放绳速度")},
            {QStringLiteral("WinchPowerI"),         QStringLiteral("首端卷筒输入功率")},
            {QStringLiteral("WinchPowerJ"),         QStringLiteral("末端卷筒输入功率")},
            {QStringLiteral("CableDampingLoss"),    QStringLiteral("拉索阻尼耗散功率")},
            {QStringLiteral("OuterDiameter"),      QStringLiteral("线缆外径")},
            {QStringLiteral("SectionDiagonal"),    QStringLiteral("截面对角线")},
        {QStringLiteral("InspectionDiameter"), QStringLiteral("检查外径")},
        {QStringLiteral("VisualDiameter"),     QStringLiteral("显示直径")},
            {QStringLiteral("CenterlineLength"),   QStringLiteral("中心线长度")},
            {QStringLiteral("ReferenceLength"),    QStringLiteral("无应力原长")},
            {QStringLiteral("InstalledLength"),    QStringLiteral("安装中心线长")},
            {QStringLiteral("PeakCurvature"),     QStringLiteral("最大曲率")},
            {QStringLiteral("MinBendRadius"),     QStringLiteral("最小弯曲半径")},
            {QStringLiteral("BendStation"),       QStringLiteral("最弯位置弧长")},
            {QStringLiteral("BendPoint"),         QStringLiteral("最弯位置坐标")},
            {QStringLiteral("MinBendLimit"),      QStringLiteral("允许最小半径")},
            {QStringLiteral("BendUtilization"),   QStringLiteral("弯曲比")},
            {QStringLiteral("MaxTension"),          QStringLiteral("最大张力")},
            {QStringLiteral("MinTension"),          QStringLiteral("最小张力")},
            {QStringLiteral("MaxTorsionalMoment"),  QStringLiteral("最大扭矩幅值")},
            {QStringLiteral("MaxBendingMoment"),    QStringLiteral("最大弯矩")},
            {QStringLiteral("MaxNominalStress"),    QStringLiteral("最大名义拉应力")},
            {QStringLiteral("MaxEquivalentStress"), QStringLiteral("最大等效应力")},
            {QStringLiteral("EndTensionI"),         QStringLiteral("首端轴力")},
            {QStringLiteral("EndTensionJ"),         QStringLiteral("尾端轴力")},
            {QStringLiteral("ClampPointI"),         QStringLiteral("首端夹具位置")},
            {QStringLiteral("ClampPointJ"),         QStringLiteral("尾端夹具位置")},
            {QStringLiteral("AnchorPointI"),        QStringLiteral("首端锚点位置")},
            {QStringLiteral("AnchorPointJ"),        QStringLiteral("尾端锚点位置")},
            {QStringLiteral("BranchTarget"),             QStringLiteral("分支所接主线编号")},
            {QStringLiteral("BranchNode"),               QStringLiteral("分支所接主线节点")},
            {QStringLiteral("BranchPoint"),              QStringLiteral("支线端点位置")},
            {QStringLiteral("BranchOrigin"),             QStringLiteral("主线分支点位置")},
            {QStringLiteral("BranchForce"),              QStringLiteral("分支传给主线的力")},
            {QStringLiteral("BranchMoment"),             QStringLiteral("分支传给主线的力矩")},
            {QStringLiteral("BranchError"),              QStringLiteral("分支共点误差")},
            {QStringLiteral("BranchPower"),              QStringLiteral("分支主线侧功率")},
            {QStringLiteral("BranchCablePower"),         QStringLiteral("分支支线侧功率")},
            {QStringLiteral("ClampForceI"),         QStringLiteral("首端夹具受力")},
            {QStringLiteral("ClampTorqueI"),        QStringLiteral("首端夹具力矩")},
            {QStringLiteral("ClampForceJ"),         QStringLiteral("尾端夹具受力")},
            {QStringLiteral("ClampTorqueJ"),        QStringLiteral("尾端夹具力矩")},
            {QStringLiteral("TotalLength"),         QStringLiteral("绕线总长")},
            {QStringLiteral("Extension"),           QStringLiteral("弹性伸长量")},
            {QStringLiteral("AnchorForceI"),        QStringLiteral("首端锚点拉力")},
            {QStringLiteral("AnchorForceJ"),        QStringLiteral("尾端锚点拉力")}
        };
        return names;
    }

    // 运动学分量名与来源共同确定测点。界面、标注及表头共用名称，持久化仍用原通道键。
    inline QString kinematicLabel(const QString& source,const QString& variable)
    {
        const bool joint=source=="joints" || source=="couplings";
        if(!joint && source!="bodies" && source!="markers" && source!="drives" && source!="bodyDrives")
            return {};
        const bool onJ=joint && variable.endsWith('J');
        const auto key=onJ?variable.left(variable.size()-1):variable;
        static const QMap<QString,QString> quantities{
            {"Position","位置"},{"Displacement","位移"},{"Velocity","线速度"},
            {"Acceleration","线加速度"},{"Rotation","姿态欧拉角"},
            {"AngularVelocity","角速度"},{"AngularAcceleration","角加速度"}};
        const auto it=quantities.constFind(key);
        if(it==quantities.cend())return {};
        if(joint)return (onJ?QStringLiteral("J 端"):QStringLiteral("I 端"))+it.value();
        if(key=="Position" || key=="Displacement"){
            if(source=="bodies")return "质心"+it.value();
            if(source=="markers")return "标记点"+it.value();
            return "驱动点"+it.value();
        }
        return it.value();
    }

    inline QString cableResultLabel(const QString& source, const QString& variable)
    {
        if (source != QLatin1String("pulleyCables") && source != QLatin1String("flexibleCables"))
            return {};
        if (source == QLatin1String("flexibleCables")) {
            if (variable == QLatin1String("MaxTension")) return QStringLiteral("最大轴力");
            if (variable == QLatin1String("MinTension")) return QStringLiteral("最小轴力");
        }
        const int suffix = variable.lastIndexOf('_');
        if (suffix < 1)
            return resultVariableNames().value(variable);
        bool parsed = false;
        const int number = variable.mid(suffix + 1).toInt(&parsed);
        if (!parsed || number < 1)
            return {};
        const auto key = variable.left(suffix);
        if (key == QLatin1String("GuideTarget"))    return QStringLiteral("夹具 %1 支承编号").arg(number);
        if (key == QLatin1String("GuideNode"))      return QStringLiteral("夹具 %1 夹持节点").arg(number);
        if (key == QLatin1String("GuidePoint"))     return QStringLiteral("夹具 %1 夹持点位置").arg(number);
        if (key == QLatin1String("GuideOrigin"))    return QStringLiteral("夹具 %1 支承原点位置").arg(number);
        if (key == QLatin1String("GuideForce"))     return QStringLiteral("夹具 %1 支承受力").arg(number);
        if (key == QLatin1String("GuideMoment"))    return QStringLiteral("夹具 %1 支承原点力矩").arg(number);
        if (key == QLatin1String("GuidePower"))     return QStringLiteral("夹具 %1 支承侧功率").arg(number);
        if (key == QLatin1String("GuideCablePower"))return QStringLiteral("夹具 %1 线缆侧功率").arg(number);
        if (key == QLatin1String("GuideError"))     return QStringLiteral("夹具 %1 位置偏差").arg(number);
        if (key == QLatin1String("GuideAxis"))      return QStringLiteral("夹具 %1 导向轴方向").arg(number);
        if (key == QLatin1String("GuideTravel"))    return QStringLiteral("夹具 %1 轴向滑程").arg(number);
        if (key == QLatin1String("GuideSpeed"))     return QStringLiteral("夹具 %1 滑动速度").arg(number);
        if (key == QLatin1String("PairTarget"))     return QStringLiteral("接触对 %1 配对线编号").arg(number);
        if (key == QLatin1String("PairGap"))        return QStringLiteral("接触对 %1 最小净距").arg(number);
        if (key == QLatin1String("PairPoint"))      return QStringLiteral("接触对 %1 最近表面中点").arg(number);
        if (key == QLatin1String("PairDepth"))      return QStringLiteral("接触对 %1 最大压入量").arg(number);
        if (key == QLatin1String("PairNormal"))     return QStringLiteral("接触对 %1 法向载荷").arg(number);
        if (key == QLatin1String("PairFriction"))   return QStringLiteral("接触对 %1 摩擦力大小之和").arg(number);
        if (key == QLatin1String("PairForce"))      return QStringLiteral("接触对 %1 本侧合力").arg(number);
        if (key == QLatin1String("PairOtherForce")) return QStringLiteral("接触对 %1 对侧合力").arg(number);
        if (key == QLatin1String("PairLoss"))       return QStringLiteral("接触对 %1 耗散功率").arg(number);
        if (key == QLatin1String("PairEnergy"))     return QStringLiteral("接触对 %1 弹性势能").arg(number);
        if (key == QLatin1String("PairCount"))      return QStringLiteral("接触对 %1 接触点数").arg(number);
        if (key == QLatin1String("PairSegmentA"))   return QStringLiteral("接触对 %1 本侧最近段").arg(number);
        if (key == QLatin1String("PairSegmentB"))   return QStringLiteral("接触对 %1 对侧最近段").arg(number);
        if (key == QLatin1String("SpanTension"))    return QStringLiteral("第 %1 跨张力").arg(number);
        if (key == QLatin1String("PulleyCenter"))   return QStringLiteral("滑轮 %1 中心位置").arg(number);
        if (key == QLatin1String("ClampPoint"))     return QStringLiteral("路径点 %1 夹具位置").arg(number);
    if (key == QLatin1String("MaterialStation")) return QStringLiteral("路径点 %1 材料位置").arg(number);
        if (key == QLatin1String("PulleyReaction")) return QStringLiteral("滑轮 %1 受力").arg(number);
        if (key == QLatin1String("PulleyMoment")) return QStringLiteral("滑轮 %1 中心力矩").arg(number);
        if (key == QLatin1String("PulleyEntry"))  return QStringLiteral("滑轮 %1 入绳偏角").arg(number);
        if (key == QLatin1String("PulleyExit"))   return QStringLiteral("滑轮 %1 出绳偏角").arg(number);
        if (key == QLatin1String("WrapAngle"))     return QStringLiteral("滑轮 %1 包角").arg(number);
        if (key == QLatin1String("PulleySlip"))    return QStringLiteral("滑轮 %1 相对滑动速度").arg(number);
        if (key == QLatin1String("PulleyLoss"))    return QStringLiteral("滑轮 %1 摩擦耗散功率").arg(number);
        if (key == QLatin1String("ClampForce"))    return QStringLiteral("路径点 %1 夹具受力").arg(number);
        if (key == QLatin1String("ClampTorque"))   return QStringLiteral("路径点 %1 夹具力矩").arg(number);
        return {};
    }

    inline QString resultVariableLabel(const QString& source,const QString& variable)
    {
        if (source=="coordinateCouplings") {
            if (variable=="PowerSum") return QStringLiteral("各端功率之和");
            const auto row=QStringLiteral("第 %1 副").arg(variable.right(1));
            if (variable.startsWith("Travel")) return row+"行程或转角";
            if (variable.startsWith("Rate")) return row+"速度或角速度";
            if (variable.startsWith("Effort")) return row+"传递力或力矩";
            if (variable.startsWith("Power")) return row+"传递功率";
        }
        if (source=="drives") {
            // 运动副驱动的位姿来自基本端框架，速度差和加速度差来自两体质心。
            if (variable=="Position") return "基本端驱动点位置";
            if (variable=="Displacement") return "基本端驱动点位移";
            if (variable=="Rotation") return "基本端驱动系姿态";
            if (variable=="Velocity") return "质心速度差";
            if (variable=="Acceleration") return "质心加速度差";
            if (variable=="AngularVelocity") return "角速度差";
            if (variable=="AngularAcceleration") return "角加速度差";
            if (variable=="Coordinate") return "实际位移或转角";
            if (variable=="Rate") return "实际速度";
            if (variable=="CoordinateAcceleration") return "实际加速度";
            if (variable=="ActuationForce") return "基本端驱动力";
            if (variable=="ActuationTorque") return "基本端驱动力矩";
            if (variable=="ReactionForce") return "基本端约束反力";
            if (variable=="ReactionTorque") return "基本端约束反力矩";
            if (variable=="MechanicalPower") return "机械输出功率";
            if (variable=="EffortApplied") return "实际施加值";
            if (variable=="EffortCommand") return "力或力矩指令";
            if (variable=="EffortLimited") return "限幅状态";
        }
        const auto cable = cableResultLabel(source, variable);
        if (!cable.isEmpty())
            return cable;
        const auto title=kinematicLabel(source,variable);
        return title.isEmpty()?resultVariableNames().value(variable,variable):title;
    }
}
