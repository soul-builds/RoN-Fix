"""Looking after the comments, when wanted: the page moderates itself, this is for answering and for what it got wrong.
Needs wrangler signed in to the account that runs the comments (npx wrangler login).

    python admin.py list            the newest 40, shown and waiting
    python admin.py held            what waits, with the reason
    python admin.py approve 12      show it, and reports no longer hide it
    python admin.py hide 12         take it off the page
    python admin.py delete 12       remove it for good, with its answers (for somebody who asks to be removed)
    python admin.py reply 12 "Thank you, that is in the next version."

--local before the word works on the database of `wrangler dev` on this PC instead, for trying things out.
"""
import datetime, json, os, shutil, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))


WHERE = '--remote'


def run(sql):
    wrangler = shutil.which('wrangler')
    npx = None if wrangler else (shutil.which('npx') or sys.exit('npx (Node.js) is not on this PC'))
    start = [wrangler] if wrangler else [npx, '--yes', 'wrangler']
    # the database online is found by its name, from outside this folder: the id in wrangler.toml is not filled in here
    folder = HERE if WHERE == '--local' else tempfile.gettempdir()
    p = subprocess.run(start + ['d1', 'execute', 'iron-comments', WHERE, '--json', '--command', sql], cwd=folder, capture_output=True, encoding='utf-8')
    if p.returncode:
        sys.exit(p.stderr or p.stdout)
    return json.loads(p.stdout)[0]['results']


def show(rows):
    for r in rows:
        print('%5d  %s  %-8s %s%s' % (r['id'], datetime.datetime.fromtimestamp(r['ts']).strftime('%d %b %H:%M'), r['status'], 'SOUL' if r['owner'] else r['name'] or '-',
                                      '   (%s)' % r['reason'] if r['reason'] else ''))
        print('       ' + r['body'].replace('\n', '\n       '))


def main():
    global WHERE
    sys.stdout.reconfigure(errors='replace')                   # comments can hold any letter; a narrow console must not stop the list
    a = sys.argv[1:]
    if a[:1] == ['--local']:
        WHERE, a = '--local', a[1:]
    a = a or ['list']
    if a[0] in ('list', 'held'):
        show(run('SELECT * FROM comments %s ORDER BY id DESC LIMIT 40' % ("WHERE status = 'held'" if a[0] == 'held' else '')))
        return
    n = int(a[1])                                              # only a whole number ever goes into the statement
    if a[0] == 'approve':
        run("UPDATE comments SET status = 'approved', reason = NULL WHERE id = %d" % n)
    elif a[0] == 'hide':
        run("UPDATE comments SET status = 'hidden', reason = 'by hand' WHERE id = %d" % n)
    elif a[0] == 'delete':
        run('DELETE FROM comments WHERE id = %d OR parent = %d' % (n, n))
    elif a[0] == 'reply':
        # the words travel as hex: npx and wrangler are batch files here, and Windows would read a & or a quote in them as its own
        text = a[2].strip().encode('utf-8').hex()
        run("INSERT INTO comments (ts, name, body, status, owner, parent, norm) VALUES (%d, '', CAST(X'%s' AS TEXT), 'approved', 1, %d, '')" % (time.time(), text, n))
    else:
        sys.exit(__doc__)
    print('done')


if __name__ == '__main__':
    main()
