#!/bin/bash
# Generates the Xcode project and opens it. Run it again after adding or removing source files.
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$PATH:/opt/homebrew/bin:/usr/local/bin:/Applications/CMake.app/Contents/bin"
if ! xcodebuild -version > /dev/null 2>&1; then
    echo "Xcode nije spreman. Instalirajte ga iz App Store-a, otvorite ga jednom, pa pokrenite:"
    echo "  sudo xcode-select -s /Applications/Xcode.app"
    exit 1
fi
if ! command -v cmake > /dev/null; then
    echo "Nedostaje CMake. Instalirajte ga sa https://cmake.org/download ili komandom: brew install cmake"
    exit 1
fi
cmake -S . -B build-xcode -G Xcode -DONDES_INSTALL_PLUGIN=ON "$@"
open build-xcode/ONDES.xcodeproj
