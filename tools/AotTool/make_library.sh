#!/bin/bash
# Translates blocks and makes a shared library that can be loaded by the emulator.
# Doesn't need Xcode, only the Command Line Tools.
set -e

usage() {
	echo "Usage: $0 [-t ios|macos] [-i Play.ipa] AotTool OutputDirectory BlocksFile..."
	echo "  -t  Platform that will run the library (default: ios)"
	echo "  -i  Also make a copy of this app archive that includes the library"
	exit 1
}

TARGET=ios
IPA=
while getopts "t:i:" OPTION; do
	case $OPTION in
		t) TARGET=$OPTARG ;;
		i) IPA=$OPTARG ;;
		*) usage ;;
	esac
done
shift $((OPTIND - 1))
[ $# -ge 3 ] || usage

TOOL=$1
OUTPUT=$2
shift 2

case $TARGET in
	ios) ARCH=arm64; TRIPLE=arm64-apple-ios14.0; PLATFORM="ios 14.0 26.0"; TBD_TARGET=arm64-ios ;;
	macos) ARCH=$(uname -m); TRIPLE=$ARCH-apple-macos11.0; PLATFORM="macos 11.0 14.0"; TBD_TARGET=$ARCH-macos ;;
	*) usage ;;
esac

"$TOOL" compile $ARCH "$OUTPUT" "$@"

# The library doesn't use anything from the system, but the linker insists on having this
cat > "$OUTPUT/libSystem.tbd" <<TBD
--- !tapi-tbd
tbd-version:     4
targets:         [ $TBD_TARGET ]
install-name:    '/usr/lib/libSystem.B.dylib'
exports:
  - targets:         [ $TBD_TARGET ]
    symbols:         [ dyld_stub_binder ]
...
TBD

(
	cd "$OUTPUT"
	clang -target $TRIPLE -c library.s -o library.o
	ld -dylib -arch $ARCH -platform_version $PLATFORM -install_name @rpath/PlayBlocks.dylib \
		library.o libSystem.tbd -o PlayBlocks.dylib
	codesign -f -s - PlayBlocks.dylib
	rm -f library.o code.bin blocks.bin
)
ls -lh "$OUTPUT/PlayBlocks.dylib"

if [ -n "$IPA" ]; then
	WORK=$(mktemp -d)
	trap 'rm -rf "$WORK"' EXIT
	unzip -q "$IPA" -d "$WORK"
	APP=$(ls -d "$WORK"/Payload/*.app | head -n 1)
	mkdir -p "$APP/Frameworks"
	cp "$OUTPUT/PlayBlocks.dylib" "$APP/Frameworks/"
	RESULT="$(cd "$OUTPUT" && pwd)/Play_with_blocks.ipa"
	rm -f "$RESULT"
	(cd "$WORK" && zip -q -r "$RESULT" Payload)
	ls -lh "$RESULT"
	echo "Needs to be signed again before being installed (ie.: Sideloadly)."
fi
