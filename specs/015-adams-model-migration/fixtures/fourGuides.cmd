defaults units length=mm angle=deg force=newton mass=kg time=sec
defaults units coordinate_system_type=cartesian orientation_type=body313
plugin load plugin_name=.MDI.plugins.amachinery
model create model_name=hoist
defaults coordinate_system default_coordinate_system=.hoist.ground
marker create marker_name=.hoist.ground.terminal location=0,-200,-20 orientation=0d,0d,0d
marker create marker_name=.hoist.ground.mount1 location=-200,-150,-20 orientation=0d,180d,0d
marker create marker_name=.hoist.ground.mount2 location=-200,450,-20 orientation=0d,180d,0d
marker create marker_name=.hoist.ground.mount3 location=100,350,-20 orientation=0d,180d,0d
marker create marker_name=.hoist.ground.mount4 location=300,250,-20 orientation=0d,0d,0d
part create rigid_body name_and_position part_name=.hoist.carriage location=500,200,-20 orientation=0d,0d,0d
defaults coordinate_system default_coordinate_system=.hoist.carriage
marker create marker_name=.hoist.carriage.cm location=0,0,0 orientation=0d,0d,0d
part create rigid_body mass_properties part_name=.hoist.carriage center_of_mass_marker=.hoist.carriage.cm mass=20 ixx=1000 iyy=1000 izz=1000
amachinery cab cre ins=hoistLine use=create
amachinery cab pulley_p cre ins=groove use=create
amachinery cab anc cre ins=fixed use=create
amachinery cab pulley cre ins=guide1 use=create
amachinery cab pulley cre ins=guide2 use=create
amachinery cab pulley cre ins=guide3 use=create
amachinery cab pulley cre ins=guide4 use=create
amachinery cab anc cre ins=load use=create
amachinery cab cab cre ins=line use=create
amachinery cab pulley_p par ins=groove sys=hoistLine wid=20 dep=5 rad=5 ang=40 hertz_K=10000 hertz_E=1 hertz_Cm=0.1 friction_Mu=0 friction_Vt=20
amachinery cab anc par ins=fixed sys=hoistLine ref=ground.terminal len=(NONE)
amachinery cab pulley par ins=guide1 sys=hoistLine ref=ground.mount1 con=rev dia=100 pro=groove ine=geo den=7.8e-6 axi_rot=0,0,0 fli=on
amachinery cab pulley par ins=guide2 sys=hoistLine ref=ground.mount2 con=rev dia=100 pro=groove ine=geo den=7.8e-6 axi_rot=0,0,0 fli=on
amachinery cab pulley par ins=guide3 sys=hoistLine ref=ground.mount3 con=rev dia=100 pro=groove ine=geo den=7.8e-6 axi_rot=0,0,0 fli=off
amachinery cab pulley par ins=guide4 sys=hoistLine ref=ground.mount4 con=rev dia=100 pro=groove ine=geo den=7.8e-6 axi_rot=0,0,0 fli=on
amachinery cab anc par ins=load sys=hoistLine ref=carriage.cm len=(NONE)
amachinery cab cab par ins=line sys=hoistLine beg=fixed tra=guide1,guide2,guide3,guide4 end=load dia=3 den=1e-6 you=100000 rkx=1 rkb=1e-4 rkt=1e-3 dam=1e-8 vel=0 pre=100 sol=aut for=sim gra=off ine=off dis=on mes=0.15 zon=all del=800 pul=0,1,2,3,4,5,6 spa=0,1,2,3,4,5,6
