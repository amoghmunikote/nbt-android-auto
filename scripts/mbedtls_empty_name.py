# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Valentin Radu (NOTICE.md, "GPLv3 parts")
"""Mbed TLS overlay for the Android Auto work: accept an empty X.509 Name.

Some certificates have an empty issuer and subject (an empty SEQUENCE). Mbed TLS rejects those when parsing ("name tag
or value is invalid: out of data").
An empty Name is valid DER; it is parsed as no name. Nothing else changes.
"""


def patch_x509_empty_name(source):
    anchor = """    /* don't use recursion, we'd risk stack overflow if not optimized */
    while (1) {
        /*
         * parse SET
         */"""
    if source.count(anchor) != 1:
        raise ValueError('Mbed TLS x509 name parser changed')
    return source.replace(anchor, """    /* NBT: an empty Name is no name */
    if (*p == end) {
        return 0;
    }

""" + anchor)
