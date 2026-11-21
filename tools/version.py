#!/usr/bin/env python3
"""The mod's version, v0.A.B.C.D, kept in VERSION at the repository's root and bumped by every commit.

  A  the roadmap version (docs/Ultimate Marvel vs Super Capcom 2.md: v0.6 is the training mode)
  B  major changes: a new system or roadmap item
  C  minor changes: any other feature or change of behaviour
  D  everything else: bug fixes, docs, build, refactors, tests and chores

A bump sets the numbers after it to 0; none of them carries into the one before.

  python tools/version.py                 prints the version
  python tools/version.py bump KIND       KIND: roadmap, major, minor or fix; writes VERSION and prints it
  python tools/version.py tag             tags HEAD with the version, after checking its subject starts with it

A commit bumps VERSION in the same commit, its subject starts with the new version ("v0.6.16.5.0 feat: ..."), and
after it is made, `tag` gives it the version's tag. A tag that exists already (another branch took the number) is
an error: nothing is overwritten.
"""

import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATH = os.path.join(ROOT, 'VERSION')
FORM = re.compile(r'^v0\.(\d+)\.(\d+)\.(\d+)\.(\d+)$')
KINDS = ('roadmap', 'major', 'minor', 'fix')


def read():
    with open(PATH, encoding='ascii') as f:
        text = f.read().strip()
    m = FORM.match(text)
    if m is None:
        sys.exit('version.py: VERSION holds %r, not v0.A.B.C.D' % text)
    return [int(n) for n in m.groups()]


def show(v):
    return 'v0.%d.%d.%d.%d' % tuple(v)


def git(*args):
    return subprocess.run(['git', '-C', ROOT] + list(args), capture_output=True, text=True, encoding='utf-8')


def main():
    args = sys.argv[1:]
    if not args:
        print(show(read()))
    elif len(args) == 2 and args[0] == 'bump' and args[1] in KINDS:
        v = read()
        i = KINDS.index(args[1])
        v = v[:i] + [v[i] + 1] + [0] * (3 - i)
        with open(PATH, 'w', encoding='ascii', newline='\n') as f:
            f.write(show(v) + '\n')
        print(show(v))
    elif args == ['tag']:
        v = show(read())
        subject = git('log', '-1', '--format=%s').stdout.strip()
        if not subject.startswith(v + ' '):
            sys.exit('version.py: HEAD\'s subject does not start with %s: %s' % (v, subject))
        r = git('tag', v)
        if r.returncode != 0:
            sys.exit('version.py: could not tag %s: %s' % (v, r.stderr.strip()))
        print(v)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
