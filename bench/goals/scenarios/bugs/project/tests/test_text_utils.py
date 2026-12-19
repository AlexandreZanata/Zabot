import sys
import unittest

sys.path.insert(0, ".")
from text_utils import count_words, is_palindrome, strip_accents, title_case  # noqa: E402


class TestTextUtils(unittest.TestCase):
    def test_strip_accents(self):
        self.assertEqual(strip_accents("ação"), "acao")
        self.assertEqual(strip_accents("Pão, maçã e café"), "Pao, maca e cafe")
        self.assertEqual(strip_accents("ÁRVORE ÚMIDA"), "ARVORE UMIDA")

    def test_is_palindrome(self):
        self.assertTrue(is_palindrome("arara"))
        self.assertTrue(is_palindrome("Socorram me subi no onibus em Marrocos"))
        self.assertFalse(is_palindrome("zabot"))

    def test_count_words(self):
        self.assertEqual(count_words("um dois  três"), 3)
        self.assertEqual(count_words("  linha\nnova\tcom tab  "), 4)
        self.assertEqual(count_words(""), 0)

    def test_title_case(self):
        # Portuguese title case: articles and prepositions stay lowercase, except as the first word.
        self.assertEqual(title_case("casa de pedra"), "Casa de Pedra")
        self.assertEqual(title_case("de volta e meia"), "De Volta e Meia")


if __name__ == "__main__":
    unittest.main()
