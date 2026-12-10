#!/bin/bash
# build + run engine tests
set -e
cd /home/claude/flowtest
FL=$(cat flags.txt)
g++ $FL -I/home/claude/flow/Source -c /home/claude/flow/tests/engine_tests.cpp -o engine_tests.o
g++ engine_tests.o rec.o linkstub.o cd.o sb_*.o juce_*.o -o engine_tests -lpthread -ldl -lfreetype -lfontconfig /usr/lib/x86_64-linux-gnu/libharfbuzz.so.0 -lX11 -lXext -lrt
HOME=/tmp/h timeout 120 ./engine_tests
