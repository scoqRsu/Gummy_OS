#!/usr/bin/env python3
import argparse
import math
import os
from pathlib import Path

def set_uint16_le(buf, offset, value):
    buf[offset] = value & 0xFF
    buf[offset + 1] = (value >> 8) & 0xFF

def set_uint32_le(buf, offset, value):
    buf[offset] = value & 0xFF
    buf[offset + 1] = (value >> 8) & 0xFF
    buf[offset + 2] = (value >> 16) & 0xFF
    buf[offset + 3] = (value >> 24) & 0xFF

def convert_to_fat_short_name(name):
    if not name or name.strip() == "":
        raise ValueError("Empty file name is not supported.")

    parts = name.split(".")
    if len(parts) > 2:
        raise ValueError(f"FAT 8.3 name required: {name}")

    base = parts[0].upper()
    ext = parts[1].upper() if len(parts) == 2 else ""

    if len(base) == 0 or len(base) > 8 or len(ext) > 3:
        raise ValueError(f"FAT 8.3 name required: {name}")

    if " " in base or " " in ext:
        raise ValueError(f"Spaces are not allowed in FAT 8.3 names: {name}")

    short_name = bytearray(b" " * 11)
    short_name[0:len(base)] = base.encode("ascii")
    short_name[8:8 + len(ext)] = ext.encode("ascii")
    return short_name

def build_image(image_path, source_dir):
    bytes_per_sector = 512
    sectors_per_cluster = 8
    reserved_sectors = 1
    fat_count = 2
    dir_entries = 512
    total_sectors = 20480
    fat_sectors = 10
    root_dir_lba = 21
    data_start_lba = 53
    cluster_size = bytes_per_sector * sectors_per_cluster
    image_size = total_sectors * bytes_per_sector

    image = bytearray(image_size)

    boot = bytearray(bytes_per_sector)
    boot[0] = 0xEB
    boot[1] = 0x3C
    boot[2] = 0x90
    boot[3:11] = b"GUMMY OS"
    set_uint16_le(boot, 11, bytes_per_sector)
    boot[13] = sectors_per_cluster
    set_uint16_le(boot, 14, reserved_sectors)
    boot[16] = fat_count
    set_uint16_le(boot, 17, dir_entries)
    set_uint16_le(boot, 19, total_sectors)
    boot[21] = 0xF8
    set_uint16_le(boot, 22, fat_sectors)
    boot[510] = 0x55
    boot[511] = 0xAA
    image[0:bytes_per_sector] = boot

    fat_sector = bytearray(bytes_per_sector)
    fat_sector[0] = 0xF8
    fat_sector[1] = 0xFF
    fat_sector[2] = 0xFF
    fat_sector[3] = 0xFF
    image[bytes_per_sector * 1:bytes_per_sector * 2] = fat_sector
    image[bytes_per_sector * 11:bytes_per_sector * 12] = fat_sector

    fat = [0] * 256
    fat[0] = 0xFFF8
    fat[1] = 0xFFFF

    files = sorted([p for p in Path(source_dir).iterdir() if p.is_file()], key=lambda p: p.name)
    if len(files) > dir_entries:
        raise ValueError("Root directory capacity exceeded.")

    next_cluster = 2
    root_entry_index = 0

    for file_path in files:
        short_name = convert_to_fat_short_name(file_path.name)
        content = file_path.read_bytes()
        clusters_needed = max(1, int(math.ceil(len(content) / float(cluster_size))))

        first_cluster = next_cluster
        for cluster_offset in range(clusters_needed):
            cluster_number = next_cluster + cluster_offset
            if cluster_number >= len(fat):
                raise ValueError("Disk FAT table capacity exceeded.")

            if cluster_offset == clusters_needed - 1:
                fat[cluster_number] = 0xFFFF
            else:
                fat[cluster_number] = cluster_number + 1

            source_offset = cluster_offset * cluster_size
            copy_length = min(cluster_size, len(content) - source_offset)
            target_offset = (data_start_lba + ((cluster_number - 2) * sectors_per_cluster)) * bytes_per_sector
            image[target_offset:target_offset + copy_length] = content[source_offset:source_offset + copy_length]

        root_offset = (root_dir_lba * bytes_per_sector) + (root_entry_index * 32)
        image[root_offset:root_offset + 11] = short_name
        image[root_offset + 11] = 0x20
        set_uint16_le(image, root_offset + 26, first_cluster)
        set_uint32_le(image, root_offset + 28, len(content))

        next_cluster += clusters_needed
        root_entry_index += 1

    for i, value in enumerate(fat):
        offset = i * 2
        fat_sector[offset] = value & 0xFF
        fat_sector[offset + 1] = (value >> 8) & 0xFF

    image[bytes_per_sector * 1:bytes_per_sector * 2] = fat_sector
    image[bytes_per_sector * 11:bytes_per_sector * 12] = fat_sector

    with open(image_path, "wb") as f:
        f.write(image)


def main():
    parser = argparse.ArgumentParser(description="Build a FAT16 disk image from a folder.")
    parser.add_argument("--image-path", default="disk.img", help="Output disk image path")
    parser.add_argument("--source-dir", default="hdd", help="Source directory to pack")
    args = parser.parse_args()

    if not os.path.isdir(args.source_dir):
        raise SystemExit(f"Source directory not found: {args.source_dir}")

    build_image(args.image_path, args.source_dir)


if __name__ == "__main__":
    main()
