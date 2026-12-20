#!/usr/bin/env python3
"""Genera include/support_qr.hpp con el QR de support_url (include/support_info.hpp).

Uso:  python3 -m pip install -r tools/requirements.txt
      python3 tools/make_donation_qr.py
"""
import pathlib
import re
import sys

import qrcode

root = pathlib.Path(__file__).resolve().parent.parent
info = (root / 'include' / 'support_info.hpp').read_text(encoding='utf-8')
found = re.search(r'support_url\s*=\s*"([^"]*)"', info)
if not found:
    sys.exit('No se encontro support_url en include/support_info.hpp')
url = found.group(1)
if url and not url.startswith('https://'):
    sys.exit('support_url debe ser un enlace https:// publico')

rows = []
if url:
    qr = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_M, border=0)
    qr.add_data(url)
    qr.make(fit=True)
    rows = [''.join('1' if cell else '0' for cell in row) for row in qr.get_matrix()]

body = ',\n'.join(f'    "{row}"' for row in rows) if rows else '    ""'
(root / 'include' / 'support_qr.hpp').write_text(
    '#pragma once\n'
    '// Generado por tools/make_donation_qr.py a partir de support_url. No editar a mano.\n'
    'namespace xs {\n'
    f'inline constexpr int support_qr_size={len(rows)};\n'
    f'inline constexpr const char* support_qr[]={{\n{body}\n}};\n'
    '}\n', encoding='utf-8')
print(f'QR {len(rows)}x{len(rows)} para {url or "(vacio)"}')
