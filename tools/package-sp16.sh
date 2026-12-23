#!/bin/sh
# Run from the repository root with the sp16plugins checkout as the first argument.
set -eu
sdk=${1:?Usage: tools/package-sp16.sh /path/to/sp16plugins}
cd "$(dirname "$0")/.."
version=$(awk '/^#define MACHINE_VERSION ".*-sp16\./ {gsub(/"/, "", $3); print $3}' src/params.h)
test -n "$version"
grep -Fq "$version" docs/control-guides/sp16/README.md
LC_ALL=C grep -aFq "$version" build/Machine-sp16.clap
mkdir -p build
stage=$(mktemp -d build/package.XXXXXX)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
cp build/Machine-sp16.clap "$stage/Machine.clap"
mkdir -p "$stage/docs/licenses"
cp docs/control-guides/sp16/README.md docs/control-guides/sp16/*.png "$stage/docs/"
cp LICENSE.txt "$stage/docs/"
# DriftOS verifies the collection license at this path when building the stick.
cp LICENSE.txt "$stage/docs/licenses/LICENSE-hdslave-plugin.txt"
cat > "$stage/docs/INSTALL.txt" <<EOF
hdslave Machine $version for SP-16

Extract the ZIP at the root of the USB stick. Keep one copy of
Plugins/Machine.clap. The guide, screen images and licenses belong in
PluginDocs/hdslave Machine-docs/.

In DriftOS, choose Track Type > Plugin > Select Plugin, select hdslave
Machine and choose Open UI. See README.md for the touch controls, encoder
banks and volume settings.
EOF
# Point the repository notices at the copies shipped with the guide. The SP-16 build has no Melodee page, so its header's
# notice and licence stay out.
grep -v '^The plug-in, desktop host and demo use Melodee' THIRD_PARTY.md | sed -E -e 's|third_party/clap/LICENSE|licenses/MIT-CLAP.txt|g' \
       -e 's|Original files and full licences accompany|Full licences accompany|' \
       -e 's|\(assets/fonts/([a-z]+)\)|(licenses/OFL-\1.txt)|g' > "$stage/docs/THIRD_PARTY.md"
cp licenses/MIT-freesp16-sdk.txt "$stage/docs/licenses/"
cp third_party/clap/LICENSE "$stage/docs/licenses/MIT-CLAP.txt"
for font in audiowide departure michroma barlow; do
    cp "assets/fonts/$font/OFL.txt" "$stage/docs/licenses/OFL-$font.txt"
done
# Nothing of another device's (SPEC 2.5): not in the binary, not in the text.
if LC_ALL=C grep -aEq 'melodee\.screen|sample\.screen|pad_layout' "$stage/Machine.clap" \
    || LC_ALL=C grep -aiE 'mpc|melodee|akai' "$stage"/docs/*.md "$stage"/docs/*.txt; then
    echo "The SP-16 ZIP would carry another device's screen or text" >&2
    exit 1
fi
sh "$sdk/template/package.sh" --name "hdslave Machine" "$stage/Machine.clap" "$stage/docs" "build/Machine-$version-SP-16.zip"
