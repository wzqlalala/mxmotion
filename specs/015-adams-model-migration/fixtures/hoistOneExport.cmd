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
   adams_id = 9  &
   location = -24.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .hoist.ground.end_mount  &
   adams_id = 10  &
   location = 0.0, 180.0, 0.0  &
   orientation = 0.0d, 180.0d, 0.0d
marker create  &
   marker_name = .hoist.ground.rail  &
   adams_id = 11  &
   location = 24.0, 0.0, 0.0  &
   orientation = 180.0d, 90.0d, 0.0d
marker create  &
   marker_name = .hoist.ground._hoistLine_origin_  &
   adams_id = 12  &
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
   floating_marker_name = .hoist.ground.FMARKER_4  &
   adams_id = 4
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_5  &
   adams_id = 5
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_7  &
   adams_id = 7
floating_marker create  &
   floating_marker_name = .hoist.ground.FMARKER_8  &
   adams_id = 8
defaults coordinate_system  &
   default_coordinate_system = .hoist.ground
part create rigid_body name_and_position  &
   part_name = .hoist.carriage  &
   adams_id = 2  &
   location = 24.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .hoist.carriage
marker create  &
   marker_name = .hoist.carriage.cm  &
   adams_id = 13  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .hoist.carriage.pin  &
   adams_id = 14  &
   location = 0.0, 0.0, 0.0  &
   orientation = 180.0d, 90.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .hoist.carriage  &
   mass = 200.0  &
   center_of_mass_marker = .hoist.carriage.cm  &
   ixx = 1000.0  &
   iyy = 1000.0  &
   izz = 1000.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
constraint create joint translational  &
   joint_name = .hoist.slide  &
   adams_id = 1  &
   i_marker_name = .hoist.carriage.pin  &
   j_marker_name = .hoist.ground.rail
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
   instance_name = .hoist.idler  &
   definition_name = .amachinery.udes.cable_pulley  &
   location = 0.0, 180.0, 0.0  &
   orientation = 0.0, 180.0, 0.0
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
   real_value = 14.0
variable modify  &
   variable_name = .hoist.groove.depth  &
   real_value = 2.0
variable modify  &
   variable_name = .hoist.groove.radius  &
   real_value = 1.0
variable modify  &
   variable_name = .hoist.groove.angle  &
   real_value = 30.0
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
   variable_name = .hoist.idler.connection  &
   string_value = "revolute"
variable modify  &
   variable_name = .hoist.idler.depth  &
   real_value = 2.0
variable modify  &
   variable_name = .hoist.idler.width  &
   real_value = 14.0
variable modify  &
   variable_name = .hoist.idler.radius  &
   real_value = 1.0
variable modify  &
   variable_name = .hoist.idler.angle  &
   real_value = 30.0
variable modify  &
   variable_name = .hoist.idler.diameter  &
   real_value = 50.0
variable modify  &
   variable_name = .hoist.idler.axis_rotation  &
   real_value =   &
      0.0,  &
      0.0,  &
      0.0
variable modify  &
   variable_name = .hoist.idler.angle_x_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.idler.angle_y_alignment  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.idler.inertia  &
   string_value = "geometry"
variable modify  &
   variable_name = .hoist.idler.density  &
   real_value = 7.8E-06
variable modify  &
   variable_name = .hoist.idler.mass  &
   real_value = 8.8951060208E-02
variable modify  &
   variable_name = .hoist.idler.ixx  &
   real_value = 42.7740766843
variable modify  &
   variable_name = .hoist.idler.iyy  &
   real_value = 22.9569994409
variable modify  &
   variable_name = .hoist.idler.izz  &
   real_value = 22.8755029488
variable modify  &
   variable_name = .hoist.idler.ixy  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.idler.iyz  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.idler.izx  &
   real_value = 0.0
variable modify  &
   variable_name = .hoist.idler.lmem  &
   real_value =   &
      0.0,  &
      180.0,  &
      0.0
variable modify  &
   variable_name = .hoist.idler.omem  &
   real_value =   &
      0.0,  &
      180.0,  &
      0.0
variable modify  &
   variable_name = .hoist.idler.flip  &
   string_value = "on"
variable modify  &
   variable_name = .hoist.idler.system  &
   object_value = .hoist.hoistLine
variable modify  &
   variable_name = .hoist.idler.ref_marker  &
   object_value = .hoist.ground.end_mount
variable modify  &
   variable_name = .hoist.idler.properties  &
   object_value = .hoist.groove
ude modify instance  &
   instance_name = .hoist.idler
variable modify  &
   variable_name = .hoist.line.diameter  &
   real_value = 2.0
variable modify  &
   variable_name = .hoist.line.density  &
   real_value = 7.8E-06
variable modify  &
   variable_name = .hoist.line.young  &
   real_value = 2.0E+05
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
   string_value = "off"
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
   object_value = .hoist.idler
variable modify  &
   variable_name = .hoist.line.end  &
   object_value = .hoist.load
ude modify instance  &
   instance_name = .hoist.line
variable modify  &
   variable_name = .hoist.hoistLine.origin  &
   object_value = .hoist.ground.end_mount
variable modify  &
   variable_name = .hoist.hoistLine.components  &
   object_value =   &
      .hoist.fixed,  &
      .hoist.load,  &
      .hoist.groove,  &
      .hoist.idler,  &
      .hoist.line
ude modify instance  &
   instance_name = .hoist.hoistLine
undo end_block
force create body gravitational  &
   gravity_field_name = gravity  &
   x_component_gravity = 0.0  &
   y_component_gravity = -9806.65  &
   z_component_gravity = 0.0
executive_control set numerical_integration_parameters  &
   model_name = hoist  &
   hinit_time_step = 1.0E-06  &
   corrector = modified
executive_control set equilibrium_parameters  &
   model_name = hoist  &
   maxit = 100  &
   stability = 0.5  &
   tlimit = 1.0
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
   instance_name = .hoist.hoistLine.idler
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
simulation single_run transient model_name=.hoist type=dynamic initial_static=yes end_time=0.01 step_size=0.0001
