#!/bin/bash

# Example of script that server call when connection estabilished
# Arguments:
# <interface> <ip> <ip_of_vpn_server> <ipv6/prefix>

echo -e "\n\nVPN client interface DOWN scrpt\n"

CURENT_GW_IF=$(route -n | awk '/^0.0.0.0/ {print $8 }')

STATE_FILE="/run/vpn_state_${1}.env"
if [[ -f $STATE_FILE ]] ; then
  source "$STATE_FILE"
else
  ORIGINAL_GW=$(route -n | awk "/^$2/ {print \$1 }" )
fi

if [[ $# -gt 2 ]] ; then
  vpn_server=$3
fi

echo "if:$1 ip:$2 ip_of_vpn_server:$vpn_server ORIGINAL_GW:$ORIGINAL_GW CURENT_GW_IF:$CURENT_GW_IF "

## Uncomment next lines to return back all IPv4 trafic to original gateway
# if [[ -n "$ORIGINAL_GW"  && $CURENT_GW_IF == $1  ]]; then
#   ip route del default 2>/dev/null
#   ip route add default via "$ORIGINAL_GW"
#   [[ -n "$SERVER" && "$SERVER" != *:* ]] && ip route del "$SERVER/32"
# fi

## The same using classic route:
# if [[ -n "$ORIGINAL_GW" && $CURENT_GW_IF == $1 ]] ; then
#   route del default
#   route add default gw $ORIGINAL_GW
#   [[ -n "$SERVER" && "$SERVER" != *:* ]] && route add default gw "$vpn_server" dev "$1"
# fi

## Uncomment next lines to return back all IPv6 trafic to original gateway
# if [[ -n "ORIGINAL_GW6" ]]; then
#   ip -6 route del default dev "$1"
#   [[ -n "$SERVER" && "$SERVER" == *:* ]] && ip -6 route del "$SERVER/128"
# fi

## Uncomment next lines to return back the DNS servers
# if [[ -e /etc/resolv.conf.orig ]] ; then
#   mv -f /etc/resolv.conf.orig /etc/resolv.conf
# fi

exit 0

