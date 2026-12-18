"""Rebuild only GitHub Pages shell/router and Smart Switch, preserving both
embedded LuxPower pages and the vendored MQTT implementation byte-for-byte."""
import json
from pathlib import Path
root=Path(__file__).resolve().parent
old=(root/'index.html').read_text()
def existing_script(marker):
    a=old.index(marker)
    b=old.index('</script>',a)+len('</script>')
    return old[a:b]
vendor=existing_script('<script>/* MQTT.js')
bundles=existing_script('<script>window.SOLAR_DASHBOARD=')
smart=json.dumps((root/'smart-switch.html').read_text(),ensure_ascii=False).replace('<',r'\u003c').replace('\u2028',r'\u2028').replace('\u2029',r'\u2029')
shell=(root/'cloud-shell.html').read_text()
for marker,value in {
    '<!-- CLOUD_VENDOR -->':vendor,
    '<!-- CLOUD_BUNDLES -->':bundles,
    '<!-- SMART_SWITCH_BUNDLE -->':'<script>window.SOLAR_SWITCH='+smart+';</script>',
    '<!-- CLOUD_SCRIPT -->':'<script>\n'+(root/'cloud.js').read_text()+'\n</script>',
}.items():
    assert shell.count(marker)==1, marker
    shell=shell.replace(marker,value)
(root/'index.html').write_text(shell)
