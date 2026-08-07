meta:
  id: ico
  title: Windows icon
  file-extension: ico
  endian: le

doc: |
  The Windows icon container: a small directory of images, each entry
  recording where its bitmap or PNG payload lives in the file.

seq:
  - id: reserved
    type: u2
  - id: image_type
    type: u2
  - id: num_images
    type: u2
  - id: images
    type: icon_dir_entry
    repeat: expr
    repeat-expr: num_images

types:
  icon_dir_entry:
    seq:
      - id: width
        type: u1
      - id: height
        type: u1
      - id: num_colors
        type: u1
      - id: reserved
        type: u1
      - id: num_planes
        type: u2
      - id: bpp
        type: u2
      - id: len_img
        type: u4
      - id: ofs_img
        type: u4
