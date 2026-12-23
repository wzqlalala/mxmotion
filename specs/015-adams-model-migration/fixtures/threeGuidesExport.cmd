! CMD Version:2
defaults units  &
   length = mm  &
   angle = deg  &
   force = newton  &
   mass = kg  &
   time = sec
defaults units  &
   coordinate_system_type = cartesian  &
   orientation_type = body313
defaults attributes  &
   inheritance = bottom_up  &
   icon_visibility = on  &
   grid_visibility = off  &
   size_of_icons = 50.0  &
   spacing_for_grid = 1000.0
plugin load  &
   plugin_name = .MDI.plugins.amachinery
model create  &
   model_name = hoist
view erase
defaults model  &
   part_name = ground
defaults coordinate_system  &
   default_coordinate_system = .hoist.ground
marker create  &
   marker_name = .hoist.ground.terminal  &
   adams_id = 23  &
   location = 0.0, -400.0, -20.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .hoist.ground.mount1  &
   adams_id = 24  &
   location = -200.0, -450.0, -20.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .hoist.ground.mount2  &
   adams_id = 25  &
   location = 100.0, -350.0, -20.0  &
   orientation = 0.0d, 180.0d, 0.0d
marker create  &
   marker_name = .hoist.ground.mount3  &
   adams_id = 26  &
   location = 300.0, -250.0, -20.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .hoist.ground._hoistLine_origin_  &
   adams_id = 27  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker attributes  &
   marker_name = .hoist.ground._hoistLine_origin_  &
   visibility = off  &
   name_visibility = off
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_1  &
   adams_id = 1
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_2  &
   adams_id = 2
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_3  &
   adams_id = 3
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_4  &
   adams_id = 4
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_5  &
   adams_id = 5
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_6  &
   adams_id = 6
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_7  &
   adams_id = 7
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_8  &
   adams_id = 8
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_10  &
   adams_id = 10
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_11  &
   adams_id = 11
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_14  &
   adams_id = 14
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_15  &
   adams_id = 15
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_18  &
   adams_id = 18
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_19  &
   adams_id = 19
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_21  &
   adams_id = 21
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_22  &
   adams_id = 22
defaults coordinate_system  &
   default_coordinate_system = .hoist.ground
part create rigid_body name_and_position  &
   part_name = .hoist.carriage  &
   adams_id = 2  &
   location = 500.0, -200.0, -20.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .hoist.carriage
marker create  &
   marker_name = .hoist.carriage.cm  &
   adams_id = 28  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .hoist.carriage  &
   mass = 20.0  &
   center_of_mass_marker = .hoist.carriage.cm  &
   ixx = 1000.0  &
   iyy = 1000.0  &
   izz = 1000.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
defaults coordinate_system  &
   default_coordinate_system = .hoist.ground
undo begin_block suppress = yes
ude create instance  &
   instance_name = .hoist.hoistLine  &
   definition_name = .amachinery.udes.cable_sys  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0, 0.0, 0.0
ude create instance  &
   instance_name = .hoist.fixed  &
   definition_name = .amachinery.udes.cable_anchor  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0, 0.0, 0.0
ude create instance  &
   instance_name = .hoist.load  &
   definition_name = .amachinery.udes.cable_anchor  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0, 0.0, 0.0
ude create instance  &
   instance_name = .hoist.groove  &
   definition_name = .amachinery.udes.cable_pulley_props  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0, 0.0, 0.0
ude create instance  &
   instance_name = .hoist.guide1  &
   definition_name = .amachinery.udes.cable_pulley  &
   location = -200.0, -450.0, -20.0  &
   orientation = 0.0, 0.0, 0.0
ude create instance  &
   instance_name = .hoist.guide2  &
   definition_name = .amachinery.udes.cable_pulley  &
   location = 100.0, -350.0, -20.0  &
   orientation = 0.0, 180.0, 0.0
ude create instance  &
   instance_name = .hoist.guide3  &
   definition_name = .amachinery.udes.cable_pulley  &
   location = 300.0, -250.0, -20.0  &
   orientation = 0.0, 0.0, 0.0
ude create instance  &
   instance_name = .hoist.line  &
   definition_name = .amachinery.udes.cable_cable  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0, 0.0, 0.0
variable modify  &
   variable_name = .hoist.fixed.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.fixed.ref_marker  &
   object_value = .hoist.ground.terminal
variable modify  &
   variable_name = .hoist.fixed.length  &
   object_value = (NONE)
ude modify instance  &
   instance_name = .hoist.fixed
variable modify  &
   variable_name = .hoist.load.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.load.ref_marker  &
   object_value = .hoist.carriage.cm
variable modify  &
   variable_name = .hoist.load.length  &
   object_value = (NONE)
ude modify instance  &
   instance_name = .hoist.load
variable modify  &
   variable_name = .hoist.groove.width  &
   real_value = 20.0
variable modify  &
   variable_name = .hoist.groove.depth  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.groove.radius  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.groove.angle  &
   real_value = 40.0
variable modify  &
   variable_name = .hoist.groove.hertz_K  &
   real_value = 1.0E+04
variable modify  &
   variable_name = .hoist.groove.hertz_E  &
   real_value = 1.0
variable modify  &
   variable_name = .hoist.groove.hertz_Cm  &
   real_value = 0.1
variable modify  &
   variable_name = .hoist.groove.friction_Mu  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.groove.friction_Vt  &
   real_value = 20.0
variable modify  &
   variable_name = .hoist.groove.system  &
   object_value = .hoist.hoistLine
ude modify instance  &
   instance_name = .hoist.groove
variable modify  &
   variable_name = .hoist.guide1.connection  &
   string_value = "revolute"
variable modify  &
   variable_name = .hoist.guide1.depth  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.guide1.width  &
   real_value = 20.0
variable modify  &
   variable_name = .hoist.guide1.radius  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.guide1.angle  &
   real_value = 40.0
variable modify  &
   variable_name = .hoist.guide1.diameter  &
   real_value = 100.0
variable modify  &
   variable_name = .hoist.guide1.axis_rotation  &
   real_value =   &
      0.0,  &
      0.0,  &
      0.0
variable modify  &
   variable_name = .hoist.guide1.angle_x_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide1.angle_y_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide1.inertia  &
   string_value = "geometry"
variable modify  &
   variable_name = .hoist.guide1.density  &
   real_value = 7.8E-06
variable modify  &
   variable_name = .hoist.guide1.mass  &
   real_value = 0.4386690706
variable modify  &
   variable_name = .hoist.guide1.ixx  &
   real_value = 818.0480425584
variable modify  &
   variable_name = .hoist.guide1.iyy  &
   real_value = 427.0006766492
variable modify  &
   variable_name = .hoist.guide1.izz  &
   real_value = 425.139598249
variable modify  &
   variable_name = .hoist.guide1.ixy  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide1.iyz  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide1.izx  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide1.lmem  &
   real_value =   &
      -200.0,  &
      -450.0,  &
      -20.0
variable modify  &
   variable_name = .hoist.guide1.omem  &
   real_value =   &
      0.0,  &
      0.0,  &
      0.0
variable modify  &
   variable_name = .hoist.guide1.flip  &
   string_value = "off"
variable modify  &
   variable_name = .hoist.guide1.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.guide1.ref_marker  &
   object_value = .hoist.ground.mount1
variable modify  &
   variable_name = .hoist.guide1.properties  &
   object_value = .hoist.groove
ude modify instance  &
   instance_name = .hoist.guide1
variable modify  &
   variable_name = .hoist.guide2.connection  &
   string_value = "revolute"
variable modify  &
   variable_name = .hoist.guide2.depth  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.guide2.width  &
   real_value = 20.0
variable modify  &
   variable_name = .hoist.guide2.radius  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.guide2.angle  &
   real_value = 40.0
variable modify  &
   variable_name = .hoist.guide2.diameter  &
   real_value = 100.0
variable modify  &
   variable_name = .hoist.guide2.axis_rotation  &
   real_value =   &
      0.0,  &
      0.0,  &
      0.0
variable modify  &
   variable_name = .hoist.guide2.angle_x_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide2.angle_y_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide2.inertia  &
   string_value = "geometry"
variable modify  &
   variable_name = .hoist.guide2.density  &
   real_value = 7.8E-06
variable modify  &
   variable_name = .hoist.guide2.mass  &
   real_value = 0.4386690706
variable modify  &
   variable_name = .hoist.guide2.ixx  &
   real_value = 818.0480425584
variable modify  &
   variable_name = .hoist.guide2.iyy  &
   real_value = 427.0006766492
variable modify  &
   variable_name = .hoist.guide2.izz  &
   real_value = 425.139598249
variable modify  &
   variable_name = .hoist.guide2.ixy  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide2.iyz  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide2.izx  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide2.lmem  &
   real_value =   &
      100.0,  &
      -350.0,  &
      -20.0
variable modify  &
   variable_name = .hoist.guide2.omem  &
   real_value =   &
      0.0,  &
      180.0,  &
      0.0
variable modify  &
   variable_name = .hoist.guide2.flip  &
   string_value = "on"
variable modify  &
   variable_name = .hoist.guide2.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.guide2.ref_marker  &
   object_value = .hoist.ground.mount2
variable modify  &
   variable_name = .hoist.guide2.properties  &
   object_value = .hoist.groove
ude modify instance  &
   instance_name = .hoist.guide2
variable modify  &
   variable_name = .hoist.guide3.connection  &
   string_value = "revolute"
variable modify  &
   variable_name = .hoist.guide3.depth  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.guide3.width  &
   real_value = 20.0
variable modify  &
   variable_name = .hoist.guide3.radius  &
   real_value = 5.0
variable modify  &
   variable_name = .hoist.guide3.angle  &
   real_value = 40.0
variable modify  &
   variable_name = .hoist.guide3.diameter  &
   real_value = 100.0
variable modify  &
   variable_name = .hoist.guide3.axis_rotation  &
   real_value =   &
      0.0,  &
      0.0,  &
      0.0
variable modify  &
   variable_name = .hoist.guide3.angle_x_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide3.angle_y_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide3.inertia  &
   string_value = "geometry"
variable modify  &
   variable_name = .hoist.guide3.density  &
   real_value = 7.8E-06
variable modify  &
   variable_name = .hoist.guide3.mass  &
   real_value = 0.4386690706
variable modify  &
   variable_name = .hoist.guide3.ixx  &
   real_value = 818.0480425584
variable modify  &
   variable_name = .hoist.guide3.iyy  &
   real_value = 427.0006766492
variable modify  &
   variable_name = .hoist.guide3.izz  &
   real_value = 425.139598249
variable modify  &
   variable_name = .hoist.guide3.ixy  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide3.iyz  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide3.izx  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.guide3.lmem  &
   real_value =   &
      300.0,  &
      -250.0,  &
      -20.0
variable modify  &
   variable_name = .hoist.guide3.omem  &
   real_value =   &
      0.0,  &
      0.0,  &
      0.0
variable modify  &
   variable_name = .hoist.guide3.flip  &
   string_value = "off"
variable modify  &
   variable_name = .hoist.guide3.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.guide3.ref_marker  &
   object_value = .hoist.ground.mount3
variable modify  &
   variable_name = .hoist.guide3.properties  &
   object_value = .hoist.groove
ude modify instance  &
   instance_name = .hoist.guide3
variable modify  &
   variable_name = .hoist.line.diameter  &
   real_value = 3.0
variable modify  &
   variable_name = .hoist.line.density  &
   real_value = 1.0E-06
variable modify  &
   variable_name = .hoist.line.young  &
   real_value = 1.0E+05
variable modify  &
   variable_name = .hoist.line.rKx  &
   real_value = 1.0
variable modify  &
   variable_name = .hoist.line.rKb  &
   real_value = 1.0E-04
variable modify  &
   variable_name = .hoist.line.rKt  &
   real_value = 1.0E-03
variable modify  &
   variable_name = .hoist.line.damping  &
   real_value = 1.0E-08
variable modify  &
   variable_name = .hoist.line.velocity  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.line.preload  &
   real_value = 100.0
variable modify  &
   variable_name = .hoist.line.solver  &
   string_value = "auto"
variable modify  &
   variable_name = .hoist.line.formulation  &
   string_value = "simplified"
variable modify  &
   variable_name = .hoist.line.gravity  &
   string_value = "off"
variable modify  &
   variable_name = .hoist.line.inertia  &
   string_value = "off"
variable modify  &
   variable_name = .hoist.line.disengagement  &
   string_value = "on"
variable modify  &
   variable_name = .hoist.line.mesh  &
   real_value = 0.15
variable modify  &
   variable_name = .hoist.line.zone  &
   string_value = "all"
variable modify  &
   variable_name = .hoist.line.delta  &
   real_value = (1m)
variable modify  &
   variable_name = .hoist.line.pulley_results  &
   integer_value =   &
      0,  &
      1,  &
      2,  &
      3,  &
      4,  &
      5,  &
      6
variable modify  &
   variable_name = .hoist.line.span_results  &
   integer_value =   &
      0,  &
      1,  &
      2,  &
      3,  &
      4,  &
      5,  &
      6
variable modify  &
   variable_name = .hoist.line.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.line.begin  &
   object_value = .hoist.fixed
variable modify  &
   variable_name = .hoist.line.track  &
   object_value =   &
      .hoist.guide1,  &
      .hoist.guide2,  &
      .hoist.guide3
variable modify  &
   variable_name = .hoist.line.end  &
   object_value = .hoist.load
ude modify instance  &
   instance_name = .hoist.line
variable modify  &
   variable_name = .hoist.hoistLine.origin  &
   object_value = .hoist.ground.mount1
variable modify  &
   variable_name = .hoist.hoistLine.components  &
   object_value =   &
      .hoist.fixed,  &
      .hoist.load,  &
      .hoist.groove,  &
      .hoist.guide1,  &
      .hoist.guide2,  &
      .hoist.guide3,  &
      .hoist.line
ude modify instance  &
   instance_name = .hoist.hoistLine
undo end_block
executive_control set numerical_integration_parameters  &
   model_name = hoist  &
   hinit_time_step = 1.0E-06  &
   corrector = modified
executive_control set equilibrium_parameters  &
   model_name = hoist  &
   maxit = 100  &
   stability = 0.5  &
   tlimit = 1.5
executive_control set initial_conditions_parameters  &
   model_name = hoist  &
   error = 1.0E-08
ude modify instance  &
   instance_name = .hoist.hoistLine.fixed
ude modify instance  &
   instance_name = .hoist.hoistLine.load
ude modify instance  &
   instance_name = .hoist.hoistLine.groove
ude modify instance  &
   instance_name = .hoist.hoistLine.guide1
ude modify instance  &
   instance_name = .hoist.hoistLine.guide2
ude modify instance  &
   instance_name = .hoist.hoistLine.guide3
ude modify instance  &
   instance_name = .hoist.hoistLine.line
ude modify instance  &
   instance_name = .hoist.hoistLine
defaults coordinate_system  &
   default_coordinate_system = ground
marker modify  &
   marker_name = .hoist.ground._hoistLine_origin_  &
   location =   &
      (LOC_RELATIVE_TO({0, 0, 0}, .hoist.ground))  &
   orientation =   &
      (ORI_RELATIVE_TO({0, 0, 0}, .hoist.ground))
model display  &
   model_name = hoist
