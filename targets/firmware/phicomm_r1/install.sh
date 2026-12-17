#!/usr/bin/env bash
set -euo pipefail
# 1-command installer for Phicomm R1 (run as root on the device after Linux/Armbian boot)
DIR="$(cd "$(dirname "$0")" && pwd)"
install -d -m 0700 /etc/vinext /var/lib/vinext
if [ -x "$DIR/vinext-r1" ]; then
    install -m 0755 "$DIR/vinext-r1" /usr/local/bin/vinext-r1
else
    make -C "$DIR" OUT=/usr/local/bin/vinext-r1
fi
install -m 0644 "$DIR/vinext-r1.service" /etc/systemd/system/vinext-r1.service
systemctl daemon-reload
systemctl enable --now vinext-r1.service
echo "ViNext v2.0 da chay! Mo trinh duyet: http://$(hostname -I | awk '{print $1}'):8080"
