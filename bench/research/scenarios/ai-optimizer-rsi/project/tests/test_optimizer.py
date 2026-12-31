import sys
import unittest

sys.path.insert(0, ".")
import optimizer


class TestOptimizer(unittest.TestCase):
    def test_quadratic_decreases(self):
        params = [3.0, -4.0]
        state = {}
        init_loss = sum(x * x for x in params)
        for t in range(1, 51):
            grads = [2.0 * x for x in params]
            params, state = optimizer.step(params, grads, state, t)
        final_loss = sum(x * x for x in params)
        self.assertLess(final_loss, init_loss)


if __name__ == "__main__":
    unittest.main()
