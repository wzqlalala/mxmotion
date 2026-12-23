defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=transmission
defaults coordinate_system default_coordinate_system=.transmission.ground
marker create marker_name=.transmission.ground.zero adams_id=1 location=0,0,0
defaults coordinate_system default_coordinate_system=.transmission.ground
marker create marker_name=.transmission.ground.base_2 adams_id=10 location=0,0,0
part create rigid_body name_and_position part_name=.transmission.body_2 adams_id=2 location=0,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.transmission.body_2
marker create marker_name=.transmission.body_2.cm adams_id=2 location=0,0,0
marker create marker_name=.transmission.body_2.pickup adams_id=20 location=20,0,0
part create rigid_body mass_properties part_name=.transmission.body_2 center_of_mass_marker=.transmission.body_2.cm mass=2 ixx=2000 iyy=2000 izz=2000
defaults coordinate_system default_coordinate_system=.transmission.ground
marker create marker_name=.transmission.ground.base_3 adams_id=11 location=80,0,0
part create rigid_body name_and_position part_name=.transmission.body_3 adams_id=3 location=80,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.transmission.body_3
marker create marker_name=.transmission.body_3.cm adams_id=3 location=0,0,0
marker create marker_name=.transmission.body_3.pickup adams_id=21 location=20,0,0
part create rigid_body mass_properties part_name=.transmission.body_3 center_of_mass_marker=.transmission.body_3.cm mass=3 ixx=2000 iyy=2000 izz=2000
defaults coordinate_system default_coordinate_system=.transmission.ground
marker create marker_name=.transmission.ground.base_4 adams_id=12 location=160,0,0
part create rigid_body name_and_position part_name=.transmission.body_4 adams_id=4 location=160,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.transmission.body_4
marker create marker_name=.transmission.body_4.cm adams_id=4 location=0,0,0
marker create marker_name=.transmission.body_4.pickup adams_id=22 location=20,0,0
part create rigid_body mass_properties part_name=.transmission.body_4 center_of_mass_marker=.transmission.body_4.cm mass=4 ixx=2000 iyy=2000 izz=2000
constraint create joint translational joint_name=.transmission.pair_2 adams_id=1 i_marker_name=.transmission.body_2.cm j_marker_name=.transmission.ground.base_2
constraint create joint translational joint_name=.transmission.pair_3 adams_id=2 i_marker_name=.transmission.body_3.cm j_marker_name=.transmission.ground.base_3
constraint create joint translational joint_name=.transmission.pair_4 adams_id=3 i_marker_name=.transmission.body_4.cm j_marker_name=.transmission.ground.base_4
constraint create complex_joint coupler coupler_name=.transmission.chain adams_id=1 joint_name=.transmission.pair_2,.transmission.pair_3,.transmission.pair_4 type_of_freedom=tran_tran_tran first_scale_factor=1 second_scale_factor=-1 third_scale_factor=2
constraint create motion_generator motion_name=.transmission.motor adams_id=1 joint_name=.transmission.pair_2 type_of_freedom=translational function="240*time*time"
output_control create request request_name=.transmission.pickoff_2 adams_id=1 output_type=displacement i_marker_name=.transmission.body_2.pickup j_marker_name=.transmission.ground.zero
output_control create request request_name=.transmission.speed_2 adams_id=2 output_type=velocity i_marker_name=.transmission.body_2.pickup j_marker_name=.transmission.ground.zero r_marker_name=.transmission.ground.zero
output_control create request request_name=.transmission.pickoff_3 adams_id=3 output_type=displacement i_marker_name=.transmission.body_3.pickup j_marker_name=.transmission.ground.zero
output_control create request request_name=.transmission.speed_3 adams_id=4 output_type=velocity i_marker_name=.transmission.body_3.pickup j_marker_name=.transmission.ground.zero r_marker_name=.transmission.ground.zero
output_control create request request_name=.transmission.pickoff_4 adams_id=5 output_type=displacement i_marker_name=.transmission.body_4.pickup j_marker_name=.transmission.ground.zero
output_control create request request_name=.transmission.speed_4 adams_id=6 output_type=velocity i_marker_name=.transmission.body_4.pickup j_marker_name=.transmission.ground.zero r_marker_name=.transmission.ground.zero
output_control create request request_name=.transmission.effort adams_id=7 f2="MOTION(.transmission.motor,0,4,.transmission.ground.zero)"
