# SPDX-License-Identifier: GPL-2.0-or-later
"""Differential API probes (milestone M2).

A suite is a YAML file of small C snippets, one per case, each calling
documented Toolbox routines with fixed inputs and recording the results.
``gen`` turns a suite into a C source file for one probe application;
``diff`` compares the JSON-lines output of two runs (for example, the
oracle against EncoreOS's runtime, or the oracle against itself to prove
determinism).
"""
