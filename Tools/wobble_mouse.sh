#!/usr/bin/env bash
# Nudges the mouse 1px and back every 50 s so the screen doesn't auto-lock while you're away.
# It cannot unlock a screen that is already locked.
# Start:  Tools/wobble_mouse.sh &      Stop:  pkill -f wobble_mouse.sh
while true; do
  xdotool mousemove_relative -- 1 0
  sleep 0.2
  xdotool mousemove_relative -- -1 0
  sleep 50
done
