#!/bin/bash
# Builds dist/ONDES-<version>-macOS.pkg from a finished Release build. Usage: Installer/macos.sh 1.0.0
# Set APP_IDENTITY and INSTALLER_IDENTITY to your Developer ID names for a distributable, signed package.
set -euo pipefail
version="${1:-1.0.0}"
cd "$(dirname "$0")/.."
built=build/ONDES_artefacts/Release
root=$(mktemp -d)
mkdir -p "$root/Library/Audio/Plug-Ins/VST3" "$root/Library/Audio/Plug-Ins/Components" "$root/Applications" dist
ditto "$built/VST3/ONDES.vst3" "$root/Library/Audio/Plug-Ins/VST3/ONDES.vst3"
ditto "$built/AU/ONDES.component" "$root/Library/Audio/Plug-Ins/Components/ONDES.component"
ditto "$built/Standalone/ONDES.app" "$root/Applications/ONDES.app"

options=()
if [[ -n "${APP_IDENTITY:-}" ]]; then options=(--options runtime --timestamp); fi
for bundle in "$root/Library/Audio/Plug-Ins/VST3/ONDES.vst3" "$root/Library/Audio/Plug-Ins/Components/ONDES.component" "$root/Applications/ONDES.app"; do
    codesign --force --deep --sign "${APP_IDENTITY:--}" ${options[@]+"${options[@]}"} "$bundle"
    codesign --verify --deep --strict "$bundle"
done

# Fixed locations: without this the installer may "update" a copy found elsewhere on the disk.
pkgbuild --analyze --root "$root" "$root.plist"
for i in 0 1 2; do
    /usr/libexec/PlistBuddy -c "Print :$i" "$root.plist" > /dev/null
    /usr/libexec/PlistBuddy -c "Delete :$i:BundleIsRelocatable" "$root.plist" 2> /dev/null || true # only applications have it by default
    /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$root.plist"
done
sign=()
if [[ -n "${INSTALLER_IDENTITY:-}" ]]; then sign=(--sign "$INSTALLER_IDENTITY"); fi
pkgbuild --root "$root" --component-plist "$root.plist" --identifier com.ondesaudio.ondes.pkg --version "$version" \
    --install-location / ${sign[@]+"${sign[@]}"} "dist/ONDES-$version-macOS.pkg"
