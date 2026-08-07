meta:
  id: mbr
  title: Master boot record
  file-extension: mbr
  endian: le

doc: |
  The first sector of a partitioned disk: boot code, then a four-entry
  partition table, then the 0x55AA signature that makes it bootable.

seq:
  - id: bootstrap
    size: 446
  - id: partitions
    type: partition_entry
    repeat: expr
    repeat-expr: 4
  - id: boot_signature
    contents: [0x55, 0xAA]

types:
  partition_entry:
    seq:
      - id: status
        type: u1
      - id: chs_start
        size: 3
      - id: partition_type
        type: u1
      - id: chs_end
        size: 3
      - id: lba_start
        type: u4
      - id: num_sectors
        type: u4
