"""Generate PostgreSQL's identifier-quoting keyword set from pinned source."""
import argparse
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'3rd_party/postgresql/source/src/include/parser/kwlist.h'
OUTPUT=ROOT/'include/ctdb/detail/sql_quote_keywords.hpp'

def generate():
    entries=re.findall(r'PG_KEYWORD\("([^"\n]+)", \w+, (\w+), \w+\)',SOURCE.read_text())
    if not entries or [word for word,_ in entries]!=sorted({word for word,_ in entries}):
        raise ValueError('Unexpected PostgreSQL keyword source')
    words=[word for word,category in entries if category!='UNRESERVED_KEYWORD']
    return '''#pragma once
#include <array>
#include <string_view>

namespace ctdb::detail {
// PostgreSQL 18.3 kwlist.h: quote_identifier quotes every non-unreserved keyword.
// Regenerate/check with tools/generate_sql_quote_keywords.py; upstream license
// and unchanged source remain under 3rd_party/postgresql.
inline constexpr auto sql_quote_keywords=std::to_array<std::string_view>({
'''+''.join('    "'+word+'",\n' for word in words)+'''});
}
'''

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--check',action='store_true');args=parser.parse_args()
    expected=generate()
    if args.check:
        if OUTPUT.read_text()!=expected:raise ValueError('Stale SQL identifier keyword set; regenerate with '+str(Path(__file__).relative_to(ROOT)))
    elif not OUTPUT.exists() or OUTPUT.read_text()!=expected:OUTPUT.write_text(expected)
if __name__=='__main__':main()
