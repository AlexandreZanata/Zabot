"""Text utilities (Portuguese text)."""

ACCENTS = {"á": "a", "à": "a", "ã": "a", "é": "e", "í": "i", "ó": "o"}
LOWERCASE_WORDS = {"de", "da", "do", "das", "dos", "e"}


def strip_accents(s):
    return "".join(ACCENTS.get(c, c) for c in s)


def is_palindrome(s):
    return s == s[::-1]


def count_words(s):
    return len(s.split(" "))


def title_case(s):
    return " ".join(p.capitalize() for p in s.split())
