"""Static integrity check for the standalone offline Lúmira Shell package."""
from html.parser import HTMLParser
from pathlib import Path
import hashlib
import re

ROOT = Path(__file__).resolve().parents[1]


class Assets(HTMLParser):
    def __init__(self):
        super().__init__()
        self.resources = []
        self.ids = []

    def handle_starttag(self, tag, attrs):
        data = dict(attrs)
        if 'id' in data:
            self.ids.append(data['id'])
        if tag in ('script', 'link', 'img'):
            target = data.get('src') or data.get('href')
            if target and not target.startswith(('http:', 'https:', 'data:')):
                self.resources.append(target)


html = (ROOT / 'index.html').read_text(encoding='utf-8')
parser = Assets()
parser.feed(html)
assert len(parser.ids) == len(set(parser.ids)), 'Duplicate HTML id'
for path in parser.resources:
    assert (ROOT / path).is_file(), f'Missing resource: {path}'
app = (ROOT / 'app.js').read_text(encoding='utf-8')
assert len(re.findall(r"\{id:'[a-z]+',name:", app.split('const appMap=')[0])) == 17
for function in ('renderAccounts', 'renderNetwork', 'renderDevices', 'renderServices', 'renderPackages',
                 'renderSecurity', 'renderUpdates', 'renderEvents', 'renderSystem', 'showLoginScreen'):
    assert f'function {function}(' in app, function
assert (ROOT / 'assets' / 'wallpapers' / 'Default.png').is_file()
assert (ROOT / 'drag-math.js').is_file()
print(f'OK: {len(parser.resources)} resources, {len(parser.ids)} unique IDs, 17 app definitions, required screens and wallpaper.')
