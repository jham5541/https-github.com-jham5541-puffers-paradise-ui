"""
Builds an in-game cutscene shot in the open level: a Cine Camera Rig Rail, a Cine Camera riding it, and an
APuffersRailShot that plays it (blend in, smooth dolly, walkers on spline paths, blend out).
Shape the rail spline in the viewport afterwards, then call Play on the shot from a mission or Blueprint.
For Sequencer movies, drag the same rail into a Level Sequence and key "Current Position on Rail".

Run in the editor: Tools > Execute Python Script > Scripts/life/make_rail_shot.py
Optional: --name=Shot_BL01_Intro --duration=8
"""
import sys
import unreal


def arg(name, default):
    for a in sys.argv:
        if a.startswith("--%s=" % name):
            return a.split("=", 1)[1]
    return default


actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
viewport = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
cam_loc, cam_rot = viewport.get_level_viewport_camera_info()
forward = cam_rot.get_forward_vector()
start = cam_loc + forward * 300.0
name = arg("name", "Shot_New")

rail_class = getattr(unreal, "CineCameraRigRail", None) or unreal.CameraRig_Rail
rail = actors.spawn_actor_from_class(rail_class, start, unreal.Rotator(0, 0, cam_rot.yaw))
rail.set_actor_label(name + "_Rail")
camera = actors.spawn_actor_from_class(unreal.CineCameraActor, start, cam_rot)
camera.set_actor_label(name + "_Camera")
camera.attach_to_actor(rail, "", unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.KEEP_WORLD,
                       unreal.AttachmentRule.KEEP_WORLD, False)
shot = actors.spawn_actor_from_class(unreal.PuffersRailShot, start, unreal.Rotator())
shot.set_actor_label(name)
shot.set_editor_property("rail", rail)
shot.set_editor_property("camera", camera)
shot.set_editor_property("duration", float(arg("duration", "6")))
unreal.log("Made %s: shape %s_Rail's spline, then Play the shot from your mission or Blueprint." % (name, name))
