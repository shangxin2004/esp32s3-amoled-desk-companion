#!/usr/bin/env python3
"""
ESP32-S3 PhoneUI 开源通用 PC 数据桥演示脚本 (UDP 3333/3334)
功能：
  1. 自动发现局域网内的开发板（监听 UDP 3334 的 hello 心跳）或直接广播推送
  2. 每秒向开发板推送电脑时间、CPU / 内存通用指标槽 (s1 / s2) 与系统状态
  3. 接收开发板下发的控制指令（lock / screenshot / mute / vol）

依赖：pip install psutil
运行：python pc_bridge_demo.py
"""

import json
import platform
import socket
import subprocess
import threading
import time
from datetime import datetime

import psutil

UDP_TX_PORT = 3333  # PC -> ESP32
UDP_RX_PORT = 3334  # ESP32 -> PC

board_ip = None


def handle_cmd(payload: dict):
    cmd = payload.get("cmd", "")
    if cmd == "hello":
        return
    print(f"[RX CMD] {payload}")
    is_win = platform.system() == "Windows"

    if cmd == "lock" and is_win:
        subprocess.run(["rundll32.exe", "user32.dll,LockWorkStation"], check=False)
    elif cmd == "screenshot" and is_win:
        # 触发 Windows 截图工具（也可直接由开发板 BLE HID 发送 Win+Shift+S）
        subprocess.Popen(["explorer.exe", "ms-screenclip:"])
    elif cmd == "mute":
        print("  -> 收到静音切换指令（可按需对接 pycaw / nircmd / amixer）")
    elif cmd == "vol":
        print(f"  -> 收到音量调节指令: {payload.get('val')}%")


def rx_loop():
    global board_ip
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("0.0.0.0", UDP_RX_PORT))
    print(f"[INFO] 正在监听开发板回传 UDP :{UDP_RX_PORT} ...")
    while True:
        try:
            data, addr = sock.recvfrom(1024)
            if board_ip != addr[0]:
                board_ip = addr[0]
                print(f"[INFO] 已自动锁定开发板 IP: {board_ip}")
            for line in data.decode("utf-8", errors="ignore").splitlines():
                line = line.strip()
                if line.startswith("{"):
                    handle_cmd(json.loads(line))
        except Exception as exc:
            print(f"[WARN] rx error: {exc}")


def build_state() -> dict:
    now = datetime.now()
    weekdays = ["周一", "周二", "周三", "周四", "周五", "周六", "周日"]
    cpu_pct = int(round(psutil.cpu_percent(interval=None)))
    mem = psutil.virtual_memory()
    mem_pct = int(round(mem.percent))
    used_gb = mem.used / (1024 ** 3)
    total_gb = mem.total / (1024 ** 3)
    disk_pct = int(round(psutil.disk_usage("/").percent))

    return {
        "t": now.strftime("%H:%M"),
        "d": f"{now.strftime('%m-%d')} {weekdays[now.weekday()]}",
        "ts": int(time.time()),
        "s1": {
            "t": "CPU",
            "v": cpu_pct,
            "v2": disk_pct,
            "sub": f"核心 {psutil.cpu_count(logical=True)}T",
            "tag": "高负载" if cpu_pct >= 80 else "正常",
        },
        "s2": {
            "t": "内存",
            "v": mem_pct,
            "v2": disk_pct,
            "sub": f"{used_gb:.1f} / {total_gb:.0f} GB",
            "tag": "偏高" if mem_pct >= 85 else "充裕",
        },
        "mode": "平衡模式",
        "cp": 0.0,
        "vpn": -1,
    }


def main():
    threading.Thread(target=rx_loop, daemon=True).start()

    tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    tx.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    psutil.cpu_percent(interval=None)

    print(f"[INFO] 开始向开发板推送状态 (UDP :{UDP_TX_PORT})，按 Ctrl+C 退出")
    while True:
        target = board_ip if board_ip else "255.255.255.255"
        line = json.dumps(build_state(), ensure_ascii=False) + "\n"
        try:
            tx.sendto(line.encode("utf-8"), (target, UDP_TX_PORT))
        except Exception as exc:
            print(f"[WARN] tx error: {exc}")
        time.sleep(1.0)


if __name__ == "__main__":
    main()
