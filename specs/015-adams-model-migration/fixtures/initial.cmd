defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=initial
defaults coordinate_system default_coordinate_system=.initial.ground
marker create marker_name=.initial.ground.pin adams_id=1 location=0,0,0
marker create marker_name=.initial.ground.base adams_id=10 location=40,0,0
part create rigid_body name_and_position part_name=.initial.pointer adams_id=2 location=0,0,0 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.initial.pointer
marker create marker_name=.initial.pointer.cm adams_id=2 location=10,0,0
marker create marker_name=.initial.pointer.center adams_id=20 location=0,0,0
marker create marker_name=.initial.pointer.tip adams_id=21 location=20,0,0
part create rigid_body mass_properties part_name=.initial.pointer center_of_mass_marker=.initial.pointer.cm mass=1 ixx=200 iyy=400 izz=500
geometry create shape cylinder cylinder_name=.initial.pointer.sector center_marker=.initial.pointer.center radius=5 length=3 angle_extent=330
geometry create shape cylinder cylinder_name=.initial.pointer.key center_marker=.initial.pointer.center radius=5 length=3 angle_extent=-30
geometry create shape link link_name=.initial.pointer.arm i_marker=.initial.pointer.center j_marker=.initial.pointer.tip width=4 depth=3
defaults coordinate_system default_coordinate_system=.initial.ground
part create rigid_body name_and_position part_name=.initial.slide adams_id=3 location=40,0,3 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.initial.slide
marker create marker_name=.initial.slide.cm adams_id=3 location=0,0,0
part create rigid_body mass_properties part_name=.initial.slide center_of_mass_marker=.initial.slide.cm mass=2 ixx=200 iyy=250 izz=250
geometry create shape cylinder cylinder_name=.initial.slide.guide center_marker=.initial.slide.cm radius=3 length=6 angle_extent=360
constraint create joint revolute joint_name=.initial.pivot adams_id=1 i_marker_name=.initial.ground.pin j_marker_name=.initial.pointer.center rotational_ic=-30d angular_velocity_ic=-1.2r
constraint create joint translational joint_name=.initial.plunger adams_id=2 i_marker_name=.initial.slide.cm j_marker_name=.initial.ground.base translational_ic=11 velocity_ic=32
