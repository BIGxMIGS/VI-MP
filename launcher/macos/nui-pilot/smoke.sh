#!/usr/bin/env bash
# Exercise the real resource assets through the private bridge, without launching the game.
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")" && pwd)"
assets="$(cd -- "$1" && pwd)"
work="$(mktemp -d /tmp/vimp-nui-pilot-smoke.XXXXXX)"
trap 'rm -rf -- "$work"' EXIT
cp "$root/"{broker.py,test_broker.py,prepare.py,test_derby_e2e.py,test_deferred_e2e.py} "$work/"
cp "$root/Host.swift" "$work/Template.swift"
cp "$root/GameWindowFollower.swift" "$work/"
cd -- "$work"
python3 -B test_broker.py
python3 -B prepare.py
mv Host.swift main.swift
swiftc main.swift GameWindowFollower.swift -o Host -framework AppKit -framework WebKit
python3 -B test_derby_e2e.py "$assets"
python3 -B test_deferred_e2e.py
