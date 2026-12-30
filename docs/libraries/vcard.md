# vCard

vCard gets names and phone numbers out of a stream of vCards, as a phone
gives its phone book.

| | |
| --- | --- |
| Directory | `lib/vcard` |
| Header | `pbl/vcard/vcard.h` |
| Kconfig | `CONFIG_VCARD` |
| API | {apidoc}`API reference <vcard>` |

## Parser

`pbl_vcard_parser_feed()` takes the stream in pieces of any size, cut
anywhere, and calls back with each card as its end comes;
`pbl_vcard_parser_finish()` ends the stream. Nothing is allocated: the
parser holds one line and one card, 0.7 KB, whatever the size of the phone
book.

Of each card, the name and the phone numbers are kept:

- The name is the formatted one, `FN`, or else the given and family names
  of `N`. Escapes and quoted-printable coding are undone. A name longer
  than 40 bytes is cut, between two characters of UTF-8.
  `pbl_vcard_name_from_parts()` gives the same name for parts that come
  from elsewhere.
- What is handed is UTF-8: a byte that is not part of a character of UTF-8
  is replaced by a question mark. A card in another coding, as Latin-1,
  keeps its ASCII letters and loses the others.
- The numbers are the `TEL` ones, as written, up to 8 of them and 40 bytes
  each. One without a digit is left out.

A card with no name, or with no number, is handed too; a card that never
ends is not. A card inside a card, as that of an agent, is skipped whole,
and the card it is in goes on after it.

Cards of versions 2.1 and 3.0 are understood: lines ending in CR LF or LF,
folded lines, with the rule of each version, groups and parameters, names
in any case. A line is looked at up to 256 bytes, so a picture in a card
is skipped at no cost: the rest of a longer line is dropped, with every
line that continues it, folded or after a soft line break of
quoted-printable coding, so nothing of it is taken for a line of its own.
Whatever comes in, cards or not, stays within those bounds.

## Comparing numbers

The same number is written in many ways: with spaces or dashes, with or
without the code of its country. `pbl_vcard_number_dialled()` gives a number
as it is dialled: its digits, the `+` it starts with, and `*` and `#`,
without anything else and without what follows a pause or an extension
mark.

`pbl_vcard_number_same()` tells whether two such numbers are the same line.
They are if they are equal, or if one is the other with where it is dialled
from in front:

| Longer number | What it has in front of the shorter one |
| --- | --- |
| International, after `+` or `00` | The code of its country, of one to three digits, with or without a zero after it |
| National | One digit |

The zero a national number starts with does not count on either side, the
shorter number is not an international one, and the two have at least 7
digits in common. So `+34 600 111 222` is `600111222`, and `+31 6 1234 5678`
is `06 1234 5678`, while two numbers that only share their last digits, as
`(212) 555-1234` and `(312) 555-1234`, are not the same. A number with `*`
or `#`, a code of the network, is only the same as itself.
