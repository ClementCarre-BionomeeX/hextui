meta:
  id: tga
  title: Truevision TGA
  file-extension: tga
  endian: le

doc: |
  Truevision TGA. The header is fixed width, and the optional image
  identification field that follows it is sized by the first byte.

seq:
  - id: len_image_id
    type: u1
  - id: color_map_type
    type: u1
  - id: image_type
    type: u1
  - id: color_map_ofs
    type: u2
  - id: num_color_map
    type: u2
  - id: color_map_depth
    type: u1
  - id: x_offset
    type: u2
  - id: y_offset
    type: u2
  - id: width
    type: u2
  - id: height
    type: u2
  - id: image_depth
    type: u1
  - id: img_descriptor
    type: u1
  - id: image_id
    size: len_image_id
    if: len_image_id > 0
