#!/usr/bin/env python3
"""Unit tests for abc_cutenum BLIF parsing and SVA rendering.

Runs without abc: exercises parse_blif / cube_to_expr / render_sva on a
hand-written abc-style mapped BLIF fixture."""
import unittest

from abc_cutenum import (BlifError, cec_equivalent, cube_to_expr,
                         logical_lines, parse_blif, render_sva)

MAPPED = """\
# Benchmark "bdec_residual" written by ABC
.model bdec_residual
.inputs v0 v1 v2
.outputs f0
.names v0 v1 new_n4_
11 1
.names new_n4_ v2 f0
1- 1
-1 1
.end
"""


class TestLogicalLines(unittest.TestCase):
    def test_joins_continuations_and_strips_comments(self):
        text = "# header\n.names a b \\\nc\n11 1\n\n"
        self.assertEqual(list(logical_lines(text)),
                         [".names a b c", "11 1"])


class TestParseBlif(unittest.TestCase):
    def test_fixture(self):
        outputs, blocks = parse_blif(MAPPED)
        self.assertEqual(outputs, ["f0"])
        self.assertEqual(len(blocks), 2)
        self.assertEqual(blocks[0],
                         ("new_n4_", ["v0", "v1"], [["11", "1"]]))
        self.assertEqual(blocks[1][0], "f0")
        self.assertEqual(blocks[1][2], [["1-", "1"], ["-1", "1"]])

    def test_empty_names_rejected(self):
        with self.assertRaises(BlifError):
            parse_blif(".model m\n.names\n.end\n")


class TestCubeToExpr(unittest.TestCase):
    def test_and(self):
        self.assertEqual(cube_to_expr(["v0", "v1"], [["11", "1"]]),
                         "(v0 && v1)")

    def test_or_of_cubes_with_dont_care(self):
        self.assertEqual(
            cube_to_expr(["a", "b"], [["1-", "1"], ["-1", "1"]]),
            "(a) | (b)")

    def test_negative_literal(self):
        self.assertEqual(cube_to_expr(["a", "b"], [["01", "1"]]),
                         "(!a && b)")

    def test_constant_one(self):
        self.assertEqual(cube_to_expr([], [["1"]]), "1'b1")

    def test_constant_zero_empty_cover(self):
        self.assertEqual(cube_to_expr([], []), "1'b0")

    def test_all_dont_care_cube_is_true(self):
        self.assertEqual(cube_to_expr(["a"], [["-", "1"]]), "1'b1")

    def test_offset_cover_rejected(self):
        with self.assertRaises(BlifError):
            cube_to_expr(["a"], [["1", "0"]])

    def test_width_mismatch_rejected(self):
        with self.assertRaises(BlifError):
            cube_to_expr(["a", "b"], [["1", "1"]])

    def test_bad_cube_char_rejected(self):
        with self.assertRaises(BlifError):
            cube_to_expr(["a"], [["x", "1"]])


class TestCecEquivalent(unittest.TestCase):
    def test_equivalent(self):
        self.assertTrue(cec_equivalent("Networks are equivalent.\n"))

    def test_equivalent_with_abc_banner(self):
        self.assertTrue(cec_equivalent(
            'ABC command line "cec a.blif b.blif".\n'
            "Networks are equivalent.  Time =     0.01 sec\n"))

    def test_not_equivalent(self):
        self.assertFalse(cec_equivalent("Networks are NOT EQUIVALENT.\n"))

    def test_garbage_output(self):
        self.assertFalse(cec_equivalent("Error: cannot read file.\n"))

    def test_empty_output(self):
        self.assertFalse(cec_equivalent(""))


class TestRenderSva(unittest.TestCase):
    def test_fixture_end_to_end(self):
        outputs, blocks = parse_blif(MAPPED)
        sva = render_sva(outputs, blocks, 6)
        self.assertIn("wire new_n4_ = (v0 && v1);", sva)
        self.assertIn("wire f0 = (new_n4_) | (v2);", sva)
        self.assertIn("assume property (f0);", sva)

    def test_requires_single_output(self):
        with self.assertRaises(BlifError):
            render_sva(["a", "b"], [("a", [], [["1"]])], 6)

    def test_requires_blocks(self):
        with self.assertRaises(BlifError):
            render_sva(["f0"], [], 6)


if __name__ == "__main__":
    unittest.main()
