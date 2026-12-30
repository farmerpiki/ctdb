"""Regression checks for column-preserving and peer-aware SQL comparison."""
import unittest
from run import same_rows


class OracleTests(unittest.TestCase):
    def test_duplicate_labels_keep_both_values(self):
        self.assertFalse(same_rows([[['x',1],['x',2]]],[[['x',9],['x',2]]]))

    def test_column_order_is_significant(self):
        self.assertFalse(same_rows([[['a',1],['b',2]]],[[['b',2],['a',1]]]))

    def test_unordered_rows_preserve_multiplicity(self):
        row=[['x',1]]
        self.assertFalse(same_rows([row,row],[row]))

    def test_peer_order_is_unspecified(self):
        a=[['key',1],['id',10]]
        b=[['key',1],['id',20]]
        c=[['key',2],['id',30]]
        self.assertTrue(same_rows([a,b,c],[b,a,c],True,[0]))
        self.assertFalse(same_rows([a,b,c],[c,a,b],True,[0]))
        self.assertFalse(same_rows([a,b,c],[a,c,b],True,[0]))
        self.assertFalse(same_rows([a,b,c],[a,a,c],True,[0]))

    def test_every_order_key_matters(self):
        a=[['key',None],['secondary',1],['id',10]]
        b=[['key',None],['secondary',2],['id',20]]
        self.assertFalse(same_rows([a,b],[b,a],True,[0,1]))


if __name__=='__main__':
    unittest.main()
