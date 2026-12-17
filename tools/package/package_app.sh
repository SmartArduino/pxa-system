#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 3 ]]; then
  echo "Usage: $0 <app-directory> <esp32s3|esp32s31|simulator> <output-dir>" >&2
  echo "Optional: PXA_APP_DEFINES=NAME=VALUE,NAME2=VALUE2" >&2
  exit 2
fi

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pxa_system_dir="$(cd "$script_dir/../.." && pwd)"
app_name="$1"
package_target="$2"
output_dir="$3"
container_args=()
case "${PXA_CONTAINER_STREAM:-1}" in
  0) container_args+=(--legacy) ;;
  1) container_args+=(--streamable) ;;
  *) echo "PXA_CONTAINER_STREAM must be 0 or 1" >&2; exit 2 ;;
esac
if [[ -n "${PXA_CONTAINER_CODEC:-}" ]]; then
  container_args+=(--codec "$PXA_CONTAINER_CODEC")
fi
container_args+=(--chunk-size "${PXA_CONTAINER_CHUNK_SIZE:-4096}")
# Reject incompatible profiles before compiling or replacing existing output.
"${PYTHON:-python3}" - "$script_dir" "${container_args[@]}" <<'PYCONTAINER'
import argparse, sys
sys.path.insert(0, sys.argv[1])
from build_pxa_container import add_container_arguments, container_codec
from build_package_manifest import PackageError
parser = argparse.ArgumentParser()
add_container_arguments(parser)
try:
    container_codec(parser.parse_args(sys.argv[2:]))
except PackageError as error:
    parser.error(str(error))
PYCONTAINER
if [[ ! "$app_name" =~ ^[a-z][a-z0-9._-]{0,63}$ ]]; then
  echo "Invalid PXA App directory name: $app_name" >&2
  exit 2
fi
default_app_source_root="$pxa_system_dir/apps/pxa"
app_source_root="$(realpath -m -- "${PXA_APP_SOURCE_ROOT:-$default_app_source_root}")"
app_dir="$(realpath -m -- "$app_source_root/$app_name")"
if [[ "$app_dir" != "$app_source_root/$app_name" ]]; then
  echo "PXA App source must remain below its source root: $app_name" >&2
  exit 2
fi
cmake_bin="${CMAKE:-cmake}"
wamrc_bin="${WAMRC:-}"
private_key="${PXA_SIGNING_KEY:-$app_source_root/.dev-signing/publisher-private.pem}"
engine_abi="$("${PYTHON:-python3}" "$pxa_system_dir/tools/wamr/metadata.py" engine_abi)"
output_dir="$(realpath -m -- "$output_dir")"
default_output_root="$pxa_system_dir/out/packages"
extra_output_root="${PXA_PACKAGE_OUTPUT_ROOT:-}"
app_define_args=()
app_definitions=()
if [[ -n "${PXA_APP_DEFINES:-}" ]]; then
  IFS=',' read -r -a requested_defines <<< "$PXA_APP_DEFINES"
  for requested_define in "${requested_defines[@]}"; do
    if [[ ! "$requested_define" =~ ^[A-Za-z_][A-Za-z0-9_]*(=[0-9]+)?$ ]]; then
      echo "Invalid PXA App compile definition: $requested_define" >&2
      exit 2
    fi
    app_define_args+=("-D$requested_define")
    app_definitions+=("$requested_define")
  done
fi

output_allowed=0
for output_root in "$default_output_root" "$extra_output_root"; do
  [[ -n "$output_root" ]] || continue
  output_root="$(realpath -m -- "$output_root")"
  if [[ "$output_dir" == "$output_root/pxa-$app_name" ]]; then
    output_allowed=1
    break
  fi
done
if [[ "$output_allowed" -ne 1 ]]; then
  echo "Refusing PXA Package output outside an approved built-in root: $output_dir" >&2
  exit 2
fi

# One CPU/code-model recipe is shared with the standalone CLI.
recipe_output="$("${PYTHON:-python3}" - "$pxa_system_dir/config/aot-targets.json" "$package_target" "$app_dir/package.json" <<'PYRECIPE'
import json, sys
from pathlib import Path
sys.path.insert(0, str(Path(sys.argv[1]).parents[1] / 'tools'))
from pxa_tools.project import aot_flags, esp32s31_compiler
entry = json.load(open(sys.argv[1])).get(sys.argv[2])
if entry is None or not entry['cpu']:
    raise SystemExit('Unsupported AOT target: ' + sys.argv[2])
print(entry['cpu'])
print(entry['target'])
if sys.argv[2] == 'esp32s31':
    print(esp32s31_compiler(Path(sys.argv[1]).parents[1]))
print('\n'.join(aot_flags(json.load(open(sys.argv[3])), sys.argv[2])))
PYRECIPE
)"
mapfile -t recipe_lines <<< "$recipe_output"
aot_target="${recipe_lines[0]}"
manifest_target="${recipe_lines[1]}"
if [[ "$package_target" == esp32s31 ]]; then
  wamrc_bin="${recipe_lines[2]}"
  wamrc_extra_args=("${recipe_lines[@]:3}")
else
  wamrc_extra_args=("${recipe_lines[@]:2}")
fi


if [[ ! -f "$app_dir/package.json" ]]; then
  echo "PXA App source is incomplete: $app_dir" >&2
  exit 1
fi
if [[ ! -f "$private_key" ]]; then
  echo "PXA signing key is missing: $private_key" >&2
  exit 1
fi
wasi_sdk_dir="$("$script_dir/resolve_wasi_sdk.sh")"
clang_bin="$wasi_sdk_dir/bin/clang"
if [[ -z "$wamrc_bin" ]]; then
  if [[ -x "$pxa_system_dir/bin/wamrc" ]]; then
    wamrc_bin="$pxa_system_dir/bin/wamrc"
  elif [[ -f "$script_dir/build_wamrc.sh" ]]; then
    wamrc_bin="$($script_dir/build_wamrc.sh)"
  else
    echo "Set WAMRC to the PXA AOT compiler, or install bin/wamrc in the SDK" >&2
    exit 1
  fi
fi
if [[ ! -x "$wamrc_bin" ]]; then
  echo "wamrc is not executable: $wamrc_bin" >&2
  exit 1
fi

build_jobs="${PXA_BUILD_JOBS:-${CMAKE_BUILD_PARALLEL_LEVEL:-}}"
if [[ -z "$build_jobs" ]]; then
  build_jobs=4
  if command -v nproc >/dev/null 2>&1; then
    build_jobs="$(nproc)"
    if (( build_jobs > 8 )); then build_jobs=8; fi
  fi
fi
if [[ ! "$build_jobs" =~ ^[1-9][0-9]?$ ]] || (( build_jobs > 64 )); then
  echo "PXA_BUILD_JOBS must be an integer from 1 to 64" >&2
  exit 2
fi

work_dir="$(mktemp -d "${TMPDIR:-/tmp}/pxa-$app_name-$package_target.XXXXXX")"
trap 'rm -rf "$work_dir"' EXIT
package_dir="$work_dir/package"
mkdir -p "$package_dir/artifacts"

job_pids=()
job_names=()
job_logs=()
job_failed=0
wait_build_batch() {
  local index
  for ((index = 0; index < ${#job_pids[@]}; ++index)); do
    if ! wait "${job_pids[index]}"; then
      echo "PXA build failed: ${job_names[index]}" >&2
      job_failed=1
    fi
  done
  for ((index = 0; index < ${#job_logs[@]}; ++index)); do
    if [[ -s "${job_logs[index]}" ]]; then
      cat "${job_logs[index]}"
    fi
  done
  job_pids=()
  job_names=()
  job_logs=()
}

generated_include_dir="$work_dir/generated/include"
generated_include_args=()

component_rows="$work_dir/components.tsv"
build_settings="$work_dir/build.tsv"
# Direct packager users (including factory builds) get the same native
# default as the CLI. A portable build still opts in via artifact mode.
if [[ "${PXA_ALLOW_UNIVERSAL:-0}" != 1 ]]; then
  if [[ -n "${PXA_EXTRA_AOT_DIR:-}" ]]; then
    echo "Extra architectures require an explicit combined build (PXA_ALLOW_UNIVERSAL=1)." >&2
    exit 2
  fi
  export PXA_PACKAGE_ARTIFACT_MODE="${PXA_PACKAGE_ARTIFACT_MODE:-aot}"
fi
package_artifact_mode="${PXA_PACKAGE_ARTIFACT_MODE:-}"
if [[ -n "$package_artifact_mode" && "$package_artifact_mode" != "aot" && "$package_artifact_mode" != "wasm" ]]; then
  echo "PXA_PACKAGE_ARTIFACT_MODE must be aot or wasm" >&2
  exit 2
fi
memory_targets="${PXA_PACKAGE_MEMORY_TARGETS:-$package_target}"
if [[ "$package_artifact_mode" == wasm ]]; then memory_targets=wasm; fi
"${PYTHON:-python3}" - "$app_dir/package.json" "$build_settings" "$script_dir" "$memory_targets" > "$component_rows" <<'PYTHON'
import json
import os
import sys

metadata = json.load(open(sys.argv[1], encoding="utf-8"))
build = metadata.get("build", {"system": "direct"})
if not isinstance(build, dict) or set(build) - {"system", "source_dir", "linear_memory", "native_stack_checks"}:
    raise SystemExit(
        "build must be an object with system, optional source_dir, linear_memory, and native_stack_checks")
build_system = build.get("system", "direct")
if build_system not in ("direct", "cmake"):
    raise SystemExit("build system must be direct or cmake")
source_dir = build.get("source_dir", ".")
if not isinstance(source_dir, str) or not source_dir:
    raise SystemExit("build source_dir must be a non-empty string")
sys.path.insert(0, sys.argv[3])
from pathlib import Path
from linear_memory import memory_for_targets, targets_for_artifacts

aot_components = []
components = metadata.get("components", [{"id": "main", "source": "main.c"}])
if not isinstance(components, list) or not components:
    raise SystemExit("components must be a non-empty array")
for component in components:
    if not isinstance(component, dict):
        raise SystemExit("component must be an object")
    component_id = component.get("id")
    if not isinstance(component_id, str):
        raise SystemExit("component id is required")
    mode = os.environ.get("PXA_PACKAGE_ARTIFACT_MODE", "")
    artifact = component.get("artifact", "both")
    if artifact not in ("aot", "wasm", "both"):
        raise SystemExit("component artifact must be aot, wasm, or both")
    if mode == "wasm":
        artifact = "wasm"
    elif mode == "aot" and artifact != "wasm":
        artifact = "aot"
    if artifact != "wasm":
        aot_components.append(component_id)
    if build_system == "cmake":
        # Match DevKit: pxa_add_app(<component-id>) needs no repeated target name.
        # Explicit targets remain supported for existing pxa_main-style projects.
        target = component.get("cmake_target", component_id)
        if not isinstance(target, str) or not target:
            raise SystemExit("component cmake_target must be a non-empty string")
        if component.get("wasi") is None:
            raise SystemExit("CMake components must declare wasi metadata")
        print(f"{component_id}\t{artifact}\t{target}")
        continue
    if "source" in component and "sources" in component:
        raise SystemExit("component cannot contain both source and sources")
    sources = component.get("sources")
    if sources is None:
        sources = [component.get("source", "main.c" if component_id == "main" else None)]
    if not isinstance(sources, list) or not sources or not all(
            isinstance(source, str) and source for source in sources):
        raise SystemExit("component sources must be a non-empty string array")
    for source in sources:
        print(f"{component_id}\t{artifact}\t{source}")

targets = sys.argv[4].split(",") if aot_components else ["wasm"]
extra_dir = os.environ.get("PXA_EXTRA_AOT_DIR")
if extra_dir:
    for component_id in aot_components:
        prefix = component_id + "."
        extra_targets = [path.name[len(prefix):-4] for path in Path(extra_dir).glob(prefix + "*.aot")]
        if extra_targets:
            targets.extend(targets_for_artifacts(extra_targets))
try:
    memory = memory_for_targets(build.get("linear_memory"), targets)
except ValueError as error:
    raise SystemExit(str(error)) from error
Path(sys.argv[2]).write_text(
    f"{build_system}\t{source_dir}\t{memory.initial}\t{memory.maximum}\t"
    f"{metadata.get('min_sdk', [2, 0])[0]}\t{metadata.get('min_sdk', [2, 0])[1]}\t"
    f"{','.join(dict.fromkeys(targets))}\n", encoding="utf-8")
PYTHON

IFS=$'\t' read -r build_system build_source_dir linear_memory_initial linear_memory_maximum core_major core_minor memory_targets \
  < "$build_settings"
if [[ "$core_major" != "2" ]]; then
  echo "Core 2 is required for new packages" >&2
  exit 2
fi
if [[ "$build_system" == "direct" && -f "$app_dir/i18n/messages.yaml" ]]; then
  mapfile -t locale_catalogs < <(
    find "$app_dir/i18n" -maxdepth 1 -type f -name '*.yaml' \
      ! -name 'messages.yaml' -print | LC_ALL=C sort
  )
  "${PYTHON:-python3}" \
    "$pxa_system_dir/tools/i18n/compile_catalog.py" \
    "$app_dir/i18n/messages.yaml" "${locale_catalogs[@]}" \
    --output "$generated_include_dir/pxa_app_messages.h"
  generated_include_args=("-I$generated_include_dir")
fi

component_ids=()
declare -A component_seen=()
declare -A component_value_map=()
declare -A component_artifact_map=()
while IFS=$'\t' read -r component_id component_artifact component_value; do
  if [[ ! "$component_id" =~ ^[a-z][a-z0-9._-]{0,63}$ ]]; then
    echo "Invalid PXA Component id: $component_id" >&2
    exit 1
  fi
  if [[ "$build_system" == "cmake" ]]; then
    if [[ -n "${component_seen[$component_id]+present}" ||
          ! "$component_value" =~ ^[A-Za-z0-9_.+-]+$ ]]; then
      echo "Invalid or duplicate PXA CMake target for Component: $component_id" >&2
      exit 1
    fi
  else
    source_path="$(realpath -m -- "$app_dir/$component_value")"
    if [[ "$source_path" != "$app_dir/"* || ! -f "$source_path" ]]; then
      echo "Invalid PXA Component source: $component_value" >&2
      exit 1
    fi
    component_value="$source_path"
  fi
  if [[ -z "${component_seen[$component_id]+present}" ]]; then
    component_ids+=("$component_id")
    component_value_map["$component_id"]="$component_value"
    component_artifact_map["$component_id"]="$component_artifact"
  else
    if [[ "${component_artifact_map[$component_id]}" != "$component_artifact" ]]; then
      echo "Inconsistent artifact selection for Component: $component_id" >&2
      exit 1
    fi
    component_value_map["$component_id"]+=$'\n'"$component_value"
  fi
  component_seen["$component_id"]=1
done < "$component_rows"
if [[ ${#component_ids[@]} -eq 0 ]]; then
  echo "PXA App source has no Components: $app_dir" >&2
  exit 1
fi

# A caller may seed additional architecture AOT files here to create a single
# multi-architecture Package. The current build targets add one architecture.
if [[ -n "${PXA_EXTRA_AOT_DIR:-}" ]]; then
  if [[ ! -d "$PXA_EXTRA_AOT_DIR" ]]; then
    echo "PXA_EXTRA_AOT_DIR is not a directory: $PXA_EXTRA_AOT_DIR" >&2
    exit 1
  fi
  for component_id in "${component_ids[@]}"; do
    for artifact in "$PXA_EXTRA_AOT_DIR"/"$component_id".*.aot; do
      [[ -f "$artifact" ]] || continue
      cp "$artifact" "$package_dir/artifacts/"
    done
  done
fi

if [[ "$build_system" == "cmake" ]]; then
  cmake_source_dir="$(realpath -m -- "$app_dir/$build_source_dir")"
  if [[ "$cmake_source_dir" != "$app_dir" && "$cmake_source_dir" != "$app_dir/"* ]] ||
     [[ ! -f "$cmake_source_dir/CMakeLists.txt" ]]; then
    echo "Invalid PXA CMake source directory: $build_source_dir" >&2
    exit 1
  fi
  cmake_generator_args=()
  if [[ -z "${CMAKE_GENERATOR:-}" ]] && command -v ninja >/dev/null 2>&1; then
    cmake_generator_args=(-G Ninja)
  fi
  cmake_build_dir="$work_dir/cmake-build"
  cmake_artifact_dir="$package_dir/artifacts"
  if [[ -n "${PXA_BUILD_CACHE_DIR:-}" ]]; then
    cache_root="$(realpath -m -- "$PXA_BUILD_CACHE_DIR")"
    if [[ "$cache_root" == "$output_dir" || "$cache_root" == "$output_dir/"* ]]; then
      echo "PXA_BUILD_CACHE_DIR must be outside the Package output directory" >&2
      exit 2
    fi
    # Targets with the same memory limit can reuse the linked Wasm.
    cache_key="$(printf '%s\0' "$app_dir" "$pxa_system_dir" "$wasi_sdk_dir" "$linear_memory_initial" "$linear_memory_maximum" \
      "${CMAKE_GENERATOR:-${cmake_generator_args[*]}}" |
      sha256sum | cut -c 1-16)"
    cache_dir="$cache_root/$app_name-wasm-$cache_key"
    mkdir -p "$cache_dir"
    exec 9>"$cache_dir/.lock"
    flock 9
    cmake_build_dir="$cache_dir/cmake-build"
    cmake_artifact_dir="$cache_dir/artifacts"
    mkdir -p "$cmake_artifact_dir" "$cache_dir/generated/include"
    if [[ -f "$generated_include_dir/pxa_app_messages.h" ]]; then
      cached_header="$cache_dir/generated/include/pxa_app_messages.h"
      if ! cmp -s "$generated_include_dir/pxa_app_messages.h" "$cached_header"; then
        cp "$generated_include_dir/pxa_app_messages.h" "$cached_header"
      fi
    else
      rm -f "$cache_dir/generated/include/pxa_app_messages.h"
    fi
    generated_include_dir="$cache_dir/generated/include"
  fi
  joined_definitions="$(IFS=';'; printf '%s' "${app_definitions[*]}")"
  "$cmake_bin" "${cmake_generator_args[@]}" -S "$cmake_source_dir" \
    -B "$cmake_build_dir" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$pxa_system_dir/sdk/cmake/pxa-wasi-toolchain.cmake" \
    -DWASI_SDK_DIR="$wasi_sdk_dir" \
    -DPXA_GUEST_SDK_DIR="$pxa_system_dir/sdk/guest-c" \
    -DPXA_CPP_SDK_DIR="$pxa_system_dir/sdk/guest-cpp" \
    -DCMAKE_C_COMPILER_LAUNCHER="${PXA_COMPILER_CACHE:-}" \
    -DCMAKE_CXX_COMPILER_LAUNCHER="${PXA_COMPILER_CACHE:-}" \
    -DPXA_GENERATED_INCLUDE_DIR="$generated_include_dir" \
    -DPXA_ARTIFACT_DIR="$cmake_artifact_dir" \
    -DPXA_LINEAR_MEMORY_INITIAL="$linear_memory_initial" \
    -DPXA_LINEAR_MEMORY_MAXIMUM="$linear_memory_maximum" \
    -DPXA_APP_DEFINITIONS="$joined_definitions" \
    -DPXA_CMAKE_MODULE_DIR="$pxa_system_dir/sdk/cmake" \
    -DPxa_DIR="$pxa_system_dir/sdk/cmake" \
    -DPXA_KEEP_WASM_DEBUG="${PXA_KEEP_WASM_DEBUG:-OFF}"
  cmake_targets=()
  for component_id in "${component_ids[@]}"; do
    cmake_targets+=("${component_value_map[$component_id]}")
  done
  "$cmake_bin" --build "$cmake_build_dir" --parallel "$build_jobs" \
    --target "${cmake_targets[@]}"
  if [[ -n "${PXA_BUILD_CACHE_DIR:-}" ]]; then
    for component_id in "${component_ids[@]}"; do
      cp "$cmake_artifact_dir/$component_id.wasm" "$package_dir/artifacts/"
    done
    flock -u 9
    exec 9>&-
  fi
else
  wasm_debug_link_args=()
  case "${PXA_KEEP_WASM_DEBUG:-OFF}" in
    1|ON|on|TRUE|true|YES|yes) ;;
    0|OFF|off|FALSE|false|NO|no) wasm_debug_link_args=(-Wl,--strip-debug) ;;
    *) echo "PXA_KEEP_WASM_DEBUG must be ON or OFF" >&2; exit 2 ;;
  esac
  linear_memory_link_args=()
  if [[ "$linear_memory_initial" -ne 0 ]]; then
    linear_memory_link_args+=("-Wl,--initial-memory=$linear_memory_initial")
  fi
  if [[ "$linear_memory_maximum" -ne 0 ]]; then
    linear_memory_link_args+=("-Wl,--max-memory=$linear_memory_maximum")
  fi
  for component_id in "${component_ids[@]}"; do
    readarray -t component_sources <<< "${component_value_map[$component_id]}"
    object_dir="$work_dir/objects/$component_id"
    mkdir -p "$object_dir"
    component_objects=()
    job_failed=0
    for ((source_index = 0; source_index < ${#component_sources[@]}; ++source_index)); do
      object_path="$object_dir/$source_index.o"
      component_objects+=("$object_path")
      compile_log="$object_dir/$source_index.log"
      "$clang_bin" --target=wasm32-unknown-unknown -O3 -ffreestanding -fno-builtin -nostdlib \
        -I"$pxa_system_dir/sdk/guest-c/include" \
        -I"${PXA_APP_COMMON_DIR:-$app_source_root/common}" \
        "${generated_include_args[@]}" \
        "${app_define_args[@]}" \
        -c "${component_sources[source_index]}" -o "$object_path" \
        >"$compile_log" 2>&1 &
      job_pids+=("$!")
      job_names+=("${component_sources[source_index]}")
      job_logs+=("$compile_log")
      if (( ${#job_pids[@]} >= build_jobs )); then wait_build_batch; fi
    done
    if (( ${#job_pids[@]} )); then wait_build_batch; fi
    if (( job_failed )); then exit 1; fi
    "$clang_bin" --target=wasm32-unknown-unknown -nostdlib \
      -Wl,--no-entry \
      -Wl,--allow-undefined-file="$pxa_system_dir/sdk/guest-c/pxa-imports.txt" \
      -Wl,--export=pxa_app_start \
      -Wl,--export=pxa_app_on_event -Wl,--export=pxa_app_stop \
      -Wl,--export=__heap_base -Wl,--export=__data_end \
      -Wl,--export-if-defined=malloc -Wl,--export-if-defined=free \
      "${wasm_debug_link_args[@]}" \
      "${linear_memory_link_args[@]}" \
      "${component_objects[@]}" -o "$package_dir/artifacts/$component_id.wasm"
  done
fi

for component_id in "${component_ids[@]}"; do
  if [[ ! -f "$package_dir/artifacts/$component_id.wasm" ]]; then
    echo "PXA build did not produce artifacts/$component_id.wasm" >&2
    exit 1
  fi
  if [[ "$linear_memory_maximum" -ne 0 ]]; then
    "${PYTHON:-python3}" "$script_dir/verify_wasm_memory.py" \
      "$package_dir/artifacts/$component_id.wasm" \
      --maximum-bytes "$linear_memory_maximum" --initial-bytes "$linear_memory_initial"
  fi
  "${PYTHON:-python3}" "$script_dir/verify_wasm_core_imports.py" \
    "$package_dir/artifacts/$component_id.wasm" \
    --core-major "$core_major" --core-minor "$core_minor" \
    --manifest-source "$app_dir/package.json" \
    --component-id "$component_id"
done

job_failed=0
for component_id in "${component_ids[@]}"; do
  if [[ "${component_artifact_map[$component_id]}" == "wasm" ]]; then continue; fi
  aot_log="$work_dir/aot-$component_id.log"
  "$wamrc_bin" --target="$aot_target" "${wamrc_extra_args[@]}" \
    -o "$package_dir/artifacts/$component_id.$manifest_target.aot" \
    "$package_dir/artifacts/$component_id.wasm" >"$aot_log" 2>&1 &
  job_pids+=("$!")
  job_names+=("AOT $component_id")
  job_logs+=("$aot_log")
  if (( ${#job_pids[@]} >= build_jobs )); then wait_build_batch; fi
done
if (( ${#job_pids[@]} )); then wait_build_batch; fi
if (( job_failed )); then exit 1; fi
for component_id in "${component_ids[@]}"; do
  if [[ "${component_artifact_map[$component_id]}" == "aot" ]]; then
    rm "$package_dir/artifacts/$component_id.wasm"
  fi
done

asset_dir="$app_dir/assets-$package_target"
if [[ ! -d "$asset_dir" ]]; then
  asset_dir="$app_dir/assets"
fi
if [[ -d "$asset_dir" ]]; then
  cp -R "$asset_dir" "$package_dir/assets"
fi
"${PYTHON:-python3}" "$script_dir/compile_resources.py" "$app_dir" "$package_dir"
manifest_mode_args=()
if [[ -n "$package_artifact_mode" ]]; then
  manifest_mode_args=(--artifact-mode "$package_artifact_mode")
fi
"${PYTHON:-python3}" "$script_dir/build_package_manifest.py" \
  "$app_dir/package.json" "$package_dir" "$private_key" \
  "$manifest_target" "$engine_abi" "${manifest_mode_args[@]}" --memory-targets "$memory_targets"

mkdir -p "$output_dir"
find "$output_dir" -mindepth 1 -maxdepth 1 -exec rm -rf -- {} +
cp -R "$package_dir"/. "$output_dir"/

container_output="${PXA_CONTAINER_OUTPUT:-${output_dir}.pxa}"
"${PYTHON:-python3}" "$script_dir/build_pxa_container.py" \
  "$package_dir" "$private_key" "$container_output" "${container_args[@]}"

provenance_output="${PXA_PROVENANCE_OUTPUT:-${container_output}.provenance.json}"
PXA_RESOLVED_CLANG="$clang_bin" PXA_RESOLVED_WAMRC="$wamrc_bin" \
PXA_RESOLVED_WASI_SDK="$wasi_sdk_dir" \
"${PYTHON:-python3}" "$script_dir/build_pxa_provenance.py" \
  "$package_dir" "$container_output" "$app_dir/package.json" \
  "$manifest_target" "$engine_abi" "$provenance_output"
