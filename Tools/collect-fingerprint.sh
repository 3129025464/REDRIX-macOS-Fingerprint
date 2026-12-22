#!/bin/sh
# Collect the REDRIX probe's status and device path from the running Intel Mac.
set -eu
if [ "$(uname -s)-$(uname -m)" != Darwin-x86_64 ]; then
    echo 'Run this on the REDRIX after booting Intel macOS.' >&2
    exit 1
fi
out=$(/usr/bin/mktemp "${TMPDIR:-/tmp}/redrix-fingerprint.XXXXXX")
{
    /usr/bin/sw_vers
    echo 'Driver load'
    if ! /usr/bin/kmutil showloaded 2>&1 | /usr/bin/grep -Fi 'local.redrix.Fingerprint'; then
        echo 'No loaded fingerprint bundle reported.'
    fi
    echo 'REDRIX fingerprint properties'
    /usr/sbin/ioreg -r -c RedrixFingerprint -l -w 0
    echo 'Relevant ACPI device names'
    /usr/sbin/ioreg -p IOACPIPlane -w 0 | /usr/bin/grep -Ei 'SPI1|CRFP' || true
} > "$out"
echo "$out"
