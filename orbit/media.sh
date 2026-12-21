#!/bin/bash
# Build a media overlay and exercise the same ARM64 libraries as WebKit.
set -euo pipefail
stage=${1:?staging directory required}
root=$stage/root
arch=usr/lib/aarch64-linux-gnu
lib=$root/$arch
media=$stage/media/$arch
testlib=$stage/test/$arch
loader=$lib/ld-linux-aarch64.so.1

# WebKit owns network requests. Do not ship the collection of independent
# network sources, capture backends and desktop sinks from the plugin bundles.
mv "$media/gstreamer-1.0" "$stage/plugins"
mkdir -p "$media/gstreamer-1.0" "$testlib/gstreamer-1.0"
plugins=(
    app playback typefindfunctions autodetect subparse subenc
    alsa audioconvert audioresample audiomixer audioparsers audiofx volume
    videoconvertscale videorate videofilter compositor opengl
    isomp4 matroska ogg videoparsersbad codectimestamper mse adaptivedemux2
    openh264 de265 aom vpx faad mpg123 opus opusparse vorbis
)
for plugin in "${plugins[@]}"; do
    mv "$stage/plugins/libgst$plugin.so" "$media/gstreamer-1.0/"
done
mv "$stage/plugins"/libgst{audiotestsrc,videotestsrc,voaacenc}.so "$testlib/gstreamer-1.0/"
cp -a "$stage/media/." "$root"
# Single playback device. Avoid dmix's dependency on shared IPC namespaces.
echo 'pcm.!default { type plug slave.pcm "hw:0,0" }' > "$root/etc/asound.conf"

# No plugin scanner, user registry or system library from the builder may
# mask a missing dependency in the read-only image.
export GST_PLUGIN_SYSTEM_PATH_1_0="$lib/gstreamer-1.0" GST_PLUGIN_PATH_1_0=""
export GST_REGISTRY_FORK=no GST_REGISTRY_1_0="$stage/registry"
for plugin in "$lib"/gstreamer-1.0/*.so; do
    deps=$("$loader" --inhibit-cache --library-path "$lib" --list "$plugin")
    if grep '=> /' <<<"$deps" | grep -vF "=> $lib/"; then
        echo "Plugin depends on a builder library: $plugin" >&2
        exit 1
    fi
done
launch() {
    timeout 30 "$loader" --inhibit-cache --library-path "$lib" \
        "$stage/test/usr/bin/gst-launch-1.0" -q "$@"
}
generate() {
    GST_PLUGIN_PATH_1_0="$testlib/gstreamer-1.0" GST_REGISTRY_1_0="$stage/generator-registry" \
        timeout 30 "$loader" --inhibit-cache --library-path "$lib:$testlib" \
        "$stage/test/usr/bin/gst-launch-1.0" -q "$@"
}
# Only generation sees the test sources and AAC encoder. Check that BOTH
# elementary streams produce raw bytes and that playbin3 can autoplug them.
video=(videotestsrc num-buffers=12 ! video/x-raw,format=I420,width=160,height=96,framerate=12/1)
audio=(audiotestsrc num-buffers=48 ! audio/x-raw,format=S16LE,channels=2,rate=48000)
generate mp4mux name=mux ! filesink location="$stage/sample.mp4" \
    "${video[@]}" ! openh264enc ! h264parse ! queue ! mux. \
    "${audio[@]}" ! voaacenc ! aacparse ! queue ! mux.
generate webmmux name=mux ! filesink location="$stage/sample.webm" \
    "${video[@]}" ! vp9enc deadline=1 ! queue ! mux. \
    "${audio[@]}" ! opusenc ! queue ! mux.
for format in mp4 webm; do
    launch filesrc location="$stage/sample.$format" ! decodebin name=decode \
        decode. ! queue ! videoconvert ! video/x-raw,format=I420 ! filesink location="$stage/video" \
        decode. ! queue ! audioconvert ! audio/x-raw,format=S16LE ! filesink location="$stage/audio"
    test -s "$stage/video" && test -s "$stage/audio" || exit 1
    launch playbin3 uri="file://$stage/sample.$format" audio-sink=fakesink video-sink=fakesink
    echo "Orbit $format decode: video=$(stat -c %s "$stage/video") audio=$(stat -c %s "$stage/audio") bytes"
done
ALSA_CONFIG_PATH="$root/usr/share/alsa/alsa.conf" ALSA_CONFIG_DIR="$root/usr/share/alsa" \
    launch filesrc location="$stage/audio" ! audio/x-raw,format=S16LE,channels=2,rate=48000,layout=interleaved \
    ! alsasink device=null sync=false
echo "Orbit ARM64 GStreamer and ALSA null PCM test passed"
