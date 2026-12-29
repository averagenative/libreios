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
readonly GLSLANG=16.7.0
readonly GLSLANG_SHA256=68b6beb0d4575fdac61b0530a46a427993543124f751fd08954048b4bf6ec04e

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

# GTK's shaders are compiled for Vulkan with glslang; "glslc" here calls it.
build_shader_compiler() {
	local work=$out/build/glslang archive=$out/build/glslang-$GLSLANG.tar.gz
	cp "$here/glslc" "$out/tools/bin/glslc"
	[[ -x $out/tools/bin/glslang ]] && return
	"$out/tools/bin/pip" -q install cmake==4.5.2
	curl -fsSL -o "$archive" "https://github.com/KhronosGroup/glslang/archive/refs/tags/$GLSLANG.tar.gz" ||
		die "cannot download glslang"
	printf '%s  %s\n' "$GLSLANG_SHA256" "$archive" | shasum -a 256 -c --quiet - || die "the checksum of glslang is wrong"
	mkdir -p "$work" && tar -xzf "$archive" -C "$work" --strip-components 1
	"$out/tools/bin/cmake" -G Ninja -S "$work" -B "$work/build" -DCMAKE_MAKE_PROGRAM="$out/tools/bin/ninja" \
		-DCMAKE_BUILD_TYPE=Release -DENABLE_OPT=OFF -DENABLE_HLSL=OFF -DGLSLANG_TESTS=OFF -DBUILD_SHARED_LIBS=OFF
	"$out/tools/bin/ninja" -C "$work/build" -j "${LIBREIOS_JOBS:-$jobs}" glslang-standalone
	cp "$work/build/StandAlone/glslang" "$out/tools/bin/glslang"
}

# No library of Homebrew can satisfy a dependency, also not when ninja runs
# meson again.
export PKG_CONFIG_LIBDIR=$out/no-pkgconfig PKG_CONFIG_PATH=

# VoiceOver needs AccessKit, which is written in Rust. Homebrew's Rust cannot
# build for iOS, rustup's can. Without it GTK apps have no VoiceOver.
export PATH=$HOME/.cargo/bin:$PATH
has_rust() {
	local triple
	triple=$(sed -n "s/^triplet = '\(.*\)'/\1/p" "$here/../shell/cross/$1.ini")
	if [[ -d $(rustc --print sysroot 2>/dev/null)/lib/rustlib/$triple/lib ]]; then
		echo enabled
	else
		printf 'no VoiceOver for %s: install rustup, then "rustup target add %s"\n' "$1" "$triple" >&2
		echo disabled
	fi
}

# The libraries keep the paths of their build, and with them the name of the
# user: an app would show both to everyone. So a library for iOS is told that it
# is in /libreios, and names its sources by short paths.
readonly APP_PREFIX=/libreios
short_paths() {
	local cargo=${CARGO_HOME:-$HOME/.cargo} flags
	flags="'-ffile-prefix-map=$here=toolchain', '-ffile-prefix-map=$out=libreios'"
	# the arguments of ios.ini too: this file comes after it
	flags="['-Werror=unguarded-availability', $flags]"
	printf '[built-in options]\nc_args = %s\nobjc_args = %s\ncpp_args = %s\n' "$flags" "$flags" "$flags" >"$out/paths.ini"
	export CARGO_ENCODED_RUSTFLAGS
	printf -v CARGO_ENCODED_RUSTFLAGS -- '--remap-path-prefix=%s=cargo\x1f--remap-path-prefix=%s=toolchain\x1f--remap-path-prefix=%s=libreios' \
		"$cargo" "$here" "$out"
}

setup_target() {
	local target=$1 build=$out/build/$1 prefix=$APP_PREFIX options=()
	[[ -f $build/build.ninja ]] && return
	if [[ $target == host ]]; then
		prefix=$out/prefix/host
		options=(--native-file "$here/host.ini")
	else
		options=(--cross-file "$out/pkgconfig.ini"
			--cross-file "$here/../shell/cross/$target.ini"
			--cross-file "$here/../shell/cross/ios.ini"
			--cross-file "$out/paths.ini"
			-Dpkgconfig.relocatable=true
			"-Dgtk:accesskit=$(has_rust "$target")")
	fi
	meson setup "$build" "$here" --prefix "$prefix" --libdir lib \
		"${options[@]}"
}

build_target() {
	local target=$1
	meson compile -C "$out/build/$target" -j "${LIBREIOS_JOBS:-$jobs}" --ninja-args=-k,0
	if [[ $target == host ]]; then
		meson install -C "$out/build/$target" --quiet
	else
		# what goes to /libreios arrives in the prefix of the target
		mkdir -p "$out/stage/$target" "$out/prefix/$target"
		ln -sfn "$out/prefix/$target" "$out/stage/$target$APP_PREFIX"
		meson install -C "$out/build/$target" --quiet --destdir "$out/stage/$target"
	fi
}

configure_target() {
	printf 'configure %s\n' "$1"
	setup_target "$1" >"$out/build/$1-setup.log" 2>&1 ||
		die "configuring $1 failed; see $out/build/$1-setup.log"
}

compile_target() {
	printf 'build %s\n' "$1"
	build_target "$1" >"$out/build/$1.log" 2>&1 ||
		die "building $1 failed; see $out/build/$1.log"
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
	short_paths
	fetch_certificates
	printf 'build the shader compiler\n'
	build_shader_compiler >"$out/build/glslang.log" 2>&1 || die "building glslang failed; see $out/build/glslang.log"
	# iOS is configured with the tools of this Mac's GLib, so those come first
	for target in "${targets[@]}"; do
		if [[ $target == host ]]; then
			configure_target host
			compile_target host
		fi
	done
	# downloads share one directory: configure one target after the other
	for target in "${targets[@]}"; do
		[[ $target == host ]] || configure_target "$target"
	done
	for target in "${targets[@]}"; do
		[[ $target == host ]] || compile_target "$target"
	done
}

main "$@"
