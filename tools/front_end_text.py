#!/usr/bin/env python3
"""Normalizer for front-end stage text: ngspice 47 text goldens and the output
of `neospice --dump-stage`.

Both sides are compared card by card after these rules, and only these:

1. Translate stage (`trans_out` goldens, `--dump-stage translate`): only lines
   that start with `TRANS_OUT` count. The prefix and the white space after it
   are removed (ngspice prints `TRANS_OUT  <card>`, udevices.c:853-904).
2. White space: leading and trailing blanks and tabs are removed and every
   inner run of blanks and tabs becomes one space. ngspice copies card text
   with the inner spacing of the library line (e.g. `.subckt x a b   params:`)
   while neospice keeps tokens and prints them joined by one space; the card
   is the same token sequence either way.
3. Case: every card is lowercased. ngspice lowercases the deck as it reads it
   (inpcom.c:1777-1825) and neospice's tokenizer does the same, so this only
   makes the rule explicit.
4. Empty lines are dropped (ngspice prints one before each translated
   subcircuit).
5. Expand stage (`expand` goldens, `--dump-stage expand`, the `listing expand`
   layout `%6d : <card>`, inp.c:239-290): the header line, the title card
   (listed only when it is not a comment) and the line-number field are
   dropped, cards keep their order, and the
   listing ends at its first `.end` (com_listing then lists the auto-bridge
   deck, inp.c:126-128, which is the autobridge stage).
"""
import re

_WS = re.compile(r'[ \t]+')
_LISTING = re.compile(r'^\s*\d+ : (.*)$')


def card(text):
    """One card under rules 2 and 3."""
    return _WS.sub(' ', text.strip(' \t\r\n')).lower()


def trans_out_cards(text):
    """The TRANS_OUT cards of `text` (rules 1-4)."""
    cards = []
    for line in text.splitlines():
        if not line.startswith('TRANS_OUT'):
            continue
        c = card(line[len('TRANS_OUT'):])
        if c:
            cards.append(c)
    return cards


def trans_out_blocks(cards):
    """Group TRANS_OUT cards per translated subcircuit: [(name, [cards])].
    A block runs from `.subckt <name>` to `.ends <name>`; nested helper
    definitions (hilo_dollar___hi) stay inside their block."""
    blocks, current, name = [], None, None
    for c in cards:
        words = c.split(' ')
        if current is None:
            if words[0] == '.subckt' and len(words) > 1:
                name, current = words[1], [c]
            continue
        current.append(c)
        if words[0] == '.ends' and len(words) > 1 and words[1] == name:
            blocks.append((name, current))
            current, name = None, None
    if current is not None:
        blocks.append((name, current))
    return blocks


def listing_cards(text):
    """The cards of a `listing expand` text (rules 2, 3 and 5)."""
    cards = []
    title = None
    for line in text.splitlines():
        if title is None and line.startswith('\t'):
            title = card(line)  # the header: "\t<title>" (inp.c com_listing)
            continue
        m = _LISTING.match(line)
        if not m:
            continue
        c = card(m.group(1))
        if c == '.end':
            break  # what follows is the auto-bridge deck (ci_auto), inp.c:126-128
        if c:
            cards.append(c)
    # The title card is listed like any card, so not when it is a comment
    # ('*', inp.c:257-262); drop it where it is listed.
    if cards and title is not None and cards[0] == title:
        return cards[1:]
    return cards
