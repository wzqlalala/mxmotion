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
model create  &
   model_name = rod
view erase
defaults model  &
   part_name = ground
defaults coordinate_system  &
   default_coordinate_system = .rod.ground
marker create  &
   marker_name = .rod.ground.ref  &
   adams_id = 1  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
floating_marker create  &
   floating_marker_name = .rod.ground.balance  &
   adams_id = 2
defaults coordinate_system  &
   default_coordinate_system = .rod.ground
part create rigid_body name_and_position  &
   part_name = .rod.link  &
   adams_id = 2  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .rod.link
marker create  &
   marker_name = .rod.link.P  &
   adams_id = 3  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .rod.link.cm  &
   adams_id = 4  &
   location = 100.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .rod.link.B  &
   adams_id = 5  &
   location = 200.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .rod.link  &
   mass = 2.0  &
   center_of_mass_marker = .rod.link.cm  &
   ixx = 400.0  &
   iyy = 1.2E+04  &
   izz = 1.2E+04  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
geometry create shape link  &
   link_name = .rod.link.arm  &
   i_marker = .rod.link.P  &
   j_marker = .rod.link.B  &
   width = 20.0  &
   depth = 10.0
force create direct general_force  &
   general_force_name = .rod.air  &
   adams_id = 1  &
   i_marker_name = .rod.link.B  &
   j_floating_marker_name = .rod.ground.balance  &
   ref_marker_name = .rod.ground.ref  &
   x_force_function = ""  &
   y_force_function = ""  &
   z_force_function = ""  &
   x_torque_function = ""  &
   y_torque_function = ""  &
   z_torque_function = ""
force modify direct general_force  &
   general_force_name = .rod.air  &
   x_force_function = "4+100*TIME"  &
   y_force_function = "-2"  &
   z_force_function = "3"  &
   x_torque_function = "3"  &
   y_torque_function = "2"  &
   z_torque_function = "0.5"
model display  &
   model_name = rod
