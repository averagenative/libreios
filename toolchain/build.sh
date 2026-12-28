#!/usr/bin/env bash
# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Build the libraries of an iOS app from their pinned wraps, one prefix for
# each target. "host" is this Mac: the tools and libraries of libreios itself.
# Based on libredroid's toolchain/build.sh. It works with macOS's bash 3.2.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
out=${LIBREIOS_HOME:-$HOME/.local/share/libreios}
jobs=$(sysctl -n hw.ncpu)
readonly CA_DATE=2026-12-03
readonly CA_SHA256=e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12

die() {
	printf '%s: %s\n' "$(basename "$0")" "$1" >&2
	exit 1
}

# The certificate authorities of Mozilla: iOS gives an app no list of its own.
fetch_certificates() {
	[[ -f $out/cacert.pem ]] && return
	curl -fsSL -o "$out/cacert.tmp" "https://curl.se/ca/cacert-$CA_DATE.pem" || die "cannot download the certificates"
	printf '%s  %s\n' "$CA_SHA256" "$out/cacert.tmp" | shasum -a 256 -c --quiet - || die "the checksum of the certificates is wrong"
	mv "$out/cacert.tmp" "$out/cacert.pem"
}

setup_target() {
	local target=$1 build=$out/build/$1 cross=()
	[[ -f $build/build.ninja ]] && return
	if [[ $target != host ]]; then
		cross=(--cross-file "$out/pkgconfig.ini"
			--cross-file "$here/../shell/cross/$target.ini"
			--cross-file "$here/../shell/cross/ios.ini")
	fi
	# no library of Homebrew can satisfy a dependency
	PKG_CONFIG_LIBDIR=$out/no-pkgconfig PKG_CONFIG_PATH='' \
		meson setup "$build" "$here" --prefix "$out/prefix/$target" --libdir lib \
		${cross[@]+"${cross[@]}"}
}

build_target() {
	local target=$1
	meson compile -C "$out/build/$target" -j "${LIBREIOS_JOBS:-$jobs}" --ninja-args=-k,0
	meson install -C "$out/build/$target" --quiet
}

main() {
	local targets=("$@") target sim
	sim=iphonesimulator-$(uname -m)
	((${#targets[@]} > 0)) || targets=(host "$sim" iphoneos-arm64)
	for target in "${targets[@]}"; do
		[[ $target == host || -f $here/../shell/cross/$target.ini ]] || die "unknown target: $target"
	done
	mkdir -p "$out/build" "$out/no-pkgconfig"
	if [[ ! -x $out/tools/bin/meson ]]; then
		python3 -m venv "$out/tools"
		"$out/tools/bin/pip" -q install meson==1.13.1 ninja packaging
	fi
	# the installation of GLib for iOS runs tools of this Mac's GLib
	export PATH=$out/tools/bin:$out/prefix/host/bin:$PATH
	command -v pkg-config >/dev/null || die "pkg-config is not installed (brew install pkgconf)"
	printf "[properties]\npkg_config_libdir = ['%s']\n" "$out/no-pkgconfig" >"$out/pkgconfig.ini"
	fetch_certificates
	# downloads share one directory: configure one target after the other
	for target in "${targets[@]}"; do
		printf 'configure %s\n' "$target"
		setup_target "$target" >"$out/build/$target-setup.log" 2>&1 ||
			die "configuring $target failed; see $out/build/$target-setup.log"
	done
	for target in "${targets[@]}"; do
		printf 'build %s\n' "$target"
		build_target "$target" >"$out/build/$target.log" 2>&1 ||
			die "building $target failed; see $out/build/$target.log"
	done
}

main "$@"
