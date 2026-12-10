#!/bin/bash

# Example of a script that the VPN client calls when a connection is established
# Arguments:
# <interface> <ip> <netmask> <gw> '<dns servers>' <ip_of_vpn_server> <ipv6/prefix> <ipv6_gw>

echo -e "\n\nVPN client interface UP script\n"

if [[ $# -gt 5 ]] ; then
  vpn_server=$6

  if [[ $# -gt 6 ]] ; then
    ipv6=$7
    if [[ $# -gt 7 ]] ; then
      ipv6_gw=$8
    fi
  fi
fi

echo "if:$1 ip:$2 mask:$3 gw:$4 dns:$5 ip_of_vpn_server:$vpn_server ipv6:$ipv6 ipv6_gw:$ipv6_gw"

## Uncomment the next block to redirect all IPv4 traffic to the VPN (using ip)
# ORIGINAL_GW=$(ip -4 route show default | awk '{print $3; exit}')
# [[ -n "$ORIGINAL_GW" && -n "$vpn_server" && "$vpn_server" != *:* ]] && ip route add "$vpn_server/32" via "$ORIGINAL_GW"
# ip route del default
# ip route add default via "$4" dev "$1"

## The same using classic route)
## ORIGINAL_GW=$(route -n | awk '/^0.0.0.0/ {print $2; exit}')
## [[ -n "$ORIGINAL_GW" && -n "$vpn_server" && "$vpn_server" != *:* ]] && route add -host "$vpn_server" gw "$ORIGINAL_GW"
## route del default
## route add default gw "$4" dev "$1"

## Uncomment the next lines to update your DNS
# if [[ -n "$5" ]] ; then
#   DNS=${5//[,;]/ }
#   if [[ ! -e /etc/resolv.conf.orig ]] ; then
#     mv /etc/resolv.conf /etc/resolv.conf.orig
#   fi
#   for i in $DNS ; do
#     echo "nameserver $i"
#   done > /etc/resolv.conf
# fi

## Uncomment the next lines to set IPv6 via script (the program tries to do it itself)
## Note: $ipv6 already includes the prefix length (e.g., fd00:10:20::2/64)
# if [[ -n "$ipv6" ]] ; then
#     ip -6 addr add "$ipv6" dev "$1" nodad
##    Also instead 'ip' you can use 'ifconfig':
##    ifconfig "$1" inet6 add "$ipv6"
# fi

## Uncomment the next lines to redirect all IPv6 traffic to the VPN
# if [[ -n "$ipv6" && -n "$ipv6_gw" ]] ; then
#     if [[ "$vpn_server" == *:* ]] ; then
#       ORIGINAL_GW6=$(ip -6 route show default | awk '{print $3; exit}')
#       [[ -n "$ORIGINAL_GW6" ]] && ip -6 route add "$vpn_server/128" via "$ORIGINAL_GW6"
#     fi
#     ip -6 route add ::/0 via "$ipv6_gw" dev "$1" metric 50
##  The same using classic 'route':
##     if [[ "$vpn_server" == *:* ]] ; then
##       ORIGINAL_GW6=$(route -A inet6 -n | awk '/^::\/0/ {print $2; exit}')
##       [[ -n "$ORIGINAL_GW6" ]] && route -A inet6 add "$vpn_server/128" gw "$ORIGINAL_GW6"
##     fi
##     route -A inet6 add ::/0 gw "$ipv6_gw" dev "$1" metric 50
# fi

## Uncomment next lines if you redirect all IPv4 or IPv6 trafic to VPN, to restore original state
# STATE_FILE="/run/vpn_state_${1}.env"
# cat << EOF > "$STATE_FILE"
# ORIGINAL_GW="$ORIGINAL_GW"
# ORIGINAL_GW6="$ORIGINAL_GW6"
# SERVER="$vpn_server"
# EOF

exit 0

