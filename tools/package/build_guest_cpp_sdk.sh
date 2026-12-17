#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "Usage: $0 <empty-output-directory>" >&2
  exit 2
fi

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pxa_system_dir="$(cd "$script_dir/../.." && pwd)"
output_dir="$(realpath -m -- "$1")"
if [[ -d "$output_dir" ]] && [[ -n "$(ls -A "$output_dir")" ]]; then
  echo "SDK output directory must be empty: $output_dir" >&2
  exit 2
fi

wamrc_bin="${WAMRC:-}"
if [[ -z "$wamrc_bin" ]]; then
  wamrc_bin="$("$script_dir/build_wamrc.sh")"
fi
if [[ ! -x "$wamrc_bin" ]]; then
  echo "WAMRC is not executable: $wamrc_bin" >&2
  exit 1
fi

s31_bin="$(PYTHONPATH="$pxa_system_dir/tools${PYTHONPATH:+:$PYTHONPATH}" "${PYTHON:-python3}" - "$pxa_system_dir" <<'PY'
from pathlib import Path
from pxa_tools.project import esp32s31_compiler
import sys
print(esp32s31_compiler(Path(sys.argv[1])))
PY
)"
mkdir -p "$output_dir/sdk" "$output_dir/tools/package" \
  "$output_dir/tools/wamr" "$output_dir/tools/i18n" \
  "$output_dir/spec/draft/tools" "$output_dir/spec/draft/golden" \
  "$output_dir/config" "$output_dir/bin"
cp -R "$pxa_system_dir/sdk/guest-cpp" "$output_dir/sdk/"
cp -R "$pxa_system_dir/sdk/guest-c" "$output_dir/sdk/"
cp -R "$pxa_system_dir/sdk/cmake" "$output_dir/sdk/"
for tool in package_app.sh resolve_wasi_sdk.sh \
  verify_wasm_core_imports.py verify_wasm_memory.py \
  build_package_manifest.py build_pxa_container.py \
  build_pxa_provenance.py compile_resources.py protocol_metadata.py publisher_profile.py; do
  cp "$script_dir/$tool" "$output_dir/tools/package/$tool"
done
cp "$pxa_system_dir/tools/wamr/metadata.py" "$output_dir/tools/wamr/"
for tool in compile_catalog.py message_compiler.py plural_rules.py; do
  cp "$pxa_system_dir/tools/i18n/$tool" "$output_dir/tools/i18n/"
done
cp -R "$pxa_system_dir/tools/i18n/cldr" "$output_dir/tools/i18n/"
cp "$pxa_system_dir"/spec/draft/pxa-*.json "$output_dir/spec/draft/"
cp "$pxa_system_dir/spec/draft/tools/generate_service_codecs.py" \
  "$output_dir/spec/draft/tools/"
cp "$pxa_system_dir/spec/draft/golden/device-runtime-info.json" \
  "$output_dir/spec/draft/golden/"
cp "$pxa_system_dir/config/wamr.json" "$output_dir/config/"
cp "$pxa_system_dir/config/aot-targets.json" "$output_dir/config/"
cp "$wamrc_bin" "$output_dir/bin/wamrc"
cp "$s31_bin" "$output_dir/bin/wamrc-esp32s31"
# Preserve the licenses for both static backends in source SDK exports.
licenses="$output_dir/licenses"
mkdir -p "$licenses"
cache="${PXA_WAMR_CACHE_DIR:-$pxa_system_dir/.pxa}"
metadata="$pxa_system_dir/tools/wamr/metadata.py"
base_commit="$("${PYTHON:-python3}" "$metadata" llvm.commit)"
s31_commit="$("${PYTHON:-python3}" "$metadata" llvm_esp32s31.commit)"
base_src="${PXA_WAMR_LLVM_DIR:-$cache/llvm-$base_commit}"
s31_src="${PXA_WAMR_S31_LLVM_DIR:-$cache/llvm-s31-$s31_commit}"
copy_notice() {
  local src="$1" name="$2"
  if [[ ! -f "$src" ]]; then src="$pxa_system_dir/licenses/$name"; fi
  cp "$src" "$licenses/$name"
}
copy_notice "${PXA_WAMR_SOURCE_DIR:-$pxa_system_dir/wamr}/LICENSE" WAMR.txt
copy_notice "$base_src/llvm/LICENSE.TXT" LLVM.txt
copy_notice "$s31_src/llvm/LICENSE.TXT" ESP32-S31-llvm.txt
copy_notice "$s31_src/libc/LICENSE.TXT" ESP32-S31-libc.txt
cp -R "$pxa_system_dir/tools/pxa_tools" "$output_dir/tools/"
cp "$script_dir/linear_memory.py" "$output_dir/tools/package/"
cp "$pxa_system_dir/VERSION" "$output_dir/VERSION"

echo "PXA SDK source export (manual host dependencies): $output_dir"
