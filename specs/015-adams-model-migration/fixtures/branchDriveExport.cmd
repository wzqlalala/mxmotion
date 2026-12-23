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
   model_name = transmission
view erase
defaults model  &
   part_name = ground
defaults coordinate_system  &
   default_coordinate_system = .transmission.ground
marker create  &
   marker_name = .transmission.ground.zero  &
   adams_id = 1  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .transmission.ground.base_2  &
   adams_id = 10  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .transmission.ground.base_3  &
   adams_id = 11  &
   location = 80.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .transmission.ground.base_4  &
   adams_id = 12  &
   location = 160.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .transmission.ground
part create rigid_body name_and_position  &
   part_name = .transmission.body_2  &
   adams_id = 2  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .transmission.body_2
marker create  &
   marker_name = .transmission.body_2.cm  &
   adams_id = 2  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .transmission.body_2.pickup  &
   adams_id = 20  &
   location = 20.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .transmission.body_2  &
   mass = 2.0  &
   center_of_mass_marker = .transmission.body_2.cm  &
   ixx = 2000.0  &
   iyy = 2000.0  &
   izz = 2000.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
defaults coordinate_system  &
   default_coordinate_system = .transmission.ground
part create rigid_body name_and_position  &
   part_name = .transmission.body_3  &
   adams_id = 3  &
   location = 80.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .transmission.body_3
marker create  &
   marker_name = .transmission.body_3.cm  &
   adams_id = 3  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .transmission.body_3.pickup  &
   adams_id = 21  &
   location = 20.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .transmission.body_3  &
   mass = 3.0  &
   center_of_mass_marker = .transmission.body_3.cm  &
   ixx = 2000.0  &
   iyy = 2000.0  &
   izz = 2000.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
defaults coordinate_system  &
   default_coordinate_system = .transmission.ground
part create rigid_body name_and_position  &
   part_name = .transmission.body_4  &
   adams_id = 4  &
   location = 160.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .transmission.body_4
marker create  &
   marker_name = .transmission.body_4.cm  &
   adams_id = 4  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .transmission.body_4.pickup  &
   adams_id = 22  &
   location = 20.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
part create rigid_body mass_properties  &
   part_name = .transmission.body_4  &
   mass = 4.0  &
   center_of_mass_marker = .transmission.body_4.cm  &
   ixx = 2000.0  &
   iyy = 2000.0  &
   izz = 2000.0  &
   ixy = 0.0  &
   izx = 0.0  &
   iyz = 0.0
constraint create joint translational  &
   joint_name = .transmission.pair_2  &
   adams_id = 1  &
   i_marker_name = .transmission.body_2.cm  &
   j_marker_name = .transmission.ground.base_2
constraint create joint translational  &
   joint_name = .transmission.pair_3  &
   adams_id = 2  &
   i_marker_name = .transmission.body_3.cm  &
   j_marker_name = .transmission.ground.base_3
constraint create joint translational  &
   joint_name = .transmission.pair_4  &
   adams_id = 3  &
   i_marker_name = .transmission.body_4.cm  &
   j_marker_name = .transmission.ground.base_4
output_control create request  &
   request_name = .transmission.pickoff_2  &
   adams_id = 1  &
   i_marker_name = .transmission.body_2.pickup  &
   j_marker_name = .transmission.ground.zero  &
   output_type = displacement
output_control create request  &
   request_name = .transmission.speed_2  &
   adams_id = 2  &
   i_marker_name = .transmission.body_2.pickup  &
   j_marker_name = .transmission.ground.zero  &
   r_marker_name = .transmission.ground.zero  &
   output_type = velocity
output_control create request  &
   request_name = .transmission.pickoff_3  &
   adams_id = 3  &
   i_marker_name = .transmission.body_3.pickup  &
   j_marker_name = .transmission.ground.zero  &
   output_type = displacement
output_control create request  &
   request_name = .transmission.speed_3  &
   adams_id = 4  &
   i_marker_name = .transmission.body_3.pickup  &
   j_marker_name = .transmission.ground.zero  &
   r_marker_name = .transmission.ground.zero  &
   output_type = velocity
output_control create request  &
   request_name = .transmission.pickoff_4  &
   adams_id = 5  &
   i_marker_name = .transmission.body_4.pickup  &
   j_marker_name = .transmission.ground.zero  &
   output_type = displacement
output_control create request  &
   request_name = .transmission.speed_4  &
   adams_id = 6  &
   i_marker_name = .transmission.body_4.pickup  &
   j_marker_name = .transmission.ground.zero  &
   r_marker_name = .transmission.ground.zero  &
   output_type = velocity
output_control create request  &
   request_name = .transmission.effort  &
   adams_id = 7  &
   f2 = ""
constraint create complex_joint coupler  &
   coupler_name = .transmission.chain  &
   adams_id = 1  &
   joint_name =  &
      .transmission.pair_2,  &
      .transmission.pair_3,  &
      .transmission.pair_4  &
   type_of_freedom = tran_tran_tran  &
   motion_multipliers = 1.0, -1.0, 2.0
constraint create motion_generator  &
   motion_name = .transmission.motor  &
   adams_id = 1  &
   type_of_freedom = translational  &
   joint_name = .transmission.pair_2  &
   function = ""
constraint modify motion_generator  &
   motion_name = .transmission.motor  &
   function = "240*time*time"
output_control modify request  &
   request_name = .transmission.effort  &
   f2 = "MOTION(.transmission.motor,0,4,.transmission.ground.zero)"
model display  &
   model_name = transmission
