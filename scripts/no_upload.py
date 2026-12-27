# For readers that Doorink has never run on. PlatformIO would write its own bootloader and partition table over the ones
# the reader came with, and there may be no way back.
import sys

Import("env")

if {"upload", "uploadfs", "erase"} & {str(t) for t in COMMAND_LINE_TARGETS}:
    sys.exit("Doorink has not been tried on this reader, so uploading is switched off. See wiki/readers.md.")
