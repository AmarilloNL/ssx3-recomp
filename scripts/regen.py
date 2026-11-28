"""Regenerate src/recomp/gen from the game's default.xbe.

    py -3 scripts/regen.py [--full] [--xbe <default.xbe>] [--toolkit <xboxrecomp>]

  --full     also re-run the analysis (after changing config/seed_functions.json)
  --xbe      the XBE to lift (default game-dump/xbox-eu/default.xbe)
  --toolkit  the xboxrecomp toolkit (default tools/xboxrecomp)

Only files whose contents changed are copied, so the next build is
incremental. Needs the toolkit in tools/xboxrecomp (its Python tools).
"""
import argparse
import filecmp
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def run(args, cwd):
    """Run one toolkit step; its own output, less the per-file noise."""
    p = subprocess.run([sys.executable, "-m"] + args, cwd=cwd, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True, errors="replace")
    lines = [l for l in p.stdout.splitlines() if "gen-tmp" not in l]
    for l in lines[-3:]:
        print(l)
    if p.returncode:
        sys.exit("%s failed (exit %d)" % (args[0], p.returncode))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--full", action="store_true")
    ap.add_argument("--xbe", default=os.path.join(ROOT, "game-dump", "xbox-eu", "default.xbe"))
    ap.add_argument("--toolkit", default=os.path.join(ROOT, "tools", "xboxrecomp"),
                    help="the xboxrecomp toolkit (default tools/xboxrecomp)")
    a = ap.parse_args()
    xbe = os.path.abspath(a.xbe)
    tools = os.path.abspath(a.toolkit)
    tmp = os.path.join(ROOT, "build", "gen-tmp")
    gen = os.path.join(ROOT, "src", "recomp", "gen")

    if a.full:
        analysis = os.path.join(os.path.dirname(xbe), "default_analysis.json")
        run(["tools.xbe_parser", xbe, "--json", analysis], tools)
        run(["tools.disasm", xbe, "--force", "--seed-functions",
             os.path.join(ROOT, "config", "seed_functions.json")], tools)
        run(["tools.func_id", xbe], tools)
        run(["tools.abi_analysis", xbe], tools)

    shutil.rmtree(tmp, ignore_errors=True)
    run(["tools.recomp", xbe, "--all", "--split", "250", "--back-edge-yield",
         "--game-name", "SSX 3", "--gen-dir", tmp,
         "--exclude-manual", os.path.join(ROOT, "src", "recomp_manual.c")], tools)
    os.makedirs(gen, exist_ok=True)
    for name in sorted(os.listdir(tmp)):
        src, dst = os.path.join(tmp, name), os.path.join(gen, name)
        if not os.path.exists(dst) or not filecmp.cmp(src, dst, shallow=False):
            shutil.copyfile(src, dst)
            print("changed:", name)
    for name in sorted(os.listdir(gen)):
        if not os.path.exists(os.path.join(tmp, name)):
            os.remove(os.path.join(gen, name))
            print("removed:", name)


if __name__ == "__main__":
    main()
