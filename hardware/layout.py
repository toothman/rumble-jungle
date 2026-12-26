# SPDX-License-Identifier: MIT
"""
Shared geometry of the Rumble Jungle perfboard (used by perfboard.py and
enclosure.py). Units are mm, origin is the top-left corner of the perfboard
seen from the component side, x to the right, y down (towards the front of
the box). The Ethernet wall of the box is on the left, the USB-C wall on the
right. Grid positions are (row, col).
"""

# Paper perfboard sold as "7 x 9 cm": 24 x 31 holes at 2.54 mm. The outline
# and the mounting holes are measured on a real board (silkscreen 1..7 down
# the right edge, A..E along the bottom edge). The outline of these boards
# varies by a millimetre or two; the mounting holes line up with the first
# and the last column of the grid, 3.45 mm above and below it.
PITCH = 2.54
BOARD_W, BOARD_H = 68.0, 90.0
COLS, ROWS = 24, 31
GRID_X0 = 5.0                       # left edge to the first column
GRID_Y0 = 6.0                       # top edge to the first row
PERFBOARD_T = 1.6
HOLE_DY = 3.45                      # mounting holes: distance from the grid (3 mm holes)
_HX = (GRID_X0, GRID_X0 + (COLS - 1) * PITCH)
_HY = (GRID_Y0 - HOLE_DY, GRID_Y0 + (ROWS - 1) * PITCH + HOLE_DY)
BOARD_HOLES = [(x, y) for y in _HY for x in _HX]    # 58.42 x 83.10 mm apart

def hx(col):
    return GRID_X0 + col * PITCH


def hy(row):
    return GRID_Y0 + row * PITCH


# Waveshare ESP32-P4-ETH: 78 x 21 mm, 2 x 20 pins, rows 17.78 mm apart.
# It sits rotated so that the RJ45 points left and the pin 1..20 row faces
# the ADCs. Pin 1 is 4.67 mm from the USB-C edge; the RJ45 end hangs over
# the left edge of the perfboard (negative x).
ESP_LEN, ESP_W, ESP_T = 78.0, 21.0, 1.6
ESP_STACK = 8.5 + 2.5               # female header + plastic of the board's male pins
ESP_COL = 2                         # column of pin 20 / pin 21
ESP_ROW_TOP = 23                    # row of pins 20..1
ESP_ROW_BOT = ESP_ROW_TOP + 7       # row of pins 21..40
ESP_X0 = hx(ESP_COL + 19) + 4.67 - ESP_LEN   # RJ45 face
ESP_Y0 = hy(ESP_ROW_TOP) - 1.61     # long edge on the pin 1..20 side
RJ45_LEN = 22.0
RJ45_Y0 = 2.69                      # RJ45 body from the pin 1..20 edge
USB_YC = 9.3                        # USB-C centre from the pin 1..20 edge
