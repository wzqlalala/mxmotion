defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
model create model_name=impact
defaults coordinate_system default_coordinate_system=.impact.ground
marker create marker_name=.impact.ground.support location=0,0,0 orientation=0d,0d,0d
geometry create shape ellipsoid ellipsoid_name=.impact.ground.bed center_marker=.impact.ground.support x_scale_factor=100 y_scale_factor=100 z_scale_factor=100
part create rigid_body name_and_position part_name=.impact.ball location=0,0,59.9 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.impact.ball
marker create marker_name=.impact.ball.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.impact.ball center_of_mass_marker=.impact.ball.cm mass=1 ixx=40 iyy=40 izz=40
geometry create shape ellipsoid ellipsoid_name=.impact.ball.skin center_marker=.impact.ball.cm x_scale_factor=20 y_scale_factor=20 z_scale_factor=20
contact create contact_name=.impact.push i_geometry_name=.impact.ball.skin j_geometry_name=.impact.ground.bed stiffness=1000 exponent=1.5 damping=0.01 dmax=0.1 coulomb_friction=off
