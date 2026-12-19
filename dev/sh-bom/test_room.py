"""Run manually on a Tailscale machine. Uses only its own address."""
import concurrent.futures
import queue
import subprocess
import unittest

import room


class LocalInviteTest(unittest.TestCase):
    def test_invalid_code(self):
        for code in ("", "a" * 27, "!" * 27):
            with self.assertRaises(ValueError):
                room.join("100.64.0.1", code)

    def test_seats(self):
        ip = subprocess.check_output(["tailscale", "ip", "-4"], text=True).strip()
        for count in (2, 3, 4):
            with self.subTest(count=count), concurrent.futures.ThreadPoolExecutor(4) as pool:
                # Separate ports avoid waiting for previous TCP connections to expire.
                original = room.PORT
                room.PORT = original - count
                try:
                    codes = queue.Queue()
                    host = pool.submit(room.host, ip, count, codes.put)
                    code = codes.get(timeout=5)
                    guests = [pool.submit(room.join, ip, code) for _ in range(count - 1)]
                    configs = [f.result() for f in [host, *guests]]
                    self.assertEqual(sorted(int(c["SH_SLOT"]) for c in configs), list(range(count)))
                    self.assertEqual(len({c["BOM_ROOM"] for c in configs}), 1)
                    self.assertEqual({c["BOM_PEERS"] for c in configs}, {",".join([ip] * count)})
                finally:
                    room.PORT = original


if __name__ == "__main__":
    unittest.main()
