#!/usr/bin/python3
"""Stable boot recovery for Tater's application-only update transaction (schema 1)."""
import fcntl
import json
import os
from pathlib import Path
import re
import shutil

APP = Path('/opt/muos/share/application/Tater Tube')
STATE = Path('/opt/muos/config/tater-ota')
RUN = Path('/run/muos/tater-tube')


def sync_directory(path):
    descriptor = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(descriptor)
    finally:
        os.close(descriptor)


def atomic_json(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + '.new')
    with temporary.open('w') as stream:
        os.chmod(temporary, 0o600)
        json.dump(value, stream)
        stream.write('\n')
        stream.flush()
        os.fsync(stream.fileno())
    temporary.replace(path)
    sync_directory(path.parent)


def sibling(app, name, kind):
    if not re.fullmatch(r'\.tater-' + kind + r'-[a-f0-9]{32}', name):
        raise ValueError('Invalid update transaction path')
    path = Path(app).parent / name
    if path.is_symlink():
        raise ValueError('Update transaction contains a symbolic link')
    return path


def recover(app=APP, state=STATE):
    """Called with the update lock held. No network or SD data is needed."""
    app, state = Path(app), Path(state)
    journal = state / 'pending.json'
    if not journal.exists():
        # Extraction can be interrupted before a transaction is ready to activate.
        # These reserved siblings contain application code only; backups stay intact.
        if app.parent.is_dir():
            for path in app.parent.iterdir():
                if (re.fullmatch(r'\.tater-(stage|failed)-[a-f0-9]{32}', path.name)
                        and path.is_dir() and not path.is_symlink()):
                    shutil.rmtree(path)
        return False
    if journal.is_symlink() or journal.stat().st_size > 16384 or app.is_symlink():
        raise ValueError('Invalid update recovery journal')
    transaction = json.loads(journal.read_text())
    if transaction.get('schema_version') != 1:
        raise ValueError('Unsupported update recovery journal')
    previous = {}
    try:
        previous = json.loads((state / 'last-result.json').read_text())
    except (OSError, ValueError):
        pass
    stage = sibling(app, transaction['stage'], 'stage')
    backup = sibling(app, transaction['backup'], 'previous')
    failed = sibling(app, transaction['failed'], 'failed')
    restored = backup.is_dir()
    if restored:
        if app.exists():
            app.rename(failed)
            sync_directory(app.parent)
        backup.rename(app)
        sync_directory(app.parent)
    if not app.is_dir():
        raise RuntimeError('No previous Tater application is available')
    for path in (stage, failed):
        if path.is_dir():
            shutil.rmtree(path)
    atomic_json(state / 'last-result.json', {
        'status': 'restored' if restored else 'cancelled',
        'backup': previous.get('backup'),
        'message': 'UPDATE DID NOT FINISH. PREVIOUS VERSION RESTORED.' if restored
                   else 'UPDATE DID NOT FINISH. YOUR CURRENT VERSION IS UNCHANGED.'})
    journal.unlink()
    sync_directory(state)
    return restored


def main():
    RUN.mkdir(parents=True, exist_ok=True)
    with (RUN / 'update.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return 0  # The live updater owns this transaction.
        recover()
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, RuntimeError) as error:
        print('Tater update recovery: ' + str(error))
        raise SystemExit(1)
