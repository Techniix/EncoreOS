#!/bin/sh
# A stand-in for BlueZ's bluetoothctl (ENCORED_BLUETOOTHCTL=this), for
# encored's tests and for trying the Bluetooth control panel without an
# adapter. Its memory is in $FAKE_BT: on, paired-N, connected-N, calls.
#   1 mouse (paired)  2 keyboard (a code to type)  3 phone (a code to
#   compare)  4 game pad (never ready)  9 a device without a name
D=${FAKE_BT:-/tmp/fake-bt}
mkdir -p "$D"
echo "$*" >> "$D/calls"
[ -e "$D/init" ] || { : > "$D/init"; : > "$D/paired-1"; }
yn() { [ -e "$D/$1" ] && echo yes || echo no; }
n() { echo "${1##*:0}"; }
info() {
    i=$(n "$1")
    case $i in
        1) name="Old Mouse"; icon=input-mouse; rssi=-70 ;;
        2) name="Bluetooth Keyboard"; icon=input-keyboard; rssi=-50 ;;
        3) name="Dogcow’s Phone"; icon=phone; rssi=-60 ;;
        4) name="Wireless Controller"; icon=input-gaming; rssi=-55 ;;
        *) name=$(echo "$1" | tr : -); icon=; rssi=-90 ;;
    esac
    printf 'Device %s (public)\n\tAlias: %s\n' "$1" "$name"
    [ -n "$icon" ] && printf '\tIcon: %s\n' "$icon"
    printf '\tPaired: %s\n\tConnected: %s\n\tRSSI: 0x0 (%s)\n' "$(yn "paired-$i")" "$(yn "connected-$i")" "$rssi"
    [ -e "$D/connected-$i" ] && [ "$i" = 2 ] && printf '\tBattery Percentage: 0x55 (85)\n'
    return 0
}
if [ "$1" = --agent ]; then
    while read -r cmd arg; do
        echo "$cmd $arg" >> "$D/calls"
        i=$(n "$arg")
        case $cmd in
            pair)
                printf 'Attempting to pair with %s\n' "$arg"
                case $i in
                    2) printf '\033[0;91m[agent]\033[0m Passkey: 123456\n'; sleep "${FAKE_BT_WAIT:-0.6}" ;;
                    3) printf '\033[0;91m[agent]\033[0m Confirm passkey 654321 (yes/no): '
                       read -r a; [ "$a" = yes ] || { echo "Failed to pair: org.bluez.Error.AuthenticationCanceled"; continue; } ;;
                    4) sleep 0.3; echo "Failed to pair: org.bluez.Error.ConnectionAttemptFailed"; continue ;;
                esac
                : > "$D/paired-$i"; echo "Pairing successful" ;;
            trust) echo "Changing $arg trust succeeded" ;;
            connect) sleep 0.2; : > "$D/connected-$i"; echo "Connection successful" ;;
            quit) exit 0 ;;
        esac
    done
    exit 0
fi
[ "$1" = --timeout ] && { t=$2; shift 2; }
case $1 in
    show) printf 'Controller 00:00:00:00:00:00 (public)\n\tPowered: %s\n' "$(yn on)" ;;
    power) [ "$2" = on ] && : > "$D/on" || rm -f "$D/on"; echo "Changing power $2 succeeded" ;;
    devices) for i in 1 2 3 4 9; do [ -e "$D/gone-$i" ] || echo "Device AA:00:00:00:00:0$i x"; done ;;
    info) info "$2" ;;
    connect) sleep 0.3; : > "$D/connected-$(n "$2")"; echo "Connection successful" ;;
    disconnect) rm -f "$D/connected-$(n "$2")"; echo "Successful disconnected" ;;
    remove) i=$(n "$2"); rm -f "$D/paired-$i" "$D/connected-$i"; : > "$D/gone-$i"; echo "Device has been removed" ;;
    scan) exec sleep "${t:-60}" ;;
    *) exit 1 ;;
esac
