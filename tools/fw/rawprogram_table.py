#!/usr/bin/env python3
"""Print the authoritative LUN/partition map from a Qualcomm fastboot package's rawprogram*.xml.

usage: rawprogram_table.py <images-dir> [name-filter]
Sector sizes come from each <program>'s SECTOR_SIZE_IN_BYTES (4096 on this platform, 512 on older).
Rows whose start/size are expressions (e.g. "NUM_DISK_SECTORS-5.") are reported verbatim.
"""
import glob, os, sys, xml.etree.ElementTree as ET

def num(s):
    try:
        return int(s)
    except (TypeError, ValueError):
        return None

root_dir = sys.argv[1]
flt = sys.argv[2].lower() if len(sys.argv) > 2 else None
for path in sorted(glob.glob(os.path.join(root_dir, 'rawprogram*.xml'))):
    progs = ET.parse(path).getroot().findall('program')
    if not progs:
        continue
    lun = progs[0].get('physical_partition_number')
    print(f"== LUN {lun} ({os.path.basename(path)}): {len(progs)} programs")
    for pr in progs:
        label = pr.get('label') or '?'
        fn = (pr.get('filename') or '').strip()
        if flt and flt not in label.lower() and flt not in fn.lower():
            continue
        ss, ns = num(pr.get('start_sector')), num(pr.get('num_partition_sectors'))
        se = num(pr.get('SECTOR_SIZE_IN_BYTES')) or 512
        if ss is None or ns is None:
            print(f"   {label:30s} start_expr={pr.get('start_sector')} size_expr={pr.get('num_partition_sectors')} {fn}")
            continue
        tag = f"<- {fn}" if fn else ''
        print(f"   {label:30s} sector {ss:9d} ({ss * se / 1048576:9.1f} MiB) size {ns * se / 1048576:9.1f} MiB {tag}")
