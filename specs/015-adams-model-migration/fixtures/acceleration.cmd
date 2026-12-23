defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=acceleration
defaults coordinate_system default_coordinate_system=.acceleration.ground
marker create marker_name=.acceleration.ground.pin adams_id=1 location=0,0,0
marker create marker_name=.acceleration.ground.rail adams_id=2 location=100,0,0
part create rigid_body name_and_position part_name=.acceleration.rocker adams_id=2 location=0,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.acceleration.rocker
marker create marker_name=.acceleration.rocker.cm adams_id=3 location=0,0,0
marker create marker_name=.acceleration.rocker.probe_tip adams_id=4 location=40,0,0
part create rigid_body mass_properties part_name=.acceleration.rocker center_of_mass_marker=.acceleration.rocker.cm mass=1 ixx=200 iyy=200 izz=200
geometry create shape link link_name=.acceleration.rocker.arm i_marker=.acceleration.rocker.cm j_marker=.acceleration.rocker.probe_tip width=8 depth=4
defaults coordinate_system default_coordinate_system=.acceleration.ground
part create rigid_body name_and_position part_name=.acceleration.plunger adams_id=3 location=100,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.acceleration.plunger
marker create marker_name=.acceleration.plunger.cm adams_id=5 location=0,0,0
part create rigid_body mass_properties part_name=.acceleration.plunger center_of_mass_marker=.acceleration.plunger.cm mass=2 ixx=20 iyy=20 izz=20
geometry create shape cylinder cylinder_name=.acceleration.plunger.piston center_marker=.acceleration.plunger.cm radius=9 length=22 angle_extent=360
constraint create joint revolute joint_name=.acceleration.pivot adams_id=1 i_marker_name=.acceleration.rocker.cm j_marker_name=.acceleration.ground.pin
constraint create joint translational joint_name=.acceleration.guide adams_id=2 i_marker_name=.acceleration.plunger.cm j_marker_name=.acceleration.ground.rail
constraint create motion_generator motion_name=.acceleration.turn adams_id=1 joint_name=.acceleration.pivot type_of_freedom=rotational time_derivative=acceleration rotational_displacement_ic=15d rotational_velocity_ic=6d function="0.7d*time"
constraint create motion_generator motion_name=.acceleration.stroke adams_id=2 joint_name=.acceleration.guide type_of_freedom=translational time_derivative=acceleration displacement_ic=8 velocity_ic=-12 function="24-18*time+30*time**2"
