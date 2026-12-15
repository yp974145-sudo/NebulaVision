"""心跳失败只影响在线状态，不负责关闭后台进程。"""
import http.client
import json
import time
import urllib.error


class Heartbeat:
    def __init__(self):
        self.failures = 0
        self.next_attempt = 0

    def tick(self, send, report):
        if time.monotonic() < self.next_attempt:
            return
        try:
            send()
        except (OSError, http.client.HTTPException, json.JSONDecodeError, UnicodeDecodeError) as error:
            self.failures += 1
            # 每轮只请求一次，避免在循环里长时间睡眠而漏掉子进程退出。
            delay = min(30, 2 ** min(self.failures, 5))
            if isinstance(error, urllib.error.HTTPError):
                reason = f"HTTP {error.code}"
                if error.code in (401, 403, 429):
                    delay = 30
            else:
                reason = type(error).__name__
            self.next_attempt = time.monotonic() + delay
            if self.failures <= 3 or self.failures % 10 == 0:
                report(f"heartbeat unavailable: {reason}, retry in {delay}s")
            return
        if self.failures:
            report(f"heartbeat recovered after {self.failures} failures")
        self.failures = 0
        self.next_attempt = 0
