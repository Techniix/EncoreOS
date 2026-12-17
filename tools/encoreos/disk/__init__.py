# SPDX-License-Identifier: GPL-2.0-or-later
"""Read-only access to Apple disc images without kernel drivers.

Install CDs for Mac OS 9 come in several shapes: a bare HFS or HFS+ volume,
an Apple Partition Map (APM) holding one, or an HFS "wrapper" volume that
embeds an HFS+ volume. ``open_image`` probes all of them and returns the
volumes it finds, so callers never need root or loop mounts.
"""

from .image import Image, open_image
from .node import Node

__all__ = ["Image", "Node", "open_image"]
