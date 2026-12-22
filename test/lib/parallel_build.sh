#!/usr/bin/env bash
# Shared per-object parallel build helper for host test binaries.
#
# Source this file and call `parallel_build_cxx` (and optionally `compile_c_obj`).
# Under `xargs -P`, this script also acts as its own `--compile-one` worker.
#
# Environment:
#   HOST_TEST_JOBS  Override parallel compile jobs (default: nproc).
#
# Uses ccache when installed (setting CCACHE_BASEDIR to the repo root and
# CCACHE_NOHASHDIR=1 only inside compile invocations for cross-worktree cache
# hits) and plain g++/gcc otherwise. Never skips compilation by mtime, and
# removes the target binary and object directory before compiling so a compile
# error cannot leave or link stale artifacts.

_PARALLEL_BUILD_SCRIPT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"

_parallel_build_obj_path() {
  local root_dir="${1%/}"
  local obj_dir="${2%/}"
  local src="$3"
  local rel
  if [[ "$src" == "$root_dir/"* ]]; then
    rel="${src#"$root_dir"/}"
  elif [[ "$src" == /* ]]; then
    rel="_abs/${src#/}"
  else
    rel="$src"
  fi
  printf '%s/%s.o\n' "$obj_dir" "$rel"
}

_parallel_build_jobs() {
  if [[ -n "${HOST_TEST_JOBS:-}" ]]; then
    printf '%s\n' "$HOST_TEST_JOBS"
    return
  fi
  if command -v nproc >/dev/null 2>&1; then
    nproc
  elif command -v getconf >/dev/null 2>&1; then
    getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4
  else
    echo 4
  fi
}

_parallel_build_ccache() {
  if command -v ccache >/dev/null 2>&1; then
    printf 'ccache\n'
  fi
}

# compile_c_obj <root_dir> <output_obj> <source_file> [compiler_flags...]
compile_c_obj() {
  local root_dir="$1"
  local out_obj="$2"
  local src="$3"
  shift 3
  local ccache_bin
  ccache_bin="$(_parallel_build_ccache)"
  rm -f "$out_obj"
  mkdir -p "$(dirname "$out_obj")"
  (
    cd "$root_dir"
    if [[ -n "$ccache_bin" ]]; then
      CCACHE_BASEDIR="$root_dir" CCACHE_NOHASHDIR=1 "$ccache_bin" gcc -c "$src" "$@" -o "$out_obj"
    else
      gcc -c "$src" "$@" -o "$out_obj"
    fi
  )
}

# parallel_build_cxx <root_dir> <obj_dir> <output_bin> <compile_flags_var> <link_flags_var> <sources_var>
parallel_build_cxx() {
  local root_dir="$1"
  local obj_dir="$2"
  local output_bin="$3"
  local -n _pb_compile_flags="$4"
  local -n _pb_link_flags="$5"
  local -n _pb_sources="$6"

  local jobs ccache_bin
  jobs="$(_parallel_build_jobs)"
  ccache_bin="$(_parallel_build_ccache)"

  # Remove old binary and object directory first so a compile failure can never
  # link or leave stale objects behind.
  rm -f "$output_bin"
  rm -rf "$obj_dir"
  mkdir -p "$obj_dir" "$(dirname "$output_bin")"

  local -a objs=()
  local -A dirs_seen=()
  local src obj dir
  for src in "${_pb_sources[@]}"; do
    obj="$(_parallel_build_obj_path "$root_dir" "$obj_dir" "$src")"
    objs+=("$obj")
    dir="$(dirname "$obj")"
    if [[ -z "${dirs_seen[$dir]+x}" ]]; then
      mkdir -p "$dir"
      dirs_seen["$dir"]=1
    fi
  done

  local nflags="${#_pb_compile_flags[@]}"
  (
    cd "$root_dir"
    export CCACHE_BASEDIR="$root_dir"
    export CCACHE_NOHASHDIR=1
    printf '%s\0' "${_pb_sources[@]}" | \
      xargs -0 -P "$jobs" -n 1 \
        bash "$_PARALLEL_BUILD_SCRIPT" --compile-one "$root_dir" "$obj_dir" "$ccache_bin" g++ "$nflags" "${_pb_compile_flags[@]}"
  ) || return 1

  g++ "${objs[@]}" "${_pb_link_flags[@]}" -o "$output_bin"
}

if [[ "${1:-}" == "--compile-one" ]]; then
  set -euo pipefail
  shift
  _root_dir="$1"
  _obj_dir="$2"
  _ccache_bin="$3"
  _compiler="$4"
  _nflags="$5"
  shift 5
  _flags=()
  if (( _nflags > 0 )); then
    _flags=("${@:1:$_nflags}")
  fi
  _src="${@:$((_nflags + 1)):1}"
  _obj="$(_parallel_build_obj_path "$_root_dir" "$_obj_dir" "$_src")"
  if [[ -n "$_ccache_bin" ]]; then
    "$_ccache_bin" "$_compiler" -c ${_flags[@]+"${_flags[@]}"} "$_src" -o "$_obj" || exit 255
  else
    "$_compiler" -c ${_flags[@]+"${_flags[@]}"} "$_src" -o "$_obj" || exit 255
  fi
  exit 0
fi
