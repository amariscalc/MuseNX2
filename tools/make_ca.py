#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Writes assets/certs/ca.pem from Mozilla's list (the certifi package, MPL-2.0) without the two roots that Meta's SDK
refuses because intermediates below them had their private keys published (linux/src/musegadget/tls.py)."""
import pathlib, re, certifi
from cryptography import x509
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.serialization import Encoding
BAD = {"86a1ecba089c4a8d3bbe2734c612ba341d813e043cf9e8a862cd5c57a36bbe6b", "d7a7a0fb5d7e2731d771e9484ebcdef71d5f0c3e0a2948782bc83ee0ea699ef4"}
out, left = [], 0
for pem in re.findall(r"-----BEGIN CERTIFICATE-----.+?-----END CERTIFICATE-----", pathlib.Path(certifi.where()).read_text(), re.S):
    c = x509.load_pem_x509_certificate(pem.encode())
    if c.fingerprint(hashes.SHA256()).hex() in BAD: left += 1; continue
    out.append(c.public_bytes(Encoding.PEM).decode())
to = pathlib.Path(__file__).resolve().parent.parent / "assets/certs/ca.pem"; to.parent.mkdir(exist_ok=True); to.write_text("".join(out))
print(len(out), "roots,", left, "left out")
