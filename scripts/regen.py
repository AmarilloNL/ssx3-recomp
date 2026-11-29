"""Regenerate src/recomp/gen from the game's default.xbe.

    py -3 scripts/regen.py [--full] [--xbe <default.xbe>] [--toolkit <xboxrecomp>]

  --full     also re-run the analysis (after changing a config/seed_functions*.json, or the release)
  --xbe      the XBE to lift (default game-dump/xbox-eu/default.xbe)
  --toolkit  the xboxrecomp toolkit (default tools/xboxrecomp)

The release (Europe, USA) is known by the XBE's SHA-1: it picks the seed functions and
src/release/<release>.c, the hooks under that release's function names, which the recompiler reads
and the build compiles (src/recomp/gen/ssx3_release.c includes it).

Only files whose contents changed are copied, so the next build is
incremental. Needs the toolkit in tools/xboxrecomp (its Python tools).
"""
import argparse
import filecmp
import hashlib
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# default.xbe SHA-1 -> (release file in src/release, seed functions in config). The same table as
# $Supported in scripts/build-ssx3.ps1 and scripts/prepare.ps1.
RELEASES = {
    "1ad088aae763854a54a3f61dc53b13b972debdd1": ("europe", "seed_functions.json"),
    "f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab": ("usa", "seed_functions-usa.json"),
}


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

    with open(xbe, "rb") as f:
        sha = hashlib.sha1(f.read()).hexdigest()
    if sha not in RELEASES:
        sys.exit("%s (SHA-1 %s) isn't a release this port supports" % (xbe, sha))
    release, seeds = RELEASES[sha]
    manual = os.path.join(ROOT, "src", "release", release + ".c")
    # Compiled with the generated code; the include is relative to src/recomp/gen.
    stub = '/* scripts/regen.py: the release this code was generated from */\n#include "../../release/%s.c"\n' % release
    old = os.path.join(gen, "ssx3_release.c")
    if not a.full and (not os.path.exists(old) or open(old).read() != stub):
        sys.exit("The XBE is another release than the generated code's: run again with --full.")
    print("Release:", release)

    if a.full:
        analysis = os.path.join(os.path.dirname(xbe), "default_analysis.json")
        run(["tools.xbe_parser", xbe, "--json", analysis], tools)
        run(["tools.disasm", xbe, "--force", "--seed-functions", os.path.join(ROOT, "config", seeds)], tools)
        run(["tools.func_id", xbe], tools)
        run(["tools.abi_analysis", xbe], tools)

    shutil.rmtree(tmp, ignore_errors=True)
    run(["tools.recomp", xbe, "--all", "--split", "250", "--back-edge-yield",
         "--game-name", "SSX 3", "--gen-dir", tmp, "--exclude-manual", manual], tools)
    with open(os.path.join(tmp, "ssx3_release.c"), "w", newline="\n") as f:
        f.write(stub)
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
