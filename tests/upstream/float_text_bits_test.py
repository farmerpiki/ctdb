"""Keep retained TEXT round-trip bit patterns faithful to pinned PostgreSQL."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[2]
header=(root/'tests/upstream/float_text_bits.hpp').read_text()
for width in (4,8):
    source=(root/f'3rd_party/postgresql/source/src/test/regress/sql/float{width}.sql').read_text()
    expected=re.findall(r"\(x'([0-9a-fA-F]{"+str(width*2)+r"})'\)",source)
    block=re.search(r'upstream_float'+str(width)+r'_bits\{(.*?)\};',header,re.S)[1]
    retained=re.findall(r'0x([0-9a-fA-F]+)[Uu]',block)
    assert retained==expected,(width,retained,expected)
    print(f'float{width}: {len(retained)} upstream binary patterns verified')
