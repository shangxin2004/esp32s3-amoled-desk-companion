# -*- coding: utf-8 -*-
"""字库完整性校验：源码全部非 ASCII 字符 必须都在 cn_16/cn_24 字形列表里
用法: python verify_font.py   (在 fonts/ 目录或任意位置运行)
"""
import glob, re, sys

SRC_GLOBS = ['D:/esp-idf-workspace/phone-ui/main/*.c',
             'D:/esp-idf-workspace/phone-ui/main/*.h',
             'D:/esp-idf-workspace/phone-ui/main/*.cpp',
             'D:/新建文件夹/2026-11-26-11-00-19/pc-bridge/phone_bridge.py']
FONT_FILES = ['D:/esp-idf-workspace/phone-ui/main/fonts/cn_16.c',
              'D:/esp-idf-workspace/phone-ui/main/fonts/cn_24.c']

# 1. 收集源码全部非 ASCII 字符
need = set()
for pat in SRC_GLOBS:
    for f in glob.glob(pat):
        txt = open(f, encoding='utf-8', errors='ignore').read()
        need.update(re.findall(r'[^\x00-\x7f]', txt))

# 2. 解析字体文件里实际包含的字形（lv_font_conv 生成注释 U+XXXX）
have16, have24 = set(), set()
for path, target in zip(FONT_FILES, [have16, have24]):
    txt = open(path, encoding='utf-8').read()
    target.update(int(m, 16) for m in re.findall(r'/\* U\+([0-9A-Fa-f]{4,6})', txt))

miss16 = sorted(c for c in need if ord(c) not in have16)
miss24 = sorted(c for c in need if ord(c) not in have24)

print(f'源码非 ASCII 字符: {len(need)}')
print(f'cn_16 字形: {len(have16)}  缺失: {len(miss16)}')
print(f'cn_24 字形: {len(have24)}  缺失: {len(miss24)}')
if miss16:
    print('cn_16 缺字:', ''.join(miss16))
if miss24:
    print('cn_24 缺字:', ''.join(miss24))
if not miss16 and not miss24:
    print('✅ 全部字符都有字形')
sys.exit(0 if (not miss16 and not miss24) else 1)
