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
   model_name = flexbar
view erase
defaults model  &
   part_name = ground
defaults coordinate_system  &
   default_coordinate_system = .flexbar.ground
marker create  &
   marker_name = .flexbar.ground.pivot  &
   adams_id = 1  &
   location = 0.0, 0.0, 0.0  &
   orientation = 0.0d, 0.0d, 0.0d
defaults coordinate_system  &
   default_coordinate_system = .flexbar.ground
part create flexible_body name_and_position  &
   flexible_body_name = .flexbar.link  &
   adams_id = 1  &
   modal_neutral_file_name = "./coupler.mnf"  &
   damping_ratio = ""  &
   location = 50.0029944772, -1.1704449424E-04, 25.0018214431  &
   orientation = 0.0, 0.0, 0.0
part modify flexible_body name_and_position  &
   flexible_body_name = .flexbar.link  &
   adams_id = 1
part create flexible_body modal_ics  &
   flexible_body_name = .flexbar.link  &
   selected_modes = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
part modify flexible_body deformed_mode_display  &
   flexible_body_name = .flexbar.link  &
   display_only_deformed = yes
part modify flexible_body visual_representation  &
   flexible_body_name = .flexbar.link  &
   scale_factor = 1.0
defaults coordinate_system  &
   default_coordinate_system = .flexbar.link
undo begin_block suppress = yes
marker modify  &
   marker_name = .flexbar.link.INT_NODE_302  &
   adams_id = 2  &
   node_id = 302  &
   orientation = 0.0d, 0.0d, 0.0d
marker modify  &
   marker_name = .flexbar.link.INT_NODE_303  &
   adams_id = 3  &
   node_id = 303  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .flexbar.link.inner  &
   adams_id = 4  &
   node_id = 302  &
   orientation = 0.0d, 0.0d, 0.0d
marker create  &
   marker_name = .flexbar.link.outer  &
   adams_id = 5  &
   node_id = 303  &
   orientation = 0.0d, 0.0d, 0.0d
undo end_block
constraint create joint fixed  &
   joint_name = .flexbar.support  &
   adams_id = 1  &
   i_marker_name = .flexbar.link.inner  &
   j_marker_name = .flexbar.ground.pivot
force create body gravitational  &
   gravity_field_name = gravity  &
   x_component_gravity = 0.0  &
   y_component_gravity = -9806.65  &
   z_component_gravity = 0.0
part modify flexible_body name_and_position  &
   flexible_body_name = .flexbar.link  &
   damping_ratio = "0.02"
model display  &
   model_name = flexbar
