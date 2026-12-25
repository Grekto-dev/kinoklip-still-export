#!/bin/bash
# Test project (three video tracks, grade, effects, transform, title, empty borders) and the
# Deliver render the stills are compared with. Needs the nested server on :9 (OpenGL).
set -e
cd "$(dirname "$0")"; . ./env.sh
mkdir -p "$T"/{config,data,cache,state,module/generic,media,out,stills}
cp ../build/libkkstillexport.so "$T/module/generic/"
cp project/comp.kkproj "$T/media/"; sed -i "s#@MEDIA@#$T/media#g" "$T/media/comp.kkproj"
cd "$T/media"
ffmpeg -loglevel error -y -f lavfi -i testsrc2=s=1920x1080:r=25:d=6 -c:v libx264 -crf 12 -pix_fmt yuv420p a.mp4
ffmpeg -loglevel error -y -f lavfi -i "gradients=s=1280x720:r=25:d=6:c0=red:c1=blue" -c:v libx264 -crf 12 -pix_fmt yuv420p b.mp4
cd - >/dev/null
kk plugin install --path "$PWD/../script-plugin"
kk plugin enable --id local.still-export
DISPLAY=:9 kk --render "$T/media/comp.kkproj" "$T/out/gl_%05d.png" --preset png_sequence
