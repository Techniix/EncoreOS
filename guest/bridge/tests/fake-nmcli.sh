#!/bin/sh
# A stand-in for nmcli in the EncoreBridgeLib test (ENCORED_NMCLI=this):
# one Wi-Fi card, three networks in range, one saved network. It answers
# only the commands encored's wifi service uses, the way NetworkManager
# 1.52 does in terse mode, and fails "connection up" for the password
# "wrongpass" (the keyfile it was given is checked for that).
case "$*" in
"-t -e yes -f DEVICE,TYPE,STATE device") echo "wlp5s0:wifi:disconnected" ;;
"radio wifi") echo enabled ;;
"radio wifi on"|"radio wifi off"|"device wifi rescan") ;;
"-t -e yes -f IN-USE,SSID,SIGNAL,FREQ,SECURITY device wifi list --rescan "*)
    printf ' :Singleton Mesh:88:5180 MHz:WPA2 WPA3\n :Neighbour 6E:35:6115 MHz:WPA3\n :Shop Guest:42:2437 MHz:\n' ;;
"-t -e yes -f UUID,TYPE connection show") echo "aaaa-1:802-11-wireless" ;;
"-g 802-11-wireless.ssid connection show uuid aaaa-1") echo "Shop Guest" ;;
"connection load "*) cp "$3" "${ENCORED_NM_DIR}/last-loaded" ;;
"--wait 45 connection up uuid "*)
    if grep -q '^psk=wrongpass$' "${ENCORED_NM_DIR}/last-loaded" 2>/dev/null; then
        echo "Error: Connection activation failed: Secrets were required, but not provided." >&2; exit 4
    fi ;;
"connection delete uuid "*) ;;
*) echo "fake-nmcli: unexpected: $*" >&2; exit 2 ;;
esac
