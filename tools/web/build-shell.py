import base64
import gzip
import struct
from pathlib import Path

with gzip.open('game-data.gz', 'wb', compresslevel=6) as packed:
    for path in Path('data').rglob('*'):
        if not path.is_file() or path.name.startswith('.'):
            continue
        name = ('/' + path.as_posix()).encode('utf-8')
        contents = path.read_bytes()
        packed.write(struct.pack('<HI', len(name), len(contents)))
        packed.write(name)
        packed.write(contents)

payload = base64.b64encode(Path('game-data.gz').read_bytes()).decode('ascii')
Path('shell.html').write_text(Path('shell-template.html').read_text().replace('ASSET_PAYLOAD', payload))
