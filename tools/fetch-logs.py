"""Downloads the logs players sent (logserver/, names and ids already replaced with codes) into
diagnostics/uploads/<install code>/<log name>, appending in upload order. Remembers the last row it fetched.

    python -I tools/fetch-logs.py
    python -I tools/fetch-logs.py --report 42      a player's problem report, by the number the player was shown, into diagnostics/reports/42/
    python -I tools/fetch-logs.py --report         all there are: number, day, release, kind, what it is about
    python -I tools/fetch-logs.py --delete 42      a player gave us his report's number and asked for it: gone on the server, and the copy here too

The read token is in %USERPROFILE%\\.ronfix-keys\\logserver.ini (READ_TOKEN=...). diagnostics/uploads/ and
diagnostics/reports/ are not in git.
"""
import json, os, shutil, sys, urllib.error, urllib.request

BASE = 'https://ronfix-logs.ronfix-logs.workers.dev'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'diagnostics', 'uploads')
STATE = os.path.join(OUT, 'last-id.txt')
REPORTS = os.path.join(ROOT, 'diagnostics', 'reports')


def token():
    with open(os.path.join(os.path.expanduser('~'), '.ronfix-keys', 'logserver.ini')) as f:
        for line in f:
            if line.startswith('READ_TOKEN='):
                return line.split('=', 1)[1].strip()
    raise SystemExit('no READ_TOKEN')


def ask(path, tok, post=False):
    req = urllib.request.Request(BASE + path, headers={'Authorization': 'Bearer ' + tok, 'User-Agent': 'RoN-Fix-fetch'}, method='POST' if post else 'GET')
    b = urllib.request.urlopen(req, timeout=60).read()
    return b.decode() if post else json.loads(b)


def reports(tok):
    last, n = 0, 0
    while rows := ask(f'/v1/reports?after={last}', tok):
        for r in rows:
            print(f"{r['id']:5}  {r['received']} UTC  release {r['release']:3}  {r['kind']:6}  from the {r['origin']:7}  {r['happened']}")
            last, n = r['id'], n + 1
    print(f'{n} reports')


def report(tok, number):
    try:
        r = ask(f'/v1/report?id={number}', tok)
    except urllib.error.HTTPError as e:
        raise SystemExit(f'there is no report {number} (they are deleted after 180 days)' if e.code == 404 else f'the server says {e.code}')
    d = os.path.join(REPORTS, str(number))
    os.makedirs(d, exist_ok=True)
    files = {}
    for p in r['parts']:  # a long one comes in several parts
        name = os.path.basename(p['file'])
        files[name] = files.get(name, '') + p['body']
    head = ''.join(f'{k}: {r[k]}\n' for k in ('id', 'received', 'release', 'kind', 'origin', 'happened'))
    files['report.txt'] = head
    for name, text in files.items():
        with open(os.path.join(d, name), 'w', encoding='utf-8', newline='') as f:
            f.write(text)
    print(head + '\n' + files.get('said.txt', '(nothing written)') + '\n\n' + os.path.relpath(d, ROOT) + ': ' + ', '.join(sorted(files)))


def delete(tok, number):
    d = os.path.join(REPORTS, str(number))
    try:
        print(ask(f'/v1/report/delete?id={number}', tok, post=True).strip() + ' on the server')
    except urllib.error.HTTPError as e:
        print(f'the server has no report {number}' if e.code == 404 else f'NOT deleted: the server says {e.code}')
        if e.code != 404: raise SystemExit(1)
    if os.path.isdir(d):
        shutil.rmtree(d)
        print('and ' + os.path.relpath(d, ROOT) + ' here')


def main():
    if len(sys.argv) > 1:
        if sys.argv[1] not in ('--report', '--delete') or len(sys.argv) > 3 or (len(sys.argv) == 3 and not sys.argv[2].isdigit()) or (sys.argv[1] == '--delete' and len(sys.argv) != 3):
            raise SystemExit(__doc__)
        if sys.argv[1] == '--delete':
            return delete(token(), int(sys.argv[2]))
        return report(token(), int(sys.argv[2])) if len(sys.argv) == 3 else reports(token())
    os.makedirs(OUT, exist_ok=True)
    last = int(open(STATE).read()) if os.path.exists(STATE) else 0
    tok, got = token(), 0
    while True:
        rows = ask(f'/v1/logs?after={last}&limit=200', tok)
        if not rows:
            break
        for r in rows:
            d = os.path.join(OUT, r['install'])
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, r['file']), 'a', encoding='utf-8', newline='') as f:
                f.write(f"\n===== upload {r['id']} received {r['received']} UTC, release {r['release']}, offset {r['offset']}\n")
                f.write(r['body'])
            last = r['id']
            got += 1
        with open(STATE, 'w') as f:
            f.write(str(last))
    print(f'{got} new pieces; installs so far: {len([n for n in os.listdir(OUT) if os.path.isdir(os.path.join(OUT, n))])}')


if __name__ == '__main__':
    main()
