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
   model_name = initial
view erase
defaults model  &
   part_name = ground
defaults coordinate_system  &
   default_coordinate_system = .initial.ground
marker create  &
   marker_name = .initial.ground.pin  &
   adams_id = 1  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .initial.ground.base  &
   adams_id = 10  &
   location = 40.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .initial.ground
part create rigid_body name_and_position  &
   part_name = .initial.pointer  &
   adams_id = 2  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .initial.pointer
marker create  &
   marker_name = .initial.pointer.cm  &
   adams_id = 2  &
   location = 10.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .initial.pointer.center  &
   adams_id = 20  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .initial.pointer.tip  &
   adams_id = 21  &
   location = 20.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .initial.pointer  &
   mass = 1.0  &
   center_of_mass_marker = .initial.pointer.cm  &
   ixx = 200.0  &
   iyy = 400.0  &
   izz = 500.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
geometry create shape cylinder  &
   cylinder_name = .initial.pointer.sector  &
   adams_id = 1  &
   center_marker = .initial.pointer.center  &
   angle_extent = 330.0  &
   length = 3.0  &
   radius = 5.0  &
   side_count_for_body = 20  &
   segment_count_for_ends = 20
geometry create shape cylinder  &
   cylinder_name = .initial.pointer.key  &
   adams_id = 2  &
   center_marker = .initial.pointer.center  &
   angle_extent = -30.0  &
   length = 3.0  &
   radius = 5.0  &
   side_count_for_body = 20  &
   segment_count_for_ends = 20
geometry create shape link  &
   link_name = .initial.pointer.arm  &
   i_marker = .initial.pointer.center  &
   j_marker = .initial.pointer.tip  &
   width = 4.0  &
   depth = 3.0
defaults coordinate_system  &
   default_coordinate_system = .initial.ground
part create rigid_body name_and_position  &
   part_name = .initial.slide  &
   adams_id = 3  &
   location = 40.0, 0.0, 3.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .initial.slide
marker create  &
   marker_name = .initial.slide.cm  &
   adams_id = 3  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .initial.slide  &
   mass = 2.0  &
   center_of_mass_marker = .initial.slide.cm  &
   ixx = 200.0  &
   iyy = 250.0  &
   izz = 250.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
geometry create shape cylinder  &
   cylinder_name = .initial.slide.guide  &
   adams_id = 3  &
   center_marker = .initial.slide.cm  &
   angle_extent = 360.0  &
   length = 6.0  &
   radius = 3.0  &
   side_count_for_body = 20  &
   segment_count_for_ends = 20
constraint create joint revolute  &
   joint_name = .initial.pivot  &
   adams_id = 1  &
   i_marker_name = .initial.ground.pin  &
   j_marker_name = .initial.pointer.center  &
   rotational_ic = -30.0d  &
   angular_velocity_ic = -68.7549354157
constraint create joint translational  &
   joint_name = .initial.plunger  &
   adams_id = 2  &
   i_marker_name = .initial.slide.cm  &
   j_marker_name = .initial.ground.base  &
   translational_ic = 11.0  &
   velocity_ic = 32.0
model display  &
   model_name = initial
