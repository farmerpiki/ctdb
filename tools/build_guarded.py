"""Build with the ~/oomfence memory guard and Ninja memory-aware admission.

Configure the CMake build tree first. Compiler/build outputs remain in its chosen
location; the default build symlink resolves into /tmp. CTDB_OOMFENCE overrides
binary discovery for installations using another build directory.
"""
import argparse
import os
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build-dir',type=Path,default=ROOT/'build/modules')
parser.add_argument('--jobs',type=int,default=4)
parser.add_argument('--load',type=int,default=4)
parser.add_argument('--pressure-mib',type=int,default=3072)
parser.add_argument('--target',action='append',default=[])
parser.add_argument('--fence',type=Path)
args=parser.parse_args()
if min(args.jobs,args.load,args.pressure_mib)<=0:parser.error('jobs, load and pressure must be positive')
if args.fence is None:
    candidates=[Path(os.environ['CTDB_OOMFENCE'])] if 'CTDB_OOMFENCE' in os.environ else [Path('/tmp/oomfence-build/oomfence'),Path.home()/'.local/bin/oomfence']
    args.fence=next((path for path in candidates if path.is_file() and os.access(path,os.X_OK)),None)
if args.fence is None:parser.error('build ~/oomfence in /tmp/oomfence-build, or set CTDB_OOMFENCE')
build=args.build_dir.resolve()
if not (build/'CMakeCache.txt').is_file():parser.error(f'configure the CMake build tree first: {build}')
command=[str(args.fence),'--pressure-mib',str(args.pressure_mib),'--adaptive-load',str(args.load),
         '--profile',str(build/'oomfence.profile'),'--profile-mode','enforce','--profile-unknown-mib','1536',
         '--','cmake','--build',str(build),'--parallel',str(args.jobs)]
if args.target:command+=['--target',*args.target]
command+=['--','-l',str(args.load)]
os.execv(str(args.fence),command)
