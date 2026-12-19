#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "$0")" && pwd)"
cd "$here"
bash smoke.sh "$1"
python3 -B -I pilot.py --help >/dev/null
python3 -B test_pilot.py
python3 -B test_pilot_cleanup.py
python3 -B test_geometry_wire.py
python3 -B test_frame_geometry.py
python3 -B test_window_pilot.py
python3 -B -m unittest -q test_nui_status.py test_launch_diagnostics.py
swiftc -typecheck NuiPilot.swift
scratch="$(mktemp -d /tmp/vimp-nui-logic.XXXXXX)"
trap 'rm -rf -- "$scratch"' EXIT
clang -Wall -Wextra -Werror -c VIProcessIdentity.c -o "$scratch/identity.o"
swiftc -parse-as-library StartupPrompt.swift "$scratch/identity.o" -o "$scratch/startup-prompt" -framework AppKit -framework ScreenCaptureKit -framework Vision
"$scratch/startup-prompt" --self-test
swiftc -parse-as-library PairedNUICapture.swift -o "$scratch/nui-pair" -framework AppKit -framework ScreenCaptureKit -framework ImageIO -framework UniformTypeIdentifiers -framework AVFoundation
"$scratch/nui-pair" --self-test
cp test_window_follow.swift "$scratch/main.swift"
swiftc GameWindowFollower.swift "$scratch/main.swift" -o "$scratch/window-policy" -framework AppKit
"$scratch/window-policy"
python3 - "$here/Host.swift" "$scratch/ModalFocus.swift" <<'PY'
from pathlib import Path
import sys
data=Path(sys.argv[1]).read_text()
Path(sys.argv[2]).write_text(data[:data.index('import Cocoa')])
PY
cp test_modal_focus.swift "$scratch/main.swift"
swiftc "$scratch/ModalFocus.swift" "$scratch/main.swift" -o "$scratch/modal-policy"
"$scratch/modal-policy"

python3 - "$here/Host.swift" "$scratch/ViewportProof.swift" <<'PYEOF'
from pathlib import Path
import sys
s=Path(sys.argv[1]).read_text()
Path(sys.argv[2]).write_text("import Cocoa\nimport Darwin\n"+s[s.index("struct Params {"):s.index("func attach(_ path:")])
PYEOF
cp test_deferred_viewport.swift "$scratch/main.swift"
swiftc GameWindowFollower.swift "$scratch/ViewportProof.swift" "$scratch/main.swift" -o "$scratch/viewport-wire" -framework AppKit
"$scratch/viewport-wire"
