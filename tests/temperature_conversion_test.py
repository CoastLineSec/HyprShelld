import subprocess
import sys
import unittest


WORKER = sys.argv.pop(1)


def convert(frame):
    return subprocess.run([WORKER], input=frame, capture_output=True, timeout=3)


class TemperatureConversionTest(unittest.TestCase):
    def test_millidegrees_and_rounding(self):
        for source, value, result in (
            ("C", 0, 32000), ("F", 32000, 0),
            ("C", 100000, 212000), ("F", 212000, 100000),
            ("C", -40000, -40000), ("F", -40000, -40000),
            ("F", 33000, 556), ("F", 31000, -556),
            ("F", 32001, 1), ("F", 31999, -1),
            ("C", 1, 32002), ("C", -1, 31998),
            ("C", -100000000, -179968000), ("C", 100000000, 180032000),
            ("F", -100000000, -55573333), ("F", 100000000, 55537778),
        ):
            with self.subTest(source=source, value=value):
                proc = convert(f"{source} {value}\n".encode("ascii"))
                self.assertEqual(proc.returncode, 0)
                self.assertEqual(proc.stdout, f"RESULT {result}\n".encode("ascii"))
                self.assertEqual(proc.stderr, b"")

    def test_invalid_frames(self):
        for frame in (b"", b"C", b"C \n", b"C -\n", b"0\n", b"C 0", b"K 0\n",
                      b"C +1\n", b"C -0\n", b"C 01\n", b"F 1.1\n", b"C  1\n",
                      b"F 100000001\n", b"F -100000001\n", b"C 2147483648\n",
                      b"C 1\x00\n", b"F 1\r\n", b"C 1\n\n", b"C 1\nF 0\n",
                      b"CHECK\n", b"CRASH\n", b"HOLD\n", b"SUM 1 2\n",
                      b"F " + b"3" * 1024 + b"\n"):
            with self.subTest(frame=frame):
                proc = convert(frame)
                self.assertEqual(proc.returncode, 2)
                self.assertEqual(proc.stdout, b"")
                self.assertEqual(proc.stderr, b"")


if __name__ == "__main__":
    unittest.main()
