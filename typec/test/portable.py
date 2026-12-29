"""Offline replay with no OS log sources or device identifiers."""
from pathlib import Path
import subprocess
import sys

from lifetime import series
from timeline import check, feed, load_cases, simulate
from variations import check_traces


def main(exe):
    cases = load_cases()
    expected = {}
    for name, (events, ref) in cases.items():
        check(simulate(exe, feed(events)) == ref, name)
        check(simulate(exe, feed(events, redact=True)) == ref, name + ' without mode data')
        expected[name] = ref
    for name in ('case-01', 'case-02'):
        check([row[1] for row in expected[name]] == [4, 8], name + ' baseline')
    for name in ('case-24', 'case-26'):
        check(not expected[name], name + ' controller overlap')
    changes = sum(check_traces(cases, exe, expected).values())
    controls = series(cases, exe)
    for mode in ('inventory', 'race', 'regfail', 'enumfail', 'workfail'):
        subprocess.run([str(exe), mode], check=True)
    check((len(cases), changes, len(controls)) == (38, 650, 40), 'coverage')
    nonempty = sum(bool(rows) for rows, _ in cases.values())
    check(nonempty == 28, 'nonempty scenarios')
    print('PASS', len(cases), 'scenarios,', nonempty, 'with actions,',
          changes, 'mutations,', len(controls), 'lifetime controls, 5 startup tests')


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve())
