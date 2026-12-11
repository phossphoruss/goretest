#!/bin/bash
# take.sh <shot> <seconds> : resets the scene, starts Simulate, runs the shot and records the viewport.
cd "/home/milo/Documents/Unreal Projects/bloodbathDemo"
SHOT=$1; DUR=$2
mkdir -p Docs/trailer/takes
ue() {  # run python in the editor with the director module loaded
  { printf '%s\n' 'import sys, importlib' 'p = unreal.Paths.project_dir() + "Tools/trailer"' \
      'if p not in sys.path: sys.path.insert(0, p)' 'import director' 'importlib.reload(director)'; printf '%s\n' "$1"; } \
    | timeout 120 python3 Tools/ue_mcp.py py -
}
ue 'unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_end_play()' >/dev/null
sleep 3
ue "director.prepare(\"$SHOT\")
unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_play_simulate()" >/dev/null
sleep ${SIMWAIT:-6}
for w in $(xdotool search --name "^(Message Log|Content Browser)$"); do xdotool windowminimize $w; done
xdotool windowactivate --sync $(xdotool search --name "bloodbathDemo - Unreal Editor" | head -1); xdotool mousemove 1900 1075
ue "unreal.get_editor_subsystem(unreal.EditorActorSubsystem).select_nothing()
unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_set_game_view(True)
director.run(\"$SHOT\", $DUR)"
REC=$(python3 -c "print($DUR + 1.0)")
ffmpeg -y -loglevel error -video_size ${CROP:-1920x1008} -framerate 30 -f x11grab -i :0.0+${OFF:-1917,72} -t $REC \
  -c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p "Docs/trailer/takes/$SHOT.mp4"
echo "took $SHOT"
