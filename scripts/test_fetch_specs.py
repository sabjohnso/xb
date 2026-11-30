#!/usr/bin/env python3
"""Tests of scripts/fetch-specs.py.  Run: python3 -I scripts/test_fetch_specs.py"""

import contextlib
import hashlib
import importlib.util
import io
import pathlib
import random
import string
import sys
import tempfile
import unittest
import urllib.error

sys.dont_write_bytecode = True  # keep scripts/ free of __pycache__

HERE = pathlib.Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("fetch_specs", HERE / "fetch-specs.py")
fetch_specs = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(fetch_specs)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def random_word(rng):
    return "".join(rng.choice(string.ascii_letters)
                   for _ in range(rng.randint(1, 8)))


class TextCopy(unittest.TestCase):
    def test_hidden_blocks_are_dropped_and_text_is_kept(self):
        text = fetch_specs.html_to_text(
            "<p>one</p><script>x()</script><style>.y{}</style><p>two</p>")
        self.assertIn("one", text)
        self.assertIn("two", text)
        self.assertNotIn("x()", text)
        self.assertNotIn(".y{}", text)

    def test_a_stray_end_tag_does_not_drop_the_text_after_it(self):
        self.assertIn("KEEP", fetch_specs.html_to_text("</script><p>KEEP</p>"))

    def test_each_word_of_the_page_is_in_the_copy(self):
        rng = random.Random(46)
        for _ in range(200):
            words = ["".join(rng.choice(string.ascii_letters)
                             for _ in range(rng.randint(1, 8)))
                     for _ in range(rng.randint(1, 6))]
            markup = "".join(f"<{rng.choice(['p', 'span', 'td', 'div'])}>{w}"
                             f"</{rng.choice(['p', 'span', 'td', 'div'])}>"
                             for w in words)
            text = fetch_specs.html_to_text(markup)
            for word in words:
                self.assertIn(word, text, markup)

    def test_the_copy_of_plain_text_is_the_same_text(self):
        rng = random.Random(47)
        for _ in range(200):
            lines = [" ".join(random_word(rng) for _ in range(rng.randint(1, 6)))
                     for _ in range(rng.randint(1, 5))]
            plain = "\n".join(lines)
            self.assertEqual(fetch_specs.html_to_text(plain), plain + "\n")

    def test_the_words_keep_their_order_in_any_white_space(self):
        rng = random.Random(48)
        for _ in range(200):
            words = [random_word(rng) for _ in range(rng.randint(1, 8))]
            noisy = "".join(w + rng.choice([" ", "  ", "\n", " \n\n ", "\t"])
                            for w in words)
            self.assertEqual(fetch_specs.html_to_text(noisy).split(), words)

    def test_only_the_visible_words_are_in_the_copy_in_their_order(self):
        rng = random.Random(49)
        for _ in range(200):
            markup, visible = "", []
            for _ in range(rng.randint(1, 10)):
                kind = rng.choice(["p", "script", "style"])
                if kind == "p":
                    word = random_word(rng).lower()
                    visible.append(word)
                    markup += f"<p>{word}</p>"
                else:
                    body = "HID" + random_word(rng) + rng.choice(["", " a<b ", " c>d "])
                    markup += f"<{kind}>{body}</{kind}>"
            self.assertEqual(fetch_specs.html_to_text(markup).split(), visible,
                             markup)

    def test_each_block_is_a_paragraph_of_its_own(self):
        self.assertEqual(fetch_specs.html_to_text("<p>a</p><p>b</p>"),
                         "a\n\nb\n")

    def test_blank_lines_collapse_and_trailing_spaces_go(self):
        self.assertEqual(fetch_specs.html_to_text("<p>a  </p>\n\n\n\n<p>b</p>"),
                         "a\n\nb\n")

    def test_a_script_with_markup_characters_is_hidden(self):
        # A script ends at its first </script>; scripts do not nest in HTML.
        self.assertEqual(fetch_specs.html_to_text(
            "<script>if (a<b && c>d) {}</script><p>y</p>"), "y\n")


class Manifest(unittest.TestCase):
    def test_a_malformed_line_names_its_line_number(self):
        with tempfile.TemporaryDirectory() as tmp:
            manifest = pathlib.Path(tmp) / "m"
            manifest.write_text("# comment\nabc only-two-fields\n")
            with self.assertRaisesRegex(ValueError, "line 2"):
                fetch_specs.read_manifest(manifest)

    def test_blank_lines_and_comments_are_skipped(self):
        with tempfile.TemporaryDirectory() as tmp:
            manifest = pathlib.Path(tmp) / "m"
            manifest.write_text("\n# c\naa f.html u1\n\n   \n# d\nbb g.html u2\n")
            self.assertEqual([e.name for e in fetch_specs.read_manifest(manifest)],
                             ["f.html", "g.html"])

    def test_the_fields_have_names(self):
        with tempfile.TemporaryDirectory() as tmp:
            manifest = pathlib.Path(tmp) / "m"
            manifest.write_text("aa f.html https://example.org/f\n")
            (entry,) = fetch_specs.read_manifest(manifest)
            self.assertEqual((entry.sha, entry.name, entry.url),
                             ("aa", "f.html", "https://example.org/f"))


class Fetch(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = pathlib.Path(self.tmp.name)
        self.real_download = fetch_specs.download
        self.downloads = []

    def tearDown(self):
        fetch_specs.download = self.real_download
        self.tmp.cleanup()

    def serve(self, data):
        def fake(url):
            self.downloads.append(url)
            return data
        fetch_specs.download = fake

    def entry(self, data, name="f.html"):
        return fetch_specs.Entry(sha(data), name, "https://example.org/" + name)

    def test_a_correct_file_is_not_downloaded_again(self):
        data = b"<p>spec</p>"
        (self.out / "f.html").write_bytes(data)
        self.serve(b"other")
        self.assertTrue(fetch_specs.fetch(self.entry(data), self.out))
        self.assertEqual(self.downloads, [])
        self.assertEqual((self.out / "f.txt").read_text(), "spec\n")

    def test_an_existing_text_copy_of_a_correct_file_is_kept(self):
        data = b"<p>spec</p>"
        (self.out / "f.html").write_bytes(data)
        (self.out / "f.txt").write_text("kept\n")
        self.serve(b"other")
        self.assertTrue(fetch_specs.fetch(self.entry(data), self.out))
        self.assertEqual((self.out / "f.txt").read_text(), "kept\n")

    def test_a_file_that_is_not_html_has_no_text_copy(self):
        data = b"%PDF"
        self.serve(data)
        self.assertTrue(fetch_specs.fetch(self.entry(data, "f.pdf"), self.out))
        self.assertTrue((self.out / "f.pdf").exists())
        self.assertFalse((self.out / "f.txt").exists())

    def test_a_download_with_a_wrong_hash_is_not_kept(self):
        self.serve(b"<p>tampered</p>")
        self.assertFalse(fetch_specs.fetch(self.entry(b"<p>spec</p>"), self.out))
        self.assertFalse((self.out / "f.html").exists())
        self.assertFalse((self.out / "f.txt").exists())

    def test_a_wrong_file_and_its_text_copy_are_removed(self):
        (self.out / "f.html").write_bytes(b"<p>old</p>")
        (self.out / "f.txt").write_text("old\n")
        self.serve(b"<p>still wrong</p>")
        self.assertFalse(fetch_specs.fetch(self.entry(b"<p>spec</p>"), self.out))
        self.assertFalse((self.out / "f.html").exists())
        self.assertFalse((self.out / "f.txt").exists())

    def test_a_correct_download_has_a_text_copy(self):
        data = b"<p>spec</p>"
        self.serve(data)
        self.assertTrue(fetch_specs.fetch(self.entry(data), self.out))
        self.assertEqual((self.out / "f.txt").read_text(), "spec\n")

    def test_a_network_error_is_a_failure_that_names_the_url(self):
        def fail(url):
            raise urllib.error.URLError("no network")
        fetch_specs.download = fail
        with contextlib.redirect_stderr(io.StringIO()) as err:
            ok = fetch_specs.fetch(self.entry(b"<p>spec</p>"), self.out)
        self.assertFalse(ok)
        self.assertIn("https://example.org/f.html", err.getvalue())


class Main(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = pathlib.Path(self.tmp.name)
        self.real_download = fetch_specs.download
        fetch_specs.download = lambda url: b"<p>spec</p>"

    def tearDown(self):
        fetch_specs.download = self.real_download
        self.tmp.cleanup()

    def run_main(self, manifest_text):
        manifest = self.dir / "m"
        manifest.write_text(manifest_text)
        out = self.dir / "out"
        with contextlib.redirect_stderr(io.StringIO()) as err:
            status = fetch_specs.main(["fetch-specs", str(out)], manifest)
        return status, err.getvalue()

    def test_each_correct_file_gives_status_0(self):
        status, err = self.run_main(f"{sha(b'<p>spec</p>')} f.html u\n")
        self.assertEqual((status, err), (0, ""))
        self.assertTrue((self.dir / "out" / "f.txt").exists())

    def test_without_a_directory_the_files_go_to_the_default_directory(self):
        manifest = self.dir / "m"
        manifest.write_text(f"{sha(b'<p>spec</p>')} f.html u\n")
        default = self.dir / "default"
        status = fetch_specs.main(["fetch-specs"], manifest, default)
        self.assertEqual(status, 0)
        self.assertTrue((default / "f.html").exists())

    def test_a_wrong_file_gives_status_1_and_names_the_file(self):
        status, err = self.run_main(f"{sha(b'other')} g.html u\n")
        self.assertEqual(status, 1)
        self.assertIn("g.html", err)


if __name__ == "__main__":
    unittest.main()
