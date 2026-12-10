#!/bin/bash
cd /home/claude/flowtest
FL="-std=c++17 -O0 -g0 -w -I/home/claude/juce_src/modules -I/home/claude/flow/Source -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_WEB_BROWSER=0 -DJUCE_USE_CURL=0 -DJUCE_PLUGINHOST_VST3=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_ALSA=0 -DJUCE_JACK=0 -DJUCE_BELA=0 -DJUCE_USE_XRANDR=0 -DJUCE_USE_XINERAMA=0 -DJUCE_USE_XSHM=0 -DJUCE_USE_XRENDER=0 -DJUCE_USE_XCURSOR=0 -I/usr/include/freetype2"
for m in core events data_structures audio_basics audio_devices audio_formats audio_processors audio_utils graphics gui_basics gui_extra; do
  [ -f juce_$m.o ] || echo "juce_$m.cpp"
done | xargs -P 2 -I{} sh -c 'g++ $0 -c {} -o $(basename {} .cpp).o 2>&1 | tail -3' "$FL"
echo done > build.done
