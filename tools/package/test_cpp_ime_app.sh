#!/usr/bin/env bash
set -euo pipefail
if [[ $# -ne 3 && ! ( $# -eq 4 && "$4" == --single-character-provider ) ]]; then
  echo "Usage: $0 <pxsys_ime_test> <signed-provider-directory> <publisher-private-key> [--single-character-provider]" >&2
  exit 2
fi
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pxa_system_dir="$(cd "$script_dir/../.." && pwd)"
work_dir="$(mktemp -d "${TMPDIR:-/tmp}/pxa-cpp-ime.XXXXXX")"
trap 'rm -rf "$work_dir"' EXIT
openssl pkey -in "$3" -pubout -outform DER -out "$work_dir/publisher.der"
PXA_APP_SOURCE_ROOT="$pxa_system_dir/sdk/guest-cpp/examples" \
PXA_SIGNING_KEY="$3" PXA_PACKAGE_OUTPUT_ROOT="$work_dir" \
  bash "$script_dir/package_app.sh" system-input simulator "$work_dir/pxa-system-input"
mkdir -p "$work_dir/state" "$work_dir/captures" "$work_dir/store"
mode=()
failures=(corrupt-dictionary corrupt-signature missing-dictionary extra-file symlink-dictionary hardlink-dictionary)
test_file=assets/dict_pinyin.dat
if [[ $# -eq 4 ]]; then
  mode=(--single-character-provider)
  failures=(corrupt-artifact corrupt-signature missing-artifact extra-file symlink-artifact hardlink-artifact)
  test_file="$(python3 - "$2" <<'PYTHON'
from pathlib import Path
import sys
root=Path(sys.argv[1])
print(sorted((root/'artifacts').glob('provider.*'))[0].relative_to(root))
PYTHON
)"
fi
app_id="$(PYTHONPATH="$script_dir" python3 - "$2/manifest.pxm" <<'PYTHON'
from pathlib import Path
from sys import argv
from build_pxa_container import records
print(next(value.decode('ascii') for tag, value in records(Path(argv[1]).read_bytes()[12:]) if tag == 2))
PYTHON
)"
installer=("$(dirname "$1")/pxsys_package_installer" --storage-root "$work_dir/store"
           --expected-id "$app_id" --publisher-key "$work_dir/publisher.der")
receipt="$("${installer[@]}" --source "$2")"
installed="${receipt#*;root=}"
installed="${installed%;disposition=*}"
test -f "$installed/manifest.pxm"
# Only touch the installation made inside this fixture. Missing install-time
# inputs must not slow down or prevent use of a working installed provider.
mv "$installed/signature.pxs" "$work_dir/installed-signature.pxs"
unused=("$installed"/artifacts/main.*)
if [[ -f "${unused[0]}" ]]; then mv "${unused[0]}" "$work_dir/unused-ui-artifact"; fi
"$1" "$work_dir/pxa-system-input" "$work_dir/publisher.der" "$installed" "$work_dir/state" "$work_dir/captures" "${mode[@]}"
if [[ -f "$work_dir/unused-ui-artifact" ]]; then mv "$work_dir/unused-ui-artifact" "${unused[0]}"; fi
mv "$work_dir/installed-signature.pxs" "$installed/signature.pxs"
for failure in "${failures[@]}"; do
  cp -R "$2" "$work_dir/$failure"
  if [[ "$failure" == corrupt-dictionary || "$failure" == corrupt-artifact ]]; then
    # Same-size corruption must fail SHA256, rather than only a size check.
    python3 - "$work_dir/$failure/$test_file" <<'PY'
import pathlib, sys
path = pathlib.Path(sys.argv[1])
with path.open('r+b') as file:
    byte = file.read(1)
    file.seek(0)
    file.write(bytes([byte[0] ^ 1]))
PY
  elif [[ "$failure" == corrupt-signature ]]; then
    python3 - "$work_dir/$failure/signature.pxs" <<'PY'
import pathlib, sys
path = pathlib.Path(sys.argv[1])
data = bytearray(path.read_bytes()); data[-1] ^= 1; path.write_bytes(data)
PY
  elif [[ "$failure" == extra-file ]]; then
    printf 'unsigned' > "$work_dir/$failure/extra.txt"
  elif [[ "$failure" == symlink-dictionary || "$failure" == hardlink-dictionary ||
          "$failure" == symlink-artifact || "$failure" == hardlink-artifact ]]; then
    rm "$work_dir/$failure/$test_file"
    if [[ "$failure" == symlink-dictionary || "$failure" == symlink-artifact ]]; then
      ln -s "$2/$test_file" "$work_dir/$failure/$test_file"
    else
      cp "$2/$test_file" "$work_dir/$failure/dictionary-alias"
      ln "$work_dir/$failure/dictionary-alias" "$work_dir/$failure/$test_file"
      # Keep the second link outside the inventory directory.
      mv "$work_dir/$failure/dictionary-alias" "$work_dir/hardlink-alias"
    fi
  else
    rm "$work_dir/$failure/$test_file"
  fi
  if "${installer[@]}" --source "$work_dir/$failure"; then
    echo "Installer accepted $failure" >&2
    exit 1
  fi
done
# A required file that cannot be loaded still takes the native fallback path.
rm "$installed/$test_file"
"$1" "$work_dir/pxa-system-input" "$work_dir/publisher.der" \
  "$installed" "$work_dir/state" "$work_dir/captures" --expect-load-failure "${mode[@]}"
